#include "ragtime/plugin/Link.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ragtime/plugin/Base64.h"
#include "ragtime/plugin/Room.h"
#include "ragtime/plugin/Rpc.h"
#include "ragtime/Version.h"
#include "ragtime/protocol/Fields.h"

namespace ragtime::plugin
{

namespace
{

json::Value obj()
{
    return json::Value::object();
}

uint64_t fnv1a(const std::vector<uint8_t>& bytes, const std::string& more)
{
    uint64_t h = 1469598103934665603ull;
    for (uint8_t b : bytes)
    {
        h ^= b;
        h *= 1099511628211ull;
    }
    for (char c : more)
    {
        h ^= (uint8_t)c;
        h *= 1099511628211ull;
    }
    return h;
}

bool validCall(const std::string& call)
{
    std::vector<uint8_t> packed;
    return !call.empty() && call.size() <= 10 && protocol::putCallsign(packed, call);
}

bool plainText(const std::string& s)
{
    for (char c : s)
    {
        unsigned char u = (unsigned char)c;
        if (u < 0x20 || u == 0x7F) return false;
    }
    return true;
}

size_t characters(const std::string& s)
{
    size_t n = 0;
    for (char c : s)
    {
        if (((unsigned char)c & 0xC0) != 0x80) n++;
    }
    return n;
}

} // namespace

Link::Link(Manifest manifest, Callbacks callbacks, Limits limits)
    : manifest_(std::move(manifest)), callbacks_(std::move(callbacks)), outbox_(limits)
{
    updateRoom();
}

void Link::write(const std::string& line)
{
    if (callbacks_.write) callbacks_.write(line);
}

void Link::notify(const std::string& method, const json::Value& params)
{
    write(notificationLine(method, params));
}

void Link::answer(const json::Value& id, const json::Value& result)
{
    write(resultLine(id, result));
}

void Link::refuse(const json::Value& id, int code, const std::string& message)
{
    write(errorLine(id, code, message));
}

uint64_t Link::request(const std::string& method, const json::Value& params)
{
    uint64_t id = nextRequest_++;
    pending_[id] = method;
    write(requestLine(json::Value::of(id), method, params));
    return id;
}

void Link::updateRoom()
{
    size_t broadcast = broadcastRoom(station_.call);
    size_t session = SESSION_ROOM;
    if (pluginMax_ > 0)
    {
        broadcast = std::min(broadcast, pluginMax_);
        session = std::min(session, pluginMax_);
    }
    maxBroadcast_ = broadcast;
    maxSession_ = session;
    outbox_.setRoom(broadcast, session);
}

json::Value Link::maxDataValue() const
{
    json::Value v = obj();
    v.set("broadcast", json::Value::of((uint64_t)maxBroadcast_));
    v.set("session", json::Value::of((uint64_t)maxSession_));
    return v;
}

void Link::setStation(const Station& station)
{
    bool changed = station.call != station_.call || station.locator != station_.locator;
    size_t oldBroadcast = maxBroadcast_;
    station_ = station;
    conditions_.callsign = station.call;
    updateRoom();
    if (!started_ || !changed) return;
    json::Value s = obj();
    s.set("call", json::Value::of(station_.call));
    s.set("locator", json::Value::of(station_.locator));
    notify("station", s);
    if (maxBroadcast_ != oldBroadcast)
    {
        json::Value l = obj();
        l.set("max_data", maxDataValue());
        l.set("seals", json::Value::of(outbox_.seals()));
        notify("limits", l);
    }
}

void Link::setSeals(bool may)
{
    may = may && manifest_.seals;
    if (may == outbox_.seals()) return;
    outbox_.setSeals(may);
    if (!started_) return;
    json::Value l = obj();
    l.set("max_data", maxDataValue());
    l.set("seals", json::Value::of(may));
    notify("limits", l);
}

json::Value Link::transportValue(uint64_t nowMs) const
{
    const Conditions& c = conditions_;
    bool hostUp = c.hostUp && !c.callsign.empty();
    Hold hold = !hostUp ? Hold::HostDown : c.held;
    if (hold == Hold::None && !outbox_.operatorPresent(nowMs)) hold = Hold::Away;

    json::Value v = obj();
    v.set("host", json::Value::of(hostUp ? "up" : "down"));
    json::Value b = obj();
    b.set("ready", json::Value::of(hold == Hold::None));
    if (hold != Hold::None) b.set("held", json::Value::of(holdName(hold)));
    if (!mode_.empty()) b.set("mode", json::Value::of(mode_));
    v.set("broadcast", b);
    json::Value s = obj();
    s.set("up", json::Value::of(c.sessionUp));
    if (c.sessionUp)
    {
        s.set("partner", json::Value::of(c.partner));
        s.set("ready", json::Value::of(hold == Hold::None && !c.sessionBusy));
        if (hold != Hold::None) s.set("held", json::Value::of(holdName(hold)));
    }
    else
    {
        s.set("ready", json::Value::of(false));
    }
    v.set("session", s);
    json::Value budget = obj();
    budget.set("seconds_left", json::Value::of(std::floor(outbox_.secondsLeft(nowMs) * 10.0) / 10.0));
    budget.set("window_s", json::Value::of((uint64_t)(outbox_.limits().windowMs / 1000)));
    v.set("budget", budget);
    return v;
}

void Link::setConditions(const Conditions& conditions, const std::string& mode, uint64_t nowMs)
{
    conditions_ = conditions;
    conditions_.callsign = station_.call;
    mode_ = mode;
    if (!started_) return;
    json::Value t = transportValue(nowMs);
    std::string text = json::write(t);
    if (text == lastTransport_) return;
    lastTransport_ = text;
    notify("transport", t);
}

void Link::onLine(const std::string& line, uint64_t nowMs)
{
    if (line.empty()) return;
    Message m = parseMessage(line);
    switch (m.kind)
    {
    case Message::Kind::Invalid:
        refuse(json::Value::null(), m.errorCode, m.errorMessage);
        badLine(m.errorMessage, nowMs);
        return;
    case Message::Kind::Request: handleRequest(m, nowMs); break;
    case Message::Kind::Notification: handleNotification(m, nowMs); break;
    case Message::Kind::Result:
    case Message::Kind::Error: handleAnswer(m); break;
    }
    flushChanges();
}

void Link::badLine(const std::string& why, uint64_t nowMs)
{
    problem_ = "a line that isn't JSON-RPC: " + why;
    badLines_.push_back(nowMs);
    while (!badLines_.empty() && nowMs - badLines_.front() >= BAD_LINES_MS) badLines_.pop_front();
    if (badLines_.size() >= MAX_BAD_LINES)
    {
        misbehaving_ = true;
        problem_ = "stopped: too many lines that weren't JSON-RPC (" + why + ")";
    }
}

void Link::handleRequest(const Message& m, uint64_t nowMs)
{
    if (m.method == "hello")
    {
        hello(m);
        if (started_)
        {
            lastTransport_.clear();
            setConditions(conditions_, mode_, nowMs);
        }
        return;
    }
    if (m.method == "ping")
    {
        answer(m.id, obj());
        return;
    }
    if (!started_)
    {
        refuse(m.id, NOT_STARTED, "hello first");
        return;
    }
    if (!m.params.isNull() && !m.params.isObject())
    {
        refuse(m.id, INVALID_PARAMS, "params must be an object");
        return;
    }
    if (m.method == "send") send(m, nowMs);
    else if (m.method == "transport.get") answer(m.id, transportValue(nowMs));
    else if (m.method == "menu.set") menuSet(m, false);
    else if (m.method == "menu.set_for") menuSet(m, true);
    else if (m.method == "chat.note") chatNote(m, nowMs);
    else if (m.method == "session.request_call") requestCall(m);
    else if (m.method == "operator.active")
    {
        outbox_.operatorActive(nowMs);
        answer(m.id, obj());
        setConditions(conditions_, mode_, nowMs);
    }
    else refuse(m.id, METHOD_NOT_FOUND, "no method " + m.method);
}

void Link::handleNotification(const Message& m, uint64_t nowMs)
{
    // Plugins have no notifications for Ragtime in API version 1 but
    // these, as requests that want no answer; others are ignored.
    if (!started_) return;
    if (m.method == "operator.active")
    {
        outbox_.operatorActive(nowMs);
        setConditions(conditions_, mode_, nowMs);
    }
}

void Link::handleAnswer(const Message& m)
{
    if (!m.id.isNumber()) return;
    uint64_t id = (uint64_t)m.id.number;
    auto it = pending_.find(id);
    if (it == pending_.end()) return;
    std::string method = it->second;
    pending_.erase(it);
    if (method == "ping" && id == pingId_)
    {
        answering_ = true;
        pingId_ = 0;
    }
    else if (method == "shutdown")
    {
        shutdownAnswered_ = true;
    }
}

void Link::hello(const Message& m)
{
    if (!m.params.isObject())
    {
        refuse(m.id, INVALID_PARAMS, "hello needs params");
        return;
    }
    auto api = m.params.numberAt("api");
    auto app = m.params.numberAt("app");
    if (!api || !app)
    {
        refuse(m.id, INVALID_PARAMS, "hello needs api and app");
        return;
    }
    if (*api != (double)API_VERSION)
    {
        problem_ = "speaks plugin API " + json::write(json::Value::of(*api)) + "; this Ragtime speaks 1";
        refuse(m.id, API_NOT_SPOKEN, problem_);
        return;
    }
    if (*app != (double)manifest_.app)
    {
        problem_ = "says it is app " + json::write(json::Value::of(*app)) + ", its plugin.json says " +
                   std::to_string(manifest_.app);
        refuse(m.id, WRONG_APP, problem_);
        return;
    }
    if (const json::Value* max = m.params.member("max_data"))
    {
        if (!max->isNumber() || max->number < 1 || max->number != std::floor(max->number))
        {
            refuse(m.id, INVALID_PARAMS, "max_data must be a whole number of bytes");
            return;
        }
        pluginMax_ = (size_t)std::min(max->number, 1.0e9);
    }
    if (const std::string* name = m.params.stringAt("name")) name_ = *name;
    if (const std::string* version = m.params.stringAt("version")) version_ = *version;
    if (name_.empty()) name_ = manifest_.name;
    updateRoom();
    started_ = true;
    problem_.clear();

    json::Value r = obj();
    r.set("api", json::Value::of(API_VERSION));
    r.set("ragtime", json::Value::of(versionString()));
    r.set("call", json::Value::of(station_.call));
    r.set("locator", json::Value::of(station_.locator));
    r.set("max_data", maxDataValue());
    r.set("seals", json::Value::of(outbox_.seals()));
    answer(m.id, r);
}

void Link::send(const Message& m, uint64_t nowMs)
{
    const json::Value& p = m.params;
    Send s;
    const std::string* path = p.stringAt("path");
    if (path == nullptr || (*path != "broadcast" && *path != "session"))
    {
        refuse(m.id, INVALID_PARAMS, "path must be \"broadcast\" or \"session\"");
        return;
    }
    s.path = *path == "session" ? Path::Session : Path::Broadcast;
    if (const json::Value* data = p.member("data"))
    {
        if (!data->isString() || !base64Decode(data->string, s.data))
        {
            refuse(m.id, INVALID_PARAMS, "data must be base64");
            return;
        }
    }
    if (const json::Value* to = p.member("to"))
    {
        if (!to->isString())
        {
            refuse(m.id, INVALID_PARAMS, "to must be a string");
            return;
        }
        s.to = to->string;
    }
    if (const json::Value* notice = p.member("notice"))
    {
        if (!notice->isString())
        {
            refuse(m.id, INVALID_PARAMS, "notice must be a string");
            return;
        }
        s.notice = notice->string;
    }
    if (const json::Value* start = p.member("start"))
    {
        if (!start->isBool())
        {
            refuse(m.id, INVALID_PARAMS, "start must be true or false");
            return;
        }
        s.start = start->boolean;
    }
    if (const json::Value* sealed = p.member("sealed"))
    {
        if (!sealed->isBool())
        {
            refuse(m.id, INVALID_PARAMS, "sealed must be true or false");
            return;
        }
        s.sealed = sealed->boolean;
    }
    Submitted r = outbox_.submit(std::move(s), conditions_, nowMs);
    json::Value v = obj();
    v.set("id", json::Value::of(r.id));
    v.set("state", json::Value::of(stateName(r.state)));
    if (r.state == SendState::Rejected)
    {
        v.set("reason", json::Value::of(reasonName(r.reason)));
        v.set("retry", json::Value::of(retryName(r.retry)));
        if (r.retry == Retry::After) v.set("after_s", json::Value::of(r.afterS));
    }
    answer(m.id, v);
}

void Link::menuSet(const Message& m, bool forStation)
{
    const json::Value* items = m.params.member("items");
    if (items == nullptr)
    {
        refuse(m.id, INVALID_PARAMS, "items missing");
        return;
    }
    std::vector<MenuItem> parsed;
    std::string why;
    if (!parseMenuItems(*items, parsed, why))
    {
        refuse(m.id, INVALID_PARAMS, why);
        return;
    }
    if (forStation)
    {
        const std::string* call = m.params.stringAt("call");
        if (call == nullptr || !validCall(*call))
        {
            refuse(m.id, INVALID_PARAMS, "call must be a callsign");
            return;
        }
        if (!menu_.setFor(*call, std::move(parsed)))
        {
            refuse(m.id, INVALID_PARAMS, "items for more than 32 stations");
            return;
        }
    }
    else
    {
        menu_.setShared(std::move(parsed));
    }
    answer(m.id, obj());
    if (callbacks_.menuChanged) callbacks_.menuChanged();
}

void Link::chatNote(const Message& m, uint64_t nowMs)
{
    const std::string* tab = m.params.stringAt("tab");
    const std::string* text = m.params.stringAt("text");
    if (tab == nullptr || (*tab != "broadcast" && *tab != "session") || text == nullptr || text->empty() ||
        characters(*text) > MAX_NOTE || !plainText(*text))
    {
        refuse(m.id, INVALID_PARAMS, "chat.note needs tab and text, plain, at most 200 characters");
        return;
    }
    std::string call;
    if (const std::string* c = m.params.stringAt("call")) call = *c;
    answer(m.id, obj());
    if (notedEver_ && nowMs - lastNoteMs_ < NOTE_GAP_MS) return;    // dropped
    notedEver_ = true;
    lastNoteMs_ = nowMs;
    if (callbacks_.chatNote) callbacks_.chatNote(*tab, *text, call);
}

void Link::requestCall(const Message& m)
{
    const std::string* call = m.params.stringAt("call");
    std::string why;
    if (const std::string* w = m.params.stringAt("why")) why = *w;
    json::Value r = obj();
    std::string reason;
    if (call == nullptr || !validCall(*call) || *call == station_.call) reason = "bad_call";
    else if (!plainText(why) || characters(why) > 80) reason = "bad_why";
    else if (callbacks_.requestCall) reason = callbacks_.requestCall(*call, why);
    else reason = "host_down";
    r.set("asked", json::Value::of(reason.empty()));
    if (!reason.empty()) r.set("reason", json::Value::of(reason));
    answer(m.id, r);
}

void Link::heard(const Heard& h, uint64_t nowMs)
{
    // Before hello nothing is handed over, and nothing remembered, so a
    // record held while the plugin starts comes once it has.
    if (h.app.app != manifest_.app || !started_) return;
    HeardKey key{h.header.callsign, h.header.seq, h.header.time,
                 fnv1a(h.app.data, h.app.to + '\x01' + h.app.notice + (h.app.start ? "\x01" : "\x00")
                                       + (h.app.sealed ? "\x01" : "\x00"))};
    if (std::find(heardOrder_.begin(), heardOrder_.end(), key) != heardOrder_.end()) return;
    heardOrder_.push_back(key);
    while (heardOrder_.size() > HEARD_REMEMBERED) heardOrder_.pop_front();

    bool forMe = h.app.to.empty() || h.app.to == station_.call;
    if (forMe && h.header.callsign != station_.call) outbox_.heardForMe(nowMs);
    json::Value v = obj();
    v.set("path", json::Value::of(pathName(h.path)));
    v.set("from", json::Value::of(h.header.callsign));
    if (!h.app.to.empty()) v.set("to", json::Value::of(h.app.to));
    v.set("for_me", json::Value::of(forMe));
    v.set("data", json::Value::of(base64Encode(h.app.data)));
    if (!h.app.notice.empty()) v.set("notice", json::Value::of(h.app.notice));
    v.set("start", json::Value::of(h.app.start));
    if (h.app.sealed) v.set("sealed", json::Value::of(true));
    if (h.repaired) v.set("repaired", json::Value::of(true));
    v.set("time", json::Value::of(h.header.time));
    v.set("heard", json::Value::of(h.heardS));
    if (h.snr) v.set("snr", json::Value::of(std::round(*h.snr * 10.0) / 10.0));
    if (!h.locator.empty()) v.set("locator", json::Value::of(h.locator));
    notify("message", v);
}

void Link::sessionStarted(const std::string& partner, std::optional<bool> hasApp)
{
    if (!started_) return;
    json::Value v = obj();
    v.set("state", json::Value::of("started"));
    v.set("partner", json::Value::of(partner));
    if (hasApp) v.set("has_app", json::Value::of(*hasApp));
    notify("session", v);
}

void Link::sessionEnded(const std::string& partner, const std::string& reason)
{
    std::vector<uint64_t> undelivered = outbox_.sessionEnded();
    flushChanges();
    if (!started_) return;
    json::Value v = obj();
    v.set("state", json::Value::of("ended"));
    v.set("partner", json::Value::of(partner));
    if (!reason.empty()) v.set("reason", json::Value::of(reason));
    if (!undelivered.empty())
    {
        json::Value ids = json::Value::array();
        for (uint64_t id : undelivered) ids.push(json::Value::of(id));
        v.set("undelivered", ids);
    }
    notify("session", v);
}

void Link::menuInvoked(const std::string& item, const std::string& call, const std::string& from, uint64_t nowMs)
{
    outbox_.operatorActive(nowMs);
    if (!started_) return;
    json::Value v = obj();
    v.set("item", json::Value::of(item));
    v.set("call", json::Value::of(call));
    v.set("from", json::Value::of(from));
    notify("menu.invoked", v);
    setConditions(conditions_, mode_, nowMs);
}

void Link::raiseWindow(uint64_t nowMs)
{
    outbox_.operatorActive(nowMs);
    if (!started_) return;
    notify("window.raise", obj());
    setConditions(conditions_, mode_, nowMs);
}

std::vector<Release> Link::release(uint64_t nowMs)
{
    if (!started_ || stopping_) return {};
    std::vector<Release> out = outbox_.release(conditions_, nowMs);
    flushChanges();
    return out;
}

void Link::transmitted(uint64_t id, uint32_t timeS, uint32_t madeS)
{
    outbox_.transmitted(id, timeS, madeS);
    flushChanges();
}

void Link::delivered(uint64_t id)
{
    outbox_.delivered(id);
    flushChanges();
}

void Link::sealed(uint64_t id)
{
    outbox_.sealed(id);
    flushChanges();
}

void Link::failed(uint64_t id, Reason reason, uint64_t nowMs)
{
    outbox_.failed(id, reason, nowMs);
    flushChanges();
}

void Link::tick(uint64_t nowMs)
{
    outbox_.tick(nowMs);
    flushChanges();
    if (!started_ || stopping_) return;
    if (pingId_ != 0 && nowMs - pingSentMs_ >= PING_WAIT_MS && answering_)
    {
        answering_ = false;
        problem_ = "not answering";
    }
    if (pingId_ == 0 && (!pingedEver_ || nowMs - lastPingMs_ >= PING_EVERY_MS))
    {
        pingedEver_ = true;
        lastPingMs_ = nowMs;
        pingSentMs_ = nowMs;
        pingId_ = request("ping", json::Value::null());
    }
    // The budget and presence change with time alone.
    setConditions(conditions_, mode_, nowMs);
}

void Link::shutdown()
{
    if (stopping_) return;
    stopping_ = true;
    outbox_.stop();
    flushChanges();
    request("shutdown", json::Value::null());
}

void Link::flushChanges()
{
    std::vector<Change> changes = outbox_.takeChanges();
    if (!started_) return;
    for (const Change& c : changes)
    {
        json::Value v = obj();
        v.set("id", json::Value::of(c.id));
        v.set("state", json::Value::of(stateName(c.state)));
        if (c.state == SendState::Queued)
        {
            v.set("why", json::Value::of(whyName(c.why)));
            if (c.why == QueuedWhy::Held) v.set("held", json::Value::of(holdName(c.held)));
            if (c.why == QueuedWhy::Budget && c.afterS > 0) v.set("after_s", json::Value::of(c.afterS));
        }
        else if (c.state == SendState::Transmitted)
        {
            v.set("time", json::Value::of(c.time));
            if (c.made != 0) v.set("made", json::Value::of(c.made));
        }
        else if (c.state == SendState::Rejected)
        {
            v.set("reason", json::Value::of(reasonName(c.reason)));
            v.set("retry", json::Value::of(retryName(c.retry)));
            if (c.retry == Retry::After) v.set("after_s", json::Value::of(c.afterS));
        }
        notify("send.state", v);
    }
}

} // namespace ragtime::plugin
