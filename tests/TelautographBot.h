// Telautograph's bytes (app 3, plugins/python/telautograph/README.md, "The
// bytes"), as much of them as the bench's drawing bot needs: it writes
// batches with an Open, strokes and words, and the invitation, summary,
// copy and tally records, and reads enough of others' to keep their
// batches, answer a summary and learn from a tally what it lacks. Written from the README, apart from the plugin's
// Python, so the bench checks the two agree.
#ifndef RAGTIME_TESTS_TELAUTOGRAPH_BOT_H
#define RAGTIME_TESTS_TELAUTOGRAPH_BOT_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ragtime/files/Sha256.h"
#include "ragtime/protocol/Fields.h"
#include "ragtime/text/HamText.h"

namespace telautograph
{

constexpr uint16_t APP = 3;

enum Type : uint8_t
{
    BATCH = 1,
    INVITE = 2,
    HAVE = 3,
    COPIES = 4,
    REQUEST = 5,
    TALLY = 6,
};

enum Kind : uint8_t
{
    END = 0,
    STROKE = 1,
    SHAPE = 2,
    TEXT = 3,
    PIN = 4,
    OPEN = 8,
};

constexpr int WIDTH = 1024;
constexpr int HEIGHT = 768;

// Bits, most significant first.
class BitWriter
{
public:
    void put(uint32_t value, int count)
    {
        for (int i = count - 1; i >= 0; i--)
        {
            if (used_ % 8 == 0) bytes_.push_back(0);
            if ((value >> i) & 1) bytes_.back() |= (uint8_t)(0x80 >> (used_ % 8));
            used_++;
        }
    }
    void putSigned(int value, int count) { put((uint32_t)value & ((1u << count) - 1), count); }
    void putBytes(const std::vector<uint8_t>& b)
    {
        for (uint8_t c : b) put(c, 8);
    }
    const std::vector<uint8_t>& bytes() const { return bytes_; }

private:
    std::vector<uint8_t> bytes_;
    size_t used_ = 0;
};

inline std::vector<uint8_t> callBytes(const std::string& call)
{
    std::vector<uint8_t> out;
    ragtime::protocol::putCallsign(out, call);
    return out;
}

// A packed callsign at `at` (whole bytes), moving past it.
inline bool readCall(const std::vector<uint8_t>& d, size_t& at, std::string& call)
{
    static const char CHARS[] = "\0ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/-";
    call.clear();
    while (at + 2 <= d.size())
    {
        unsigned word = ((unsigned)d[at] << 8) | d[at + 1];
        at += 2;
        if (word >= 40u * 40u * 40u) return false;
        unsigned codes[3] = {word / 1600, (word / 40) % 40, word % 40};
        for (unsigned c : codes)
        {
            if (c == 0) return !call.empty();
            if (c > 38) return false;
            call += CHARS[c];
        }
        if (call.size() > 10) return false;
    }
    return false;
}

inline void put16(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)(v & 0xFF));
}

// A batch: its header, then entries packed as bits.
class Batch
{
public:
    Batch(const std::string& owner, uint16_t board, uint16_t number)
    {
        w_.put(BATCH, 8);
        w_.putBytes(callBytes(owner));
        w_.put(board, 16);
        w_.put(number, 16);
    }

    void open(const std::string& title)
    {
        w_.put(OPEN, 4);
        w_.put(1, 4);       // the board's version
        w_.put(0, 1);       // not sealed
        w_.put(0, 1);       // no locator
        words(title);
    }

    // A stroke of 1 to 64 points, each step coded as small as it fits.
    void stroke(int colour, int width, const std::vector<std::pair<int, int>>& points)
    {
        w_.put(STROKE, 4);
        w_.put((uint32_t)colour, 3);
        w_.put((uint32_t)width, 2);
        w_.put((uint32_t)(points.size() - 1), 6);
        point(points[0]);
        for (size_t i = 1; i < points.size(); i++)
        {
            int dx = clampX(points[i].first) - clampX(points[i - 1].first);
            int dy = clampY(points[i].second) - clampY(points[i - 1].second);
            bool done = false;
            const int bits[3] = {3, 5, 7};
            for (int cls = 0; cls < 3 && !done; cls++)
            {
                int lim = 1 << (bits[cls] - 1);
                if (dx >= -lim && dx < lim && dy >= -lim && dy < lim)
                {
                    w_.put((uint32_t)cls, 2);
                    w_.putSigned(dx, bits[cls]);
                    w_.putSigned(dy, bits[cls]);
                    done = true;
                }
            }
            if (!done)
            {
                w_.put(3, 2);
                point(points[i]);
            }
        }
    }

    void text(int colour, int size, std::pair<int, int> at, const std::string& t)
    {
        w_.put(TEXT, 4);
        w_.put((uint32_t)colour, 3);
        w_.put((uint32_t)size, 2);
        point(at);
        words(t);
    }

    std::vector<uint8_t> bytes() const { return w_.bytes(); }

private:
    static int clampX(int x) { return x < 0 ? 0 : x >= WIDTH ? WIDTH - 1 : x; }
    static int clampY(int y) { return y < 0 ? 0 : y >= HEIGHT ? HEIGHT - 1 : y; }
    void point(std::pair<int, int> p)
    {
        w_.put((uint32_t)clampX(p.first), 10);
        w_.put((uint32_t)clampY(p.second), 10);
    }
    void words(const std::string& t)
    {
        std::vector<uint8_t> coded = ragtime::text::HamText::encode(t);
        if (coded.size() > 200) coded.resize(200);
        w_.put((uint32_t)coded.size(), 8);
        w_.putBytes(coded);
    }

    BitWriter w_;
};

struct Head
{
    uint8_t type = 0;
    std::string owner;
    uint16_t board = 0;
    uint16_t number = 0;     // a batch's
};

// The type, board and (for a batch) batch number at the start of a record.
inline bool readHead(const std::vector<uint8_t>& d, Head& h, size_t& at)
{
    at = 0;
    if (d.empty()) return false;
    h.type = d[at++];
    if (h.type == COPIES) return true;
    if (h.type != BATCH && h.type != INVITE && h.type != HAVE && h.type != REQUEST && h.type != TALLY) return false;
    if (!readCall(d, at, h.owner) || at + 2 > d.size()) return false;
    h.board = (uint16_t)((d[at] << 8) | d[at + 1]);
    at += 2;
    if (h.type == BATCH)
    {
        if (at + 2 > d.size()) return false;
        h.number = (uint16_t)((d[at] << 8) | d[at + 1]);
        at += 2;
    }
    return true;
}

// Where a batch's first mark starts, if it is a stroke, shape, text or pin.
inline std::optional<std::pair<int, int>> firstPoint(const std::vector<uint8_t>& d)
{
    Head h;
    size_t at = 0;
    if (!readHead(d, h, at) || h.type != BATCH) return std::nullopt;
    size_t bit = at * 8;
    auto get = [&](int n) -> std::optional<uint32_t> {
        if (bit + (size_t)n > d.size() * 8) return std::nullopt;
        uint32_t v = 0;
        for (int i = 0; i < n; i++, bit++) v = (v << 1) | ((d[bit / 8] >> (7 - bit % 8)) & 1);
        return v;
    };
    std::optional<uint32_t> kind = get(4);
    if (!kind) return std::nullopt;
    int skip = *kind == STROKE ? 3 + 2 + 6 : *kind == SHAPE ? 3 + 2 + 2 : *kind == TEXT ? 3 + 2 : *kind == PIN ? 0 : -1;
    if (skip < 0 || !get(skip)) return std::nullopt;
    std::optional<uint32_t> x = get(10), y = get(10);
    if (!x || !y) return std::nullopt;
    return std::make_pair((int)*x, (int)*y);
}

inline std::vector<uint8_t> invite(const std::string& owner, uint16_t board, const std::string& title)
{
    std::vector<uint8_t> out{INVITE};
    std::vector<uint8_t> c = callBytes(owner);
    out.insert(out.end(), c.begin(), c.end());
    put16(out, board);
    std::vector<uint8_t> coded = ragtime::text::HamText::encode(title);
    if (coded.size() > 64) coded.resize(64);
    out.push_back((uint8_t)coded.size());
    out.insert(out.end(), coded.begin(), coded.end());
    return out;
}

// One board as the bot holds it: each batch by (author, number), with the
// time that orders it and its bytes.
struct Held
{
    std::map<std::pair<std::string, uint16_t>, std::pair<uint32_t, std::vector<uint8_t>>> batches;

    void add(const std::string& author, uint32_t time, const std::vector<uint8_t>& data)
    {
        Head h;
        size_t at = 0;
        if (!readHead(data, h, at) || h.type != BATCH) return;
        batches.emplace(std::make_pair(author, h.number), std::make_pair(time, data));
    }

    // Each author's highest batch number held.
    std::map<std::string, uint16_t> tops() const
    {
        std::map<std::string, uint16_t> out;
        for (const auto& b : batches) out[b.first.first] = std::max(out[b.first.first], b.first.second);
        return out;
    }

    // The board's stamp: the first 16 bits of SHA-256 over "author/number"
    // of every batch held, in order, joined by ";".
    uint16_t stamp() const
    {
        if (batches.empty()) return 0;
        std::string text;
        for (const auto& b : batches)
        {
            if (!text.empty()) text += ';';
            text += b.first.first + "/" + std::to_string(b.first.second);
        }
        ragtime::files::Sha256::Digest d =
            ragtime::files::Sha256::of(reinterpret_cast<const uint8_t*>(text.data()), text.size());
        return (uint16_t)((d[0] << 8) | d[1]);
    }

    // A tally of the board: its stamp and each author's top.
    std::vector<uint8_t> tally(const std::string& owner, uint16_t board) const
    {
        std::vector<uint8_t> out{TALLY};
        std::vector<uint8_t> c = callBytes(owner);
        out.insert(out.end(), c.begin(), c.end());
        put16(out, board);
        put16(out, stamp());
        std::map<std::string, uint16_t> t = tops();
        out.push_back((uint8_t)t.size());
        for (const auto& a : t)
        {
            std::vector<uint8_t> ac = callBytes(a.first);
            out.insert(out.end(), ac.begin(), ac.end());
            put16(out, a.second);
        }
        return out;
    }

    // A tally heard (after its head): its stamp and each author's top.
    static bool readTally(const std::vector<uint8_t>& d, size_t at, uint16_t& stamp,
                          std::map<std::string, uint16_t>& tops)
    {
        if (at + 3 > d.size()) return false;
        stamp = (uint16_t)((d[at] << 8) | d[at + 1]);
        int count = d[at + 2];
        at += 3;
        for (int i = 0; i < count; i++)
        {
            std::string author;
            if (!readCall(d, at, author) || at + 2 > d.size()) return false;
            tops[author] = (uint16_t)((d[at] << 8) | d[at + 1]);
            at += 2;
        }
        return true;
    }

    // Batches a tally names that aren't held, by gaps below its tops.
    size_t lacking(const std::map<std::string, uint16_t>& named) const
    {
        size_t count = 0;
        for (const auto& a : named)
        {
            size_t held = 0;
            for (const auto& b : batches)
            {
                if (b.first.first == a.first && b.first.second <= a.second) held++;
            }
            if (a.second > held) count += a.second - held;
        }
        return count;
    }

    uint16_t next(const std::string& author) const
    {
        uint16_t top = 0;
        for (const auto& b : batches)
        {
            if (b.first.first == author && b.first.second > top) top = b.first.second;
        }
        return (uint16_t)(top + 1);
    }

    // The summary of what is held: per author the top batch and a bitmap
    // of those below it, a byte at a time.
    std::vector<uint8_t> have(const std::string& owner, uint16_t board) const
    {
        std::map<std::string, std::set<uint16_t>> by;
        for (const auto& b : batches) by[b.first.first].insert(b.first.second);
        std::vector<uint8_t> out{HAVE};
        std::vector<uint8_t> c = callBytes(owner);
        out.insert(out.end(), c.begin(), c.end());
        put16(out, board);
        out.push_back((uint8_t)by.size());
        for (const auto& a : by)
        {
            std::vector<uint8_t> ac = callBytes(a.first);
            out.insert(out.end(), ac.begin(), ac.end());
            uint16_t top = *a.second.rbegin();
            put16(out, top);
            std::vector<uint8_t> bits(((size_t)top - 1 + 7) / 8, 0);
            for (uint16_t n : a.second)
            {
                if (n >= 1 && n < top) bits[(n - 1) / 8] |= (uint8_t)(0x80 >> ((n - 1) % 8));
            }
            out.insert(out.end(), bits.begin(), bits.end());
        }
        return out;
    }

    // A far end's summary or request (after its head): what it holds.
    static bool readHave(const std::vector<uint8_t>& d, size_t at, std::set<std::pair<std::string, uint16_t>>& held)
    {
        if (at >= d.size()) return false;
        int count = d[at++];
        for (int i = 0; i < count; i++)
        {
            std::string author;
            if (!readCall(d, at, author) || at + 2 > d.size()) return false;
            uint16_t top = (uint16_t)((d[at] << 8) | d[at + 1]);
            at += 2;
            if (top > 0) held.insert({author, top});
            size_t n = ((size_t)top - 1 + 7) / 8;
            if (top == 0) n = 0;
            if (at + n > d.size()) return false;
            for (size_t k = 0; k < n * 8; k++)
            {
                uint16_t number = (uint16_t)(k + 1);
                if (number < top && (d[at + k / 8] & (0x80 >> (k % 8)))) held.insert({author, number});
            }
            at += n;
        }
        return true;
    }

    // Copies of what the far end lacks, in records of at most `room`.
    std::vector<std::vector<uint8_t>> copiesFor(const std::set<std::pair<std::string, uint16_t>>& theirs,
                                                size_t room) const
    {
        std::vector<std::vector<uint8_t>> out;
        std::vector<uint8_t> rec;
        int count = 0;
        for (const auto& b : batches)
        {
            if (theirs.count(b.first)) continue;
            std::vector<uint8_t> one = callBytes(b.first.first);
            uint32_t t = b.second.first;
            for (int s = 24; s >= 0; s -= 8) one.push_back((uint8_t)(t >> s));
            one.push_back((uint8_t)b.second.second.size());
            one.insert(one.end(), b.second.second.begin(), b.second.second.end());
            if (!rec.empty() && (rec.size() + one.size() > room || count == 255))
            {
                rec[1] = (uint8_t)count;
                out.push_back(rec);
                rec.clear();
            }
            if (rec.empty())
            {
                rec = {COPIES, 0};
                count = 0;
            }
            rec.insert(rec.end(), one.begin(), one.end());
            count++;
        }
        if (!rec.empty())
        {
            rec[1] = (uint8_t)count;
            out.push_back(rec);
        }
        return out;
    }

    // Copies heard: (author, time, batch bytes).
    static std::vector<std::tuple<std::string, uint32_t, std::vector<uint8_t>>> readCopies(const std::vector<uint8_t>& d)
    {
        std::vector<std::tuple<std::string, uint32_t, std::vector<uint8_t>>> out;
        if (d.size() < 2 || d[0] != COPIES) return out;
        size_t at = 2;
        for (int i = 0; i < d[1]; i++)
        {
            std::string author;
            if (!readCall(d, at, author) || at + 5 > d.size()) break;
            uint32_t t = ((uint32_t)d[at] << 24) | ((uint32_t)d[at + 1] << 16) | ((uint32_t)d[at + 2] << 8) | d[at + 3];
            size_t n = d[at + 4];
            at += 5;
            if (at + n > d.size()) break;
            out.emplace_back(author, t, std::vector<uint8_t>(d.begin() + (long)at, d.begin() + (long)(at + n)));
            at += n;
        }
        return out;
    }
};

// A little drawing at (x, y): a face, for the bot to sign with.
inline void face(Batch& b, int x, int y, int colour)
{
    std::vector<std::pair<int, int>> ring;
    const int r = 40;
    for (int i = 0; i <= 24; i++)
    {
        // A circle by its 24 corners, without <cmath>: a table of the
        // first quarter's cosines, times 1000.
        static const int COS[7] = {1000, 966, 866, 707, 500, 259, 0};
        int q = i % 24 / 6, k = i % 6;
        int c = COS[k], s = COS[6 - k];
        int dx = q == 0 ? c : q == 1 ? -s : q == 2 ? -c : s;
        int dy = q == 0 ? s : q == 1 ? c : q == 2 ? -s : -c;
        ring.push_back({x + dx * r / 1000, y + dy * r / 1000});
    }
    b.stroke(colour, 1, ring);
    b.stroke(colour, 2, {{x - 14, y - 12}});
    b.stroke(colour, 2, {{x + 14, y - 12}});
    b.stroke(colour, 1, {{x - 20, y + 10}, {x - 10, y + 20}, {x, y + 23}, {x + 10, y + 20}, {x + 20, y + 10}});
}

// A tick beside (x, y): the bot's "seen it".
inline void tick(Batch& b, int x, int y, int colour)
{
    b.stroke(colour, 1, {{x + 20, y - 10}, {x + 28, y}, {x + 46, y - 26}});
}

} // namespace telautograph

#endif
