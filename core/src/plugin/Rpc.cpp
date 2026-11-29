#include "ragtime/plugin/Rpc.h"

#include <utility>

namespace ragtime::plugin
{

namespace
{

Message invalid(int code, const std::string& why)
{
    Message m;
    m.kind = Message::Kind::Invalid;
    m.errorCode = code;
    m.errorMessage = why;
    return m;
}

bool validId(const json::Value& id)
{
    return id.isNumber() || id.isString();
}

json::Value envelope()
{
    json::Value v = json::Value::object();
    v.set("jsonrpc", json::Value::of("2.0"));
    return v;
}

} // namespace

Message parseMessage(const std::string& line)
{
    json::Value v;
    std::string error;
    if (!json::parse(line, v, &error)) return invalid(PARSE_ERROR, "not JSON: " + error);
    if (!v.isObject()) return invalid(INVALID_REQUEST, "not an object");
    const std::string* version = v.stringAt("jsonrpc");
    if (version == nullptr || *version != "2.0") return invalid(INVALID_REQUEST, "jsonrpc isn't \"2.0\"");

    Message m;
    const json::Value* id = v.member("id");
    if (id != nullptr && !id->isNull() && !validId(*id)) return invalid(INVALID_REQUEST, "id isn't a number or string");
    if (id != nullptr) m.id = *id;

    if (const json::Value* method = v.member("method"))
    {
        if (!method->isString() || method->string.empty()) return invalid(INVALID_REQUEST, "method isn't a string");
        m.method = method->string;
        if (const json::Value* params = v.member("params"))
        {
            if (!params->isObject() && !params->isArray())
                return invalid(INVALID_REQUEST, "params isn't an object or array");
            m.params = *params;
        }
        m.kind = (id == nullptr) ? Message::Kind::Notification : Message::Kind::Request;
        if (m.kind == Message::Kind::Request && m.id.isNull()) return invalid(INVALID_REQUEST, "null id");
        return m;
    }
    if (const json::Value* result = v.member("result"))
    {
        if (id == nullptr || !validId(*id)) return invalid(INVALID_REQUEST, "a result with no id");
        m.kind = Message::Kind::Result;
        m.result = *result;
        return m;
    }
    if (const json::Value* error = v.objectAt("error"))
    {
        m.kind = Message::Kind::Error;
        if (auto code = error->numberAt("code")) m.errorCode = (int)*code;
        if (const std::string* message = error->stringAt("message")) m.errorMessage = *message;
        return m;
    }
    return invalid(INVALID_REQUEST, "no method, result or error");
}

std::string requestLine(const json::Value& id, const std::string& method, const json::Value& params)
{
    json::Value v = envelope();
    v.set("id", id);
    v.set("method", json::Value::of(method));
    if (!params.isNull()) v.set("params", params);
    return json::write(v) + "\n";
}

std::string notificationLine(const std::string& method, const json::Value& params)
{
    json::Value v = envelope();
    v.set("method", json::Value::of(method));
    if (!params.isNull()) v.set("params", params);
    return json::write(v) + "\n";
}

std::string resultLine(const json::Value& id, const json::Value& result)
{
    json::Value v = envelope();
    v.set("id", id);
    v.set("result", result);
    return json::write(v) + "\n";
}

std::string errorLine(const json::Value& id, int code, const std::string& message)
{
    json::Value v = envelope();
    v.set("id", id);
    json::Value error = json::Value::object();
    error.set("code", json::Value::of(code));
    error.set("message", json::Value::of(message));
    v.set("error", std::move(error));
    return json::write(v) + "\n";
}

void LineBuffer::append(const char* bytes, size_t length)
{
    for (size_t i = 0; i < length; i++)
    {
        char c = bytes[i];
        if (c == '\n')
        {
            if (!skipping_)
            {
                if (!partial_.empty() && partial_.back() == '\r') partial_.pop_back();
                lines_.push_back(std::move(partial_));
            }
            partial_.clear();
            skipping_ = false;
            continue;
        }
        if (skipping_) continue;
        if (partial_.size() >= maxLine_)
        {
            partial_.clear();
            skipping_ = true;
            overlong_++;
            continue;
        }
        partial_ += c;
    }
}

std::vector<std::string> LineBuffer::takeLines()
{
    std::vector<std::string> out;
    out.swap(lines_);
    return out;
}

} // namespace ragtime::plugin
