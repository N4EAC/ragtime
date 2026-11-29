// Plain KISS: broadcasting through a KISS modem that isn't Data2G, such
// as Mercury, which has no groups (it answers BCAST OPEN with WRONG), no
// ACKMODE and a frame of its own size (docs/PROTOCOL.md, "Plain KISS").
//
// Each Ragtime frame (up to protocol::MAX_BROADCAST_FRAME bytes, as on
// D2G) goes as 1 to 15 KISS data frames on port 0, segments of at most
// the modem's frame size:
//
//   'R' 'T'  frame number  index << 4 | count  data...  [CRC-16, last segment]
//
// The marker keeps other traffic on the modem's port 0 (Reticulum, VARA
// beacons) out; the frame number counts up per frame a station sends;
// the CRC-16 (CCITT-FALSE) over the whole frame, at the end of its last
// segment, throws out a frame put together from two stations' segments.
// A frame missing a segment is lost, as a D2G frame is with any of its
// codewords. The header is never all zero, so no segment is either.
#ifndef RAGTIME_LINK_PLAIN_KISS_H
#define RAGTIME_LINK_PLAIN_KISS_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

#include "ragtime/link/Data2GLink.h"

namespace ragtime
{
namespace link
{

constexpr uint8_t PLAIN_MARK_0 = 0x52;  // 'R'
constexpr uint8_t PLAIN_MARK_1 = 0x54;  // 'T'
constexpr size_t PLAIN_HEADER_BYTES = 4;
constexpr size_t PLAIN_CRC_BYTES = 2;
constexpr int PLAIN_MAX_SEGMENTS = 15;

// The modem's frame size and airtime, as the operator sets them
// (Settings > Station): the defaults fit Mercury's DATAC3, 126-byte
// frames less its 3 bytes of header and length, keyed about 4 s each.
constexpr int PLAIN_FRAME_BYTES_DEFAULT = 120;
constexpr int PLAIN_FRAME_BYTES_MIN = 24;
constexpr int PLAIN_FRAME_BYTES_MAX = 1024;
constexpr double PLAIN_FRAME_SECONDS_DEFAULT = 4.0;
constexpr double PLAIN_FRAME_SECONDS_MIN = 0.5;
constexpr double PLAIN_FRAME_SECONDS_MAX = 60.0;

// The name of the one mode a plain KISS link lists.
constexpr const char* PLAIN_MODE = "kiss";

// CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF): 0x29B1 for "123456789".
uint16_t crc16(const uint8_t* bytes, size_t length);

// The segments of frame, each at most frameBytes long (clamped to
// PLAIN_FRAME_BYTES_MIN..MAX). Empty if the frame is empty or needs more
// than PLAIN_MAX_SEGMENTS.
std::vector<std::vector<uint8_t>> plainSegments(const std::vector<uint8_t>& frame, uint8_t number, int frameBytes);

// How many segments a frame of this length takes (0 if too many).
int plainSegmentCount(size_t frameLength, int frameBytes);

// The one mode a plain KISS link offers, so the engines' airtimes come out
// in this modem's terms: a segment's data bytes as a codeword, a segment's
// seconds per codeword, and up to PLAIN_MAX_SEGMENTS of them a burst.
ModeInfo plainMode(int frameBytes, double frameSeconds);

// Puts segments heard on port 0 back into frames. Frames being put
// together are kept for PLAIN_HOLD_MS at most, PLAIN_HELD of them.
class PlainReassembler
{
public:
    static constexpr uint64_t PLAIN_HOLD_MS = 60000;
    static constexpr size_t PLAIN_HELD = 16;

    // A KISS data frame's payload. True if it was a segment of ours (marked
    // and well formed); a whole frame, once its last segment comes and its
    // CRC checks, is added to frames.
    bool feed(const std::vector<uint8_t>& segment, uint64_t nowMs, std::vector<std::vector<uint8_t>>& frames);
    void reset() { partial_.clear(); }

private:
    struct Partial
    {
        uint8_t number = 0;
        int count = 0;
        uint64_t firstMs = 0;
        std::vector<std::vector<uint8_t>> parts;   // by index; empty until heard
        std::vector<bool> heard;
    };
    std::deque<Partial> partial_;
};

} // namespace link
} // namespace ragtime

#endif
