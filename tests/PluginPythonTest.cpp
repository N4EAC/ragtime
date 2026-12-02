// The Python package against Ragtime's own end of the wire: the Hello
// example plugin (plugins/python/examples/hello) runs as a child process,
// as PluginHost runs a plugin, and plugin::Link talks to it over its stdin
// and stdout. What the Python side's FakeRagtime pretends, this checks
// with the real thing. POSIX only (fork, pipes).
#include <poll.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/plugin/Link.h"
#include "ragtime/plugin/Manifest.h"
#include "ragtime/plugin/Outbox.h"

using namespace ragtime;
using namespace ragtime::plugin;

namespace
{

constexpr uint16_t HELLO_APP = 0xF000;

struct Note
{
    std::string tab, text, call;
};

class Child
{
public:
    bool start(const std::vector<std::string>& args)
    {
        int in[2], out[2];
        if (pipe(in) != 0 || pipe(out) != 0) return false;
        pid_ = fork();
        if (pid_ < 0) return false;
        if (pid_ == 0)
        {
            dup2(in[0], 0);
            dup2(out[1], 1);
            close(in[0]);
            close(in[1]);
            close(out[0]);
            close(out[1]);
            setenv("PYTHONDONTWRITEBYTECODE", "1", 1);
            setenv("RAGTIME_PLUGIN_API", "1", 1);
            std::vector<char*> argv;
            for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
            argv.push_back(nullptr);
            execv(argv[0], argv.data());
            _exit(127);
        }
        close(in[0]);
        close(out[1]);
        toChild_ = in[1];
        fromChild_ = out[0];
        signal(SIGPIPE, SIG_IGN);
        return true;
    }

    ~Child()
    {
        closeStdin();
        if (fromChild_ >= 0) close(fromChild_);
        if (pid_ > 0 && !exited_)
        {
            kill(pid_, SIGKILL);
            waitpid(pid_, nullptr, 0);
        }
    }

    void write(const std::string& line)
    {
        size_t done = 0;
        while (toChild_ >= 0 && done < line.size())
        {
            ssize_t n = ::write(toChild_, line.data() + done, line.size() - done);
            if (n <= 0) return;
            done += (size_t)n;
        }
    }

    // The lines that came within waitMs, without their newlines.
    std::vector<std::string> read(int waitMs)
    {
        std::vector<std::string> lines;
        pollfd p{fromChild_, POLLIN, 0};
        if (fromChild_ < 0 || poll(&p, 1, waitMs) <= 0) return lines;
        char buf[4096];
        ssize_t n = ::read(fromChild_, buf, sizeof buf);
        if (n <= 0)
        {
            close(fromChild_);
            fromChild_ = -1;
            return lines;
        }
        pending_.append(buf, (size_t)n);
        size_t end;
        while ((end = pending_.find('\n')) != std::string::npos)
        {
            lines.push_back(pending_.substr(0, end));
            pending_.erase(0, end + 1);
        }
        return lines;
    }

    void closeStdin()
    {
        if (toChild_ >= 0) close(toChild_);
        toChild_ = -1;
    }

    // Its exit status once it has gone, within waitMs; -1 if it hasn't.
    int waitExit(int waitMs)
    {
        for (int i = 0; i < waitMs / 20; i++)
        {
            int status = 0;
            if (waitpid(pid_, &status, WNOHANG) == pid_)
            {
                exited_ = true;
                return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            }
            usleep(20 * 1000);
        }
        return -1;
    }

private:
    pid_t pid_ = -1;
    int toChild_ = -1;
    int fromChild_ = -1;
    bool exited_ = false;
    std::string pending_;
};

uint64_t nowMs()
{
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return (uint64_t)duration_cast<milliseconds>(steady_clock::now() - start).count();
}

Conditions up(bool session = false)
{
    Conditions c;
    c.callsign = "AG7EW";
    c.hostUp = true;
    c.sessionUp = session;
    if (session) c.partner = "K7ABC";
    return c;
}

Heard heardFrom(const std::string& from, Path path, std::vector<uint8_t> data, uint32_t seq)
{
    Heard h;
    h.path = path;
    h.header.callsign = from;
    h.header.seq = seq;
    h.header.time = 1795905000 + seq;
    h.app.app = HELLO_APP;
    h.app.to = "AG7EW";
    h.app.data = std::move(data);
    h.heardS = 1795905000 + seq;
    return h;
}

} // namespace

int main()
{
    Manifest manifest;
    std::string error;
    std::string json = std::string(R"({"id":"hello","name":"Hello","version":"1.0.0","api":1,"app":61440,)") +
                       R"("run":["python3","hello.py"],"start":"with_ragtime"})";
    CHECK(parseManifest(json, manifest, error));

    Child child;
    std::vector<Note> notes;
    Link::Callbacks callbacks;
    callbacks.write = [&](const std::string& line) { child.write(line); };
    callbacks.chatNote = [&](const std::string& tab, const std::string& text, const std::string& call) {
        notes.push_back({tab, text, call});
    };
    callbacks.requestCall = [](const std::string&, const std::string&) { return std::string(); };
    Link link(manifest, callbacks);
    // A tenth of a second a byte, about a fast gear's: the budget lets
    // all of these go.
    link.outbox().setAirtime([](size_t bytes) { return (double)bytes * 0.1; });
    link.setStation({"AG7EW", "CN85pm"});
    link.setConditions(up(), "n10-r1/2", nowMs());

    std::string script = std::string(RAGTIME_SOURCE_DIR) + "/plugins/python/examples/hello/hello.py";
    CHECK(child.start({RAGTIME_PYTHON, "-B", script}));

    // Feed the plugin's lines to the link until `done` or 10 s pass.
    auto until = [&](const std::function<bool()>& done) {
        uint64_t end = nowMs() + 10000;
        while (!done() && nowMs() < end)
        {
            for (const std::string& line : child.read(50)) link.onLine(line, nowMs());
            link.tick(nowMs());
        }
        return done();
    };
    std::vector<Release> released;
    auto releases = [&](size_t n) {
        return until([&] {
            for (Release& r : link.release(nowMs())) released.push_back(std::move(r));
            return released.size() >= n;
        });
    };

    // Hello, and its menu.
    CHECK(until([&] { return link.started() && !link.menu().shared().empty(); }));
    CHECK_EQ(link.name(), std::string("Hello"));
    CHECK_EQ(link.maxBroadcast(), (size_t)32);
    if (!link.menu().shared().empty())
    {
        CHECK_EQ(link.menu().shared()[0].id, std::string("hello"));
        CHECK_EQ(link.menu().shared()[0].label, std::string("Say hello"));
    }
    CHECK(link.problem().empty());

    // The operator picks Say hello on K7ABC's menu: one message for it.
    link.menuInvoked("hello", "K7ABC", "stations", nowMs());
    CHECK(releases(1));
    if (released.size() >= 1)
    {
        const Send& s = released[0].send;
        CHECK(s.path == Path::Broadcast);
        CHECK_EQ(s.to, std::string("K7ABC"));
        CHECK_EQ(s.notice, std::string("says hello"));
        CHECK(s.data == std::vector<uint8_t>({1}));
        link.transmitted(released[0].id, 1795905000);
    }

    // K7ABC's Hello says hello: a note, and an answer back.
    link.heard(heardFrom("K7ABC", Path::Broadcast, {1}, 1), nowMs());
    CHECK(releases(2));
    CHECK(until([&] { return !notes.empty(); }));
    if (!notes.empty())
    {
        CHECK_EQ(notes[0].tab, std::string("broadcast"));
        CHECK_EQ(notes[0].text, std::string("K7ABC says hello"));
        CHECK_EQ(notes[0].call, std::string("K7ABC"));
    }
    if (released.size() >= 2)
    {
        CHECK(released[1].send.data == std::vector<uint8_t>({2}));
        CHECK_EQ(released[1].send.notice, std::string("says hello back"));
        link.transmitted(released[1].id, 1795905002);
    }

    // In a ragchew it answers in the ragchew, and its answer is delivered.
    link.sessionStarted("K7ABC", true);
    link.setConditions(up(true), "n10-r1/2", nowMs());
    // Notes are at most one in 2 s: wait that out.
    uint64_t later = nowMs() + 2100;
    until([&] { return nowMs() >= later; });
    link.heard(heardFrom("K7ABC", Path::Session, {1}, 2), nowMs());
    CHECK(releases(3));
    CHECK(until([&] { return notes.size() >= 2; }));
    if (notes.size() >= 2) CHECK_EQ(notes[1].tab, std::string("session"));
    if (released.size() >= 3)
    {
        CHECK(released[2].send.path == Path::Session);
        link.transmitted(released[2].id, 1795905003);
        link.delivered(released[2].id);
    }

    // It answers pings (the link pinged on its first tick).
    CHECK(link.answering());

    // Shutdown: answered, then it exits by itself.
    link.shutdown();
    CHECK(until([&] { return link.shutdownAnswered(); }));
    child.closeStdin();
    CHECK_EQ(child.waitExit(5000), 0);

    return ragtime_test::finish();
}
