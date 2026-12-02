#include "ragtime/plugin/Room.h"

#include <vector>

#include "ragtime/protocol/Fields.h"

namespace ragtime::plugin
{

size_t broadcastRoom(const std::string& callsign)
{
    std::vector<uint8_t> packed;
    if (!protocol::putCallsign(packed, callsign)) return MIN_BROADCAST_ROOM;
    // The frame's first byte, the type, a 2-byte length (any record this
    // long needs two), the header (callsign, seq 3, time 4), app 2, flags
    // 1, and the longest to (8).
    const size_t fixed = 1 + 1 + 2 + packed.size() + 3 + 4 + 2 + 1 + 8;
    if (fixed >= protocol::MAX_BROADCAST_FRAME) return MIN_BROADCAST_ROOM;
    return protocol::MAX_BROADCAST_FRAME - fixed;
}

} // namespace ragtime::plugin
