#include "ragtime/link/PlainKiss.h"

#include <algorithm>

namespace ragtime
{
namespace link
{

namespace
{

int clampFrameBytes(int frameBytes)
{
    return std::max(PLAIN_FRAME_BYTES_MIN, std::min(frameBytes, PLAIN_FRAME_BYTES_MAX));
}

size_t dataPerSegment(int frameBytes)
{
    return (size_t)clampFrameBytes(frameBytes) - PLAIN_HEADER_BYTES;
}

} // namespace

int plainSegmentCount(size_t frameLength, int frameBytes)
{
    if (frameLength == 0) return 0;
    size_t each = dataPerSegment(frameBytes);
    size_t count = (frameLength + each - 1) / each;
    return count > (size_t)PLAIN_MAX_SEGMENTS ? 0 : (int)count;
}

std::vector<std::vector<uint8_t>> plainSegments(const std::vector<uint8_t>& frame, uint8_t number, int frameBytes)
{
    std::vector<std::vector<uint8_t>> segments;
    int count = plainSegmentCount(frame.size(), frameBytes);
    if (count == 0) return segments;
    // The frame cut into equal pieces but the last.
    const std::vector<uint8_t>& all = frame;
    size_t each = dataPerSegment(frameBytes);
    for (int i = 0; i < count; i++)
    {
        size_t from = (size_t)i * each;
        size_t to = std::min(all.size(), from + each);
        std::vector<uint8_t> s = {number, (uint8_t)((i << 4) | count)};
        s.insert(s.end(), all.begin() + (long)from, all.begin() + (long)to);
        segments.push_back(std::move(s));
    }
    return segments;
}

ModeInfo plainMode(int frameBytes, double frameSeconds)
{
    if (!(frameSeconds >= PLAIN_FRAME_SECONDS_MIN)) frameSeconds = PLAIN_FRAME_SECONDS_DEFAULT;
    frameSeconds = std::min(frameSeconds, PLAIN_FRAME_SECONDS_MAX);
    ModeInfo m;
    m.name = PLAIN_MODE;
    m.bytesPerCodeword = (int)dataPerSegment(frameBytes);
    // A burst's "control codeword" costs nothing here, so n segments take
    // n segments' seconds.
    m.maxCodewords = 1 + PLAIN_MAX_SEGMENTS;
    m.secondsAtOne = 0.0;
    m.secondsAtMax = frameSeconds * PLAIN_MAX_SEGMENTS;
    return m;
}

bool PlainReassembler::feed(const std::vector<uint8_t>& segment, uint64_t nowMs,
                            std::vector<std::vector<uint8_t>>& frames)
{
    if (segment.size() <= PLAIN_HEADER_BYTES) return false;
    uint8_t number = segment[0];
    int index = segment[1] >> 4;
    int count = segment[1] & 0x0F;
    if (count < 1 || index >= count) return false;

    // What has waited too long is let go.
    while (!partial_.empty() && nowMs >= partial_.front().firstMs + PLAIN_HOLD_MS) partial_.pop_front();

    auto it = std::find_if(partial_.begin(), partial_.end(),
                           [&](const Partial& p) { return p.number == number && p.count == count; });
    // A segment heard twice starts the frame again: a later frame that
    // came round to the same number, or another station's.
    if (it != partial_.end() && it->heard[(size_t)index])
    {
        partial_.erase(it);
        it = partial_.end();
    }
    if (it == partial_.end())
    {
        if (partial_.size() >= PLAIN_HELD) partial_.pop_front();
        Partial p;
        p.number = number;
        p.count = count;
        p.firstMs = nowMs;
        p.parts.resize((size_t)count);
        p.heard.assign((size_t)count, false);
        partial_.push_back(std::move(p));
        it = partial_.end() - 1;
    }
    it->parts[(size_t)index].assign(segment.begin() + (long)PLAIN_HEADER_BYTES, segment.end());
    it->heard[(size_t)index] = true;
    if (std::find(it->heard.begin(), it->heard.end(), false) != it->heard.end()) return true;

    std::vector<uint8_t> all;
    for (const std::vector<uint8_t>& part : it->parts) all.insert(all.end(), part.begin(), part.end());
    partial_.erase(it);
    frames.push_back(std::move(all));
    return true;
}

} // namespace link
} // namespace ragtime
