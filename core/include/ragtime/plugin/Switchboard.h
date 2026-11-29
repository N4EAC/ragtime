// Where the plugins' App records meet the air (docs/PLUGINS.md): what
// each plugin's outbox lets go becomes App records, on D2G in one burst
// or in the ragchew's stream, and how they fare goes back to the plugin;
// App records heard go to the plugin with their app number, and their
// notices to the tabs, with the plugin or without.
//
// The app owns the plugins (their processes and Links) and the chats;
// this holds only pointers to the Links and the functions that send, so
// it never touches a socket, a process or a clock.
#ifndef RAGTIME_PLUGIN_SWITCHBOARD_H
#define RAGTIME_PLUGIN_SWITCHBOARD_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ragtime/plugin/Link.h"
#include "ragtime/plugin/Outbox.h"
#include "ragtime/protocol/Records.h"

namespace ragtime::plugin
{

// A plugin's name from PROTOCOL.md's table of app numbers, for a notice
// heard on a Ragtime without the plugin: "Radio Arcade"; "app 61441" for
// a number not in it.
std::string appName(uint16_t app);

// A record asking for its plugin to start is held this long while it
// starts (docs/PLUGINS.md, "Sending").
constexpr uint64_t START_HOLD_MS = 2 * 60 * 1000;
// Records held for plugins starting, at most.
constexpr size_t MAX_START_HELD = 32;
// Notices remembered so one heard twice shows once.
constexpr size_t NOTICES_REMEMBERED = 256;

class Switchboard
{
public:
    struct Air
    {
        // App records for D2G, as one burst, labelled for the status bar:
        // its id, or 0 if it can't go. Both this and session make the
        // records with nowMs as their header time, which send.state's
        // `made` tells the plugin.
        std::function<uint64_t(const std::vector<protocol::App>& apps, const std::string& label, uint64_t nowMs)>
            broadcast;
        // One App record into the ragchew: its id, or 0 with none up.
        std::function<uint64_t(const protocol::App& app, uint64_t nowMs)> session;
        // A notice for the tab of path: from (and to, if any) and its
        // words, under the plugin's name; ours when we sent it.
        std::function<void(Path path, const std::string& from, const std::string& to, const std::string& text,
                           const std::string& name, bool ours)>
            notice;
        // A record with start wanted came for app, and no plugin for it
        // has started: true if one is installed and switched on and is
        // starting now (the record is held for it).
        std::function<bool(uint16_t app)> startWanted;
    };

    explicit Switchboard(Air air);

    // The app's plugins, while they run. remove() forgets what was on its
    // way for the plugin.
    void add(Link* link);
    void remove(Link* link);
    const std::vector<Link*>& links() const { return links_; }

    // Our callsign, to tell a record for us from one for another station.
    void setCallsign(const std::string& call) { call_ = call; }

    // What each plugin may send now goes out, and records held for a
    // plugin that has since started are handed over.
    void pump(uint64_t nowMs);

    // A burst of ours settled (HostLink's Burst event, Sent or NotSent).
    void burstSettled(uint64_t burst, bool sent, uint32_t timeS, uint64_t nowMs);
    // The ragchew's progress on an App record (SessionChat::AppProgress).
    void sessionTransmitted(uint64_t id, uint32_t timeS);
    void sessionDelivered(uint64_t id);
    // The ragchew ended: what was on its way in it is the Links' to settle
    // (Link::sessionEnded), and forgotten here.
    void sessionEnded();

    // An App record heard, on D2G or in the ragchew.
    void heard(Path path, const protocol::Record& record, uint32_t heardS, std::optional<double> snr,
               const std::string& locator, uint64_t nowMs);

    // Messages let go and not yet settled, for tests and the report.
    size_t onTheirWay() const;

private:
    struct Out
    {
        Link* link = nullptr;
        uint64_t id = 0;
        uint32_t madeS = 0;             // the record's header time
    };
    struct Held
    {
        Heard heard;
        uint64_t untilMs = 0;
    };

    std::string nameFor(uint16_t app) const;
    void deliver(const Heard& h, uint64_t nowMs);
    bool noticeSeen(const protocol::Record& record, Path path);

    Air air_;
    std::vector<Link*> links_;
    std::string call_;
    std::map<uint64_t, std::vector<Out>> bursts_;   // our bursts carrying App records
    std::map<uint64_t, Out> session_;               // App records in the ragchew, by SessionChat's id
    std::deque<Held> held_;                         // waiting for their plugin to start
    using NoticeKey = std::tuple<int, std::string, uint32_t, uint64_t>;   // path, from, time, the record's hash
    std::deque<NoticeKey> notices_;
};

} // namespace ragtime::plugin

#endif
