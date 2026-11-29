// KISS without extensions (docs/PROTOCOL.md, "KISS without extensions"):
// segments cut and put back, with losses, repeats and two senders at once.
#include <cstdint>
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/link/PlainKiss.h"

using namespace ragtime::link;

namespace
{

std::vector<uint8_t> frameOf(size_t length, uint8_t seed)
{
    std::vector<uint8_t> f(length);
    for (size_t i = 0; i < length; i++) f[i] = (uint8_t)(seed + i * 7);
    return f;
}

void testSegments()
{
    // A short frame: one segment, its number and "0 of 1" ahead of it.
    std::vector<uint8_t> small = frameOf(40, 1);
    std::vector<std::vector<uint8_t>> one = plainSegments(small, 7, 120);
    CHECK_EQ(one.size(), (size_t)1);
    CHECK(one[0].size() == 2 + 40);
    CHECK(one[0][0] == 7 && one[0][1] == 0x01);
    CHECK(std::vector<uint8_t>(one[0].begin() + 2, one[0].end()) == small);

    // Exactly one segment's worth is still one segment.
    CHECK_EQ(plainSegments(frameOf(118, 0), 0, 120).size(), (size_t)1);
    CHECK_EQ(plainSegments(frameOf(119, 0), 0, 120).size(), (size_t)2);

    // A full 255-byte frame in 120-byte segments: 118 data bytes each.
    std::vector<uint8_t> big = frameOf(255, 3);
    std::vector<std::vector<uint8_t>> three = plainSegments(big, 200, 120);
    CHECK_EQ(three.size(), (size_t)3);
    CHECK_EQ(plainSegmentCount(255, 120), 3);
    for (size_t i = 0; i < three.size(); i++)
    {
        CHECK(three[i].size() <= 120);
        CHECK_EQ((int)three[i][1], (int)((i << 4) | 3));
    }

    // The sizes clamp, and too many segments is none.
    CHECK_EQ(plainSegments(big, 0, 1).size(), plainSegments(big, 0, PLAIN_FRAME_BYTES_MIN).size());
    CHECK(plainSegments(frameOf(1000, 0), 0, 24).empty());
    CHECK(plainSegments({}, 0, 120).empty());

    // No segment is all zero, even of a zero frame.
    for (const auto& s : plainSegments(std::vector<uint8_t>(100, 0), 0, 30))
    {
        bool zero = true;
        for (uint8_t b : s) zero = zero && b == 0;
        CHECK(!zero);
    }
}

void testReassembly()
{
    PlainReassembler r;
    std::vector<std::vector<uint8_t>> frames;
    std::vector<uint8_t> big = frameOf(255, 9);
    std::vector<std::vector<uint8_t>> segs = plainSegments(big, 5, 120);

    // In order.
    for (const auto& s : segs) CHECK(r.feed(s, 1000, frames));
    CHECK_EQ(frames.size(), (size_t)1);
    CHECK(frames[0] == big);
    frames.clear();

    // Out of order is fine.
    CHECK(r.feed(segs[2], 2000, frames));
    CHECK(r.feed(segs[0], 2000, frames));
    CHECK(frames.empty());
    CHECK(r.feed(segs[1], 2000, frames));
    CHECK(frames.size() == 1 && frames[0] == big);
    frames.clear();

    // A segment lost: nothing, and the rest is let go after a minute.
    r.feed(segs[0], 3000, frames);
    r.feed(segs[1], 3000, frames);
    CHECK(frames.empty());
    r.feed(segs[2], 3000 + PlainReassembler::PLAIN_HOLD_MS + 1, frames);
    CHECK(frames.empty());

    // What can't be a segment is left alone.
    CHECK(!r.feed({1}, 5000, frames));
    CHECK(!r.feed({1, 0x01}, 5000, frames));      // no data
    CHECK(!r.feed({1, 0x00, 9}, 5000, frames));   // count 0
    CHECK(!r.feed({1, 0x21, 9}, 5000, frames));   // index past count
    CHECK(frames.empty());

    // Two stations' frames, interleaved, each heard whole.
    std::vector<uint8_t> a = frameOf(200, 1), b = frameOf(200, 2);
    auto sa = plainSegments(a, 9, 120), sb = plainSegments(b, 4, 120);
    PlainReassembler mixed;
    mixed.feed(sa[0], 6000, frames);
    mixed.feed(sb[0], 6000, frames);
    mixed.feed(sb[1], 6000, frames);
    mixed.feed(sa[1], 6000, frames);
    CHECK(frames.size() == 2 && frames[0] == b && frames[1] == a);
    frames.clear();

    // A segment heard twice starts its frame again.
    PlainReassembler twice;
    twice.feed(sa[0], 7000, frames);
    twice.feed(sa[0], 7000, frames);
    twice.feed(sa[1], 7000, frames);
    CHECK(frames.size() == 1 && frames[0] == a);
}

void testMode()
{
    ModeInfo m = plainMode(120, 4.0);
    CHECK(m.valid());
    CHECK_EQ(m.name, std::string(PLAIN_MODE));
    CHECK_EQ(m.bytesPerCodeword, 118);
    // One full segment takes about one segment's seconds; three, three.
    double one = m.burstSeconds({110});
    double three = m.burstSeconds({255});
    CHECK(one > 3.9 && one < 4.6);
    CHECK(three > 11.0 && three < 13.5);
    // Nonsense seconds take the default.
    CHECK(plainMode(120, 0.0).secondsAtMax == plainMode(120, PLAIN_FRAME_SECONDS_DEFAULT).secondsAtMax);
}

} // namespace

int main()
{
    testSegments();
    testReassembly();
    testMode();
    return ragtime_test::finish();
}
