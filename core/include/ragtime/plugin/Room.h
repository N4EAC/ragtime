// How many of a plugin's bytes one message may carry (docs/PLUGINS.md,
// "The largest message"): on D2G, what is left of a frame after the
// frame's first byte, the record's header with this station's callsign
// and the App record's own fields with the longest to; in a ragchew, a
// fixed size.
#ifndef RAGTIME_PLUGIN_ROOM_H
#define RAGTIME_PLUGIN_ROOM_H

#include <cstddef>
#include <string>

#include "ragtime/protocol/Records.h"

namespace ragtime::plugin
{

// The least room on D2G, with a 10-character callsign.
constexpr size_t MIN_BROADCAST_ROOM = 225;
// The room in a ragchew.
constexpr size_t SESSION_ROOM = 4096;
// The longest notice, as PROTOCOL.md's App record allows.
constexpr size_t MAX_NOTICE = protocol::MAX_APP_NOTICE;

// The room on D2G for a station with this callsign: any App record with
// at most this many bytes of data, and data + notice + 1 at most this,
// fits one frame whatever its to. MIN_BROADCAST_ROOM for a callsign that
// can't be packed.
size_t broadcastRoom(const std::string& callsign);

// A Hand window's fields in the App record: round 2, delay 1, channels 1.
constexpr size_t HANDS_FIELDS = 4;

// The bytes a message takes from its room: its data, its notice with
// the notice's length byte, and a Hand window's fields when it asks for one.
inline size_t roomTaken(size_t dataBytes, const std::string& notice, bool hands = false)
{
    return dataBytes + (notice.empty() ? 0 : notice.size() + 1) + (hands ? HANDS_FIELDS : 0);
}

} // namespace ragtime::plugin

#endif
