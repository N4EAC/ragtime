// Ragtime's end of one plugin's JSON-RPC (docs/PLUGINS.md): it reads the
// plugin's lines, answers its requests, keeps its outbox and menu, and
// writes it what Ragtime hears and how its messages fare. The app runs
// the process and feeds this its lines; this never touches a process, a
// socket or a clock.
#ifndef RAGTIME_PLUGIN_LINK_H
#define RAGTIME_PLUGIN_LINK_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "ragtime/json/Json.h"
#include "ragtime/plugin/Manifest.h"
#include "ragtime/plugin/Menu.h"
#include "ragtime/plugin/Outbox.h"
#include "ragtime/plugin/Rpc.h"
#include "ragtime/protocol/Records.h"

namespace ragtime::plugin
{

// Ragtime pings a started plugin this often, and counts it as not
// answering when a ping waits this long.
constexpr uint64_t PING_EVERY_MS = 30 * 1000;
constexpr uint64_t PING_WAIT_MS = 10 * 1000;
// Lines that aren't JSON-RPC: this many in BAD_LINES_MS and the plugin is
// stopped.
constexpr size_t MAX_BAD_LINES = 10;
constexpr uint64_t BAD_LINES_MS = 60 * 1000;
// chat.note: at most one in this long, and so many characters.
constexpr uint64_t NOTE_GAP_MS = 2000;
constexpr size_t MAX_NOTE = 200;
// Records remembered so one heard twice goes to the plugin once.
constexpr size_t HEARD_REMEMBERED = 512;

struct Station
{
    std::string call;
    std::string locator;
};

// An App record for this plugin, heard.
struct Heard
{
    Path path = Path::Broadcast;
    protocol::Header header;        // the sender's callsign, seq and time
    protocol::App app;
    uint32_t heardS = 0;            // when we heard it, Unix seconds
    std::optional<double> snr;
    std::string locator;            // the sender's, when known
    bool repaired = false;          // rebuilt from a seal's repairs, not heard as sent
};

class Link
{
public:
    struct Callbacks
    {
        // A line for the plugin's stdin, with its newline.
        std::function<void(const std::string& line)> write;
        // Ask the operator to call a station for a ragchew: "" when the
        // prompt is up, else why not ("busy", "host_down", "bad_call").
        std::function<std::string(const std::string& call, const std::string& why)> requestCall;
        // A local line in the Broadcast or Session tab.
        std::function<void(const std::string& tab, const std::string& text, const std::string& call)> chatNote;
        // The plugin's menu changed.
        std::function<void()> menuChanged;
    };

    Link(Manifest manifest, Callbacks callbacks, Limits limits = Limits());

    const Manifest& manifest() const { return manifest_; }
    Outbox& outbox() { return outbox_; }
    const PluginMenu& menu() const { return menu_; }

    // What the plugin said of itself in hello.
    const std::string& name() const { return name_; }
    const std::string& version() const { return version_; }
    // hello answered: the plugin may send, and hears what comes.
    bool started() const { return started_; }
    // It answers pings (true until a ping goes unanswered).
    bool answering() const { return answering_; }
    // Too many lines that weren't JSON-RPC: stop it.
    bool misbehaving() const { return misbehaving_; }
    // The last thing that went wrong, in words for Settings > Plugins.
    const std::string& problem() const { return problem_; }
    bool shutdownAnswered() const { return shutdownAnswered_; }
    // The negotiated max_data.
    size_t maxBroadcast() const { return maxBroadcast_; }
    size_t maxSession() const { return maxSession_; }

    // Ragtime's side of things. Each tells the plugin, once started, when
    // what it knows changes.
    void setStation(const Station& station);
    void setConditions(const Conditions& conditions, const std::string& mode, uint64_t nowMs);
    // Whether it may send sealed: its manifest asks ("seals": true) and
    // the operator lets it (Settings > Plugins). The plugin hears it in
    // hello's answer and in limits.
    void setSeals(bool may);
    bool seals() const { return outbox_.seals(); }

    // A line from the plugin's stdout, without its newline.
    void onLine(const std::string& line, uint64_t nowMs);

    void heard(const Heard& heard, uint64_t nowMs);
    void sessionStarted(const std::string& partner, std::optional<bool> hasApp);
    void sessionEnded(const std::string& partner, const std::string& reason);
    void menuInvoked(const std::string& item, const std::string& call, const std::string& from, uint64_t nowMs);
    void raiseWindow(uint64_t nowMs);

    // The messages that may go now: the app makes App records of them and
    // hands them to its chat, then reports back below.
    std::vector<Release> release(uint64_t nowMs);
    // madeS is the record's header time (what the far end's `message`
    // says as `time`), or 0 if unknown.
    void transmitted(uint64_t id, uint32_t timeS, uint32_t madeS = 0);
    void delivered(uint64_t id);
    void sealed(uint64_t id);
    void failed(uint64_t id, Reason reason, uint64_t nowMs);

    // Pings, holds that time out, and the send.state lines they make.
    void tick(uint64_t nowMs);
    // Asks the plugin to stop; everything not yet on the air is rejected.
    void shutdown();

private:
    void handleRequest(const Message& m, uint64_t nowMs);
    void handleNotification(const Message& m, uint64_t nowMs);
    void handleAnswer(const Message& m);
    void badLine(const std::string& why, uint64_t nowMs);

    void hello(const Message& m);
    void send(const Message& m, uint64_t nowMs);
    void menuSet(const Message& m, bool forStation);
    void chatNote(const Message& m, uint64_t nowMs);
    void requestCall(const Message& m);

    void write(const std::string& line);
    void notify(const std::string& method, const json::Value& params);
    void answer(const json::Value& id, const json::Value& result);
    void refuse(const json::Value& id, int code, const std::string& message);
    uint64_t request(const std::string& method, const json::Value& params);
    void flushChanges();
    void updateRoom();
    json::Value transportValue(uint64_t nowMs) const;
    json::Value maxDataValue() const;

    Manifest manifest_;
    Callbacks callbacks_;
    Outbox outbox_;
    PluginMenu menu_;

    std::string name_;
    std::string version_;
    bool started_ = false;
    bool answering_ = true;
    bool misbehaving_ = false;
    bool shutdownAnswered_ = false;
    bool stopping_ = false;
    std::string problem_;
    size_t pluginMax_ = 0;          // the plugin's own max_data, 0 for none
    size_t maxBroadcast_ = 0;
    size_t maxSession_ = 0;

    Station station_;
    Conditions conditions_;
    std::string mode_;
    std::string lastTransport_;     // the last transport written, to send it only on a change

    uint64_t nextRequest_ = 1;
    std::map<uint64_t, std::string> pending_;   // our requests waiting: id, method
    uint64_t pingId_ = 0;
    uint64_t pingSentMs_ = 0;
    uint64_t lastPingMs_ = 0;
    bool pingedEver_ = false;

    std::deque<uint64_t> badLines_;
    bool notedEver_ = false;
    uint64_t lastNoteMs_ = 0;

    using HeardKey = std::tuple<std::string, uint32_t, uint32_t, uint64_t>;   // from, seq, time, body hash
    std::deque<HeardKey> heardOrder_;
};

} // namespace ragtime::plugin

#endif
