#include "ragtime/plugin/Switchboard.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace ragtime::plugin
{

std::string appName(uint16_t app)
{
    // PROTOCOL.md, "App numbers".
    switch (app)
    {
        case 1:
            return "Radio Arcade";
        case 2:
            return "Pixel QSO";
        case 3:
            return "Telautograph";
        case 4:
            return "Tic-tac-toe";
        default:
            return "app " + std::to_string(app);
    }
}

Switchboard::Switchboard(Air air) : air_(std::move(air))
{
}

void Switchboard::add(Link* link)
{
    if (link == nullptr || std::find(links_.begin(), links_.end(), link) != links_.end()) return;
    links_.push_back(link);
}

void Switchboard::remove(Link* link)
{
    links_.erase(std::remove(links_.begin(), links_.end(), link), links_.end());
    for (auto it = bursts_.begin(); it != bursts_.end();)
    {
        auto& outs = it->second;
        outs.erase(std::remove_if(outs.begin(), outs.end(), [link](const Out& o) { return o.link == link; }),
                   outs.end());
        it = outs.empty() ? bursts_.erase(it) : std::next(it);
    }
    for (auto it = session_.begin(); it != session_.end();)
        it = it->second.link == link ? session_.erase(it) : std::next(it);
    sealing_.erase(std::remove_if(sealing_.begin(), sealing_.end(), [link](const Sealing& s) { return s.out.link == link; }),
                   sealing_.end());
}

Notice Switchboard::noticeOf(Path path, const std::string& from, const protocol::App& app, uint64_t nowMs,
                             bool ours) const
{
    Notice n;
    n.path = path;
    n.from = from;
    n.to = app.to;
    n.text = app.notice;
    n.name = nameFor(app.app);
    n.ours = ours;
    n.app = app.app;
    n.time = (uint32_t)(nowMs / 1000);
    n.data = app.data;
    return n;
}

std::string Switchboard::nameFor(uint16_t app) const
{
    for (const Link* link : links_)
    {
        if (link->manifest().app == app && !link->manifest().name.empty()) return link->manifest().name;
    }
    return appName(app);
}

void Switchboard::pump(uint64_t nowMs)
{
    // Records held for a plugin starting: handed over once it has, or
    // dropped when the hold runs out.
    for (auto it = held_.begin(); it != held_.end();)
    {
        bool given = false;
        for (Link* link : links_)
        {
            if (link->manifest().app != it->heard.app.app || !link->started()) continue;
            link->heard(it->heard, nowMs);
            given = true;
        }
        if (given || nowMs >= it->untilMs)
            it = held_.erase(it);
        else
            ++it;
    }

    // Sealed messages whose seal has gone, or that waited too long for it.
    for (auto it = sealing_.begin(); it != sealing_.end();)
    {
        if (air_.sealed && air_.sealed(it->out.seq))
        {
            it->out.link->sealed(it->out.id);
            it = sealing_.erase(it);
        }
        else if (nowMs >= it->untilMs)
        {
            it = sealing_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    std::vector<protocol::App> apps;
    std::vector<Out> outs;
    std::vector<std::string> names;
    collect(nowMs, false, apps, outs, names);
    // A burst goes anyway: what waits to ride along goes in it.
    if (!apps.empty()) collect(nowMs, true, apps, outs, names);
    if (apps.empty()) return;

    std::string label;
    for (const std::string& n : names) label += (label.empty() ? "" : ", ") + n;
    std::vector<uint32_t> seqs;
    uint64_t burst = air_.broadcast ? air_.broadcast(apps, label, nowMs, seqs) : 0;
    if (burst == 0)
    {
        for (const Out& o : outs) o.link->failed(o.id, Reason::NotSent, nowMs);
        return;
    }
    for (size_t i = 0; i < outs.size() && i < seqs.size(); i++)
    {
        if (apps[i].sealed) outs[i].seq = seqs[i];
    }
    auto& carried = bursts_[burst];
    carried.insert(carried.end(), outs.begin(), outs.end());
}

void Switchboard::collect(uint64_t nowMs, bool riding, std::vector<protocol::App>& apps, std::vector<Out>& outs,
                          std::vector<std::string>& names)
{
    for (Link* link : links_)
    {
        for (Release& r : link->release(nowMs, riding))
        {
            protocol::App app;
            app.app = link->manifest().app;
            app.to = r.send.to;
            app.notice = r.send.notice;
            app.start = r.send.start;
            app.sealed = r.send.sealed && r.send.path == Path::Broadcast;
            app.data = std::move(r.send.data);
            if (r.send.path == Path::Session)
            {
                uint64_t id = air_.session ? air_.session(app, nowMs) : 0;
                if (id == 0)
                {
                    link->failed(r.id, Reason::NoSession, nowMs);
                    continue;
                }
                session_[id] = {link, r.id, (uint32_t)(nowMs / 1000)};
                if (!app.notice.empty() && air_.notice) air_.notice(noticeOf(Path::Session, call_, app, nowMs, true));
                continue;
            }
            if (!app.notice.empty() && air_.notice) air_.notice(noticeOf(Path::Broadcast, call_, app, nowMs, true));
            outs.push_back({link, r.id, (uint32_t)(nowMs / 1000), 0, app.sealed});
            apps.push_back(std::move(app));
            std::string name = nameFor(link->manifest().app);
            if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
        }
    }
}

std::vector<protocol::App> Switchboard::takeRiders(uint64_t nowMs)
{
    std::vector<protocol::App> apps;
    std::vector<std::string> names;
    riders_.clear();
    collect(nowMs, true, apps, riders_, names);
    return apps;
}

void Switchboard::ridersWent(uint64_t burst, const std::vector<uint32_t>& seqs, uint64_t nowMs)
{
    std::vector<Out> outs = std::move(riders_);
    riders_.clear();
    if (burst == 0)
    {
        for (const Out& o : outs) o.link->failed(o.id, Reason::NotSent, nowMs);
        return;
    }
    for (size_t i = 0; i < outs.size() && i < seqs.size(); i++)
        if (outs[i].sealed) outs[i].seq = seqs[i];
    auto& carried = bursts_[burst];
    carried.insert(carried.end(), outs.begin(), outs.end());
}

void Switchboard::burstSettled(uint64_t burst, bool sent, uint32_t timeS, uint64_t nowMs)
{
    auto it = bursts_.find(burst);
    if (it == bursts_.end()) return;
    std::vector<Out> outs = std::move(it->second);
    bursts_.erase(it);
    for (const Out& o : outs)
    {
        if (sent)
        {
            o.link->transmitted(o.id, timeS, o.madeS);
            if (o.seq != 0) sealing_.push_back({o, nowMs + SEAL_WATCH_MS});
        }
        else
            o.link->failed(o.id, Reason::NotSent, nowMs);
    }
}

void Switchboard::sessionTransmitted(uint64_t id, uint32_t timeS)
{
    auto it = session_.find(id);
    if (it != session_.end()) it->second.link->transmitted(it->second.id, timeS, it->second.madeS);
}

void Switchboard::sessionDelivered(uint64_t id)
{
    auto it = session_.find(id);
    if (it == session_.end()) return;
    it->second.link->delivered(it->second.id);
    session_.erase(it);
}

void Switchboard::sessionEnded()
{
    session_.clear();
}

bool Switchboard::noticeSeen(const protocol::Record& record, Path path)
{
    // An App record isn't an item: its seq is the newest item's, so the
    // whole record tells one from the next.
    std::vector<uint8_t> coded = protocol::encodeRecord(record);
    uint64_t hash = 1469598103934665603ull;
    for (uint8_t c : coded) hash = (hash ^ c) * 1099511628211ull;
    NoticeKey key{(int)path, record.header.callsign, record.header.time, hash};
    if (std::find(notices_.begin(), notices_.end(), key) != notices_.end()) return true;
    notices_.push_back(key);
    while (notices_.size() > NOTICES_REMEMBERED) notices_.pop_front();
    return false;
}

void Switchboard::heard(Path path, const protocol::Record& record, uint32_t heardS, std::optional<double> snr,
                        const std::string& locator, uint64_t nowMs, bool repaired)
{
    const protocol::App* app = record.as<protocol::App>();
    if (app == nullptr || app->app == protocol::APP_NONE || app->app == protocol::APP_RESERVED) return;
    if (!call_.empty() && record.header.callsign == call_) return;

    if (!app->notice.empty() && air_.notice && !noticeSeen(record, path))
    {
        Notice n = noticeOf(path, record.header.callsign, *app, 0, false);
        n.time = record.header.time;
        air_.notice(n);
    }

    Heard h;
    h.path = path;
    h.header = record.header;
    h.app = *app;
    h.heardS = heardS;
    h.snr = snr;
    h.locator = locator;
    h.repaired = repaired;

    bool started = false;
    for (Link* link : links_)
    {
        if (link->manifest().app != app->app) continue;
        if (link->started())
        {
            link->heard(h, nowMs);
            started = true;
        }
    }
    if (started) return;
    // A plugin to start for it, or one starting already: held a while.
    bool forUs = app->to.empty() || app->to == call_;
    bool starting = false;
    for (const Link* link : links_)
    {
        if (link->manifest().app == app->app) starting = true;
    }
    if (!starting && app->start && forUs && air_.startWanted) starting = air_.startWanted(app->app);
    if (!starting) return;
    held_.push_back({h, nowMs + START_HOLD_MS});
    while (held_.size() > MAX_START_HELD) held_.pop_front();
}

size_t Switchboard::onTheirWay() const
{
    size_t n = session_.size();
    for (const auto& b : bursts_) n += b.second.size();
    return n;
}

} // namespace ragtime::plugin
