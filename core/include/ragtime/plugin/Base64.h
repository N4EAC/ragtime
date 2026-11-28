// Base64 (RFC 4648, the standard alphabet with = padding): how a plugin's
// bytes travel in its JSON-RPC lines (docs/PLUGINS.md).
#ifndef RAGTIME_PLUGIN_BASE64_H
#define RAGTIME_PLUGIN_BASE64_H

#include <cstdint>
#include <string>
#include <vector>

namespace ragtime::plugin
{

std::string base64Encode(const std::vector<uint8_t>& bytes);

// Strict: a length that is a multiple of 4, only the alphabet, = only at
// the end. False, with out untouched, on anything else. Empty text is
// no bytes.
bool base64Decode(const std::string& text, std::vector<uint8_t>& out);

} // namespace ragtime::plugin

#endif
