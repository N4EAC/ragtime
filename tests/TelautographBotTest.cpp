// The bench's Telautograph bytes (tests/TelautographBot.h) against those
// the plugin itself makes (plugins/python/telautograph): the same hex is
// checked in the plugin's tests, test_the_bench_bots_bytes.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Check.h"
#include "TelautographBot.h"

namespace
{

std::string hex(const std::vector<uint8_t>& v)
{
    static const char D[] = "0123456789abcdef";
    std::string out;
    for (uint8_t c : v)
    {
        out += D[c >> 4];
        out += D[c & 15];
    }
    return out;
}

const char* FACE =
    "0194218fc00002000381028fa94c7c392eee63b52e062c450963e53c53a438336236136f36e38d3ac3cb3eb22b24b26c28d2ae2af2a12a22"
    "832642452250c807c9201901072403111ec4d952950d575558c2be2f812199dd61187de8ae5340";

} // namespace

int main()
{
    using namespace telautograph;

    Batch b("W1AW", 2, 3);
    b.open("W1AW's doodles");
    face(b, 512, 300, 4);
    b.text(0, 1, {380, 380}, "Draw here, anyone");
    CHECK_EQ(hex(b.bytes()), std::string(FACE));

    Batch t("AG7EW", 1, 2);
    tick(t, 100, 700, 3);
    CHECK_EQ(hex(t.bytes()), std::string("01077a22d80001000216843c564a1512cc"));
    std::optional<std::pair<int, int>> p = firstPoint(t.bytes());
    CHECK(p && p->first == 120 && p->second == 690);

    CHECK_EQ(hex(invite("AG7EW", 3, "73")), std::string("02077a22d80003020880"));

    Held held;
    held.add("W1AW", 1795905000, b.bytes());
    held.add("AG7EW", 1795905009, t.bytes());
    std::vector<uint8_t> have = held.have("W1AW", 2);
    CHECK_EQ(hex(have), std::string("0394218fc0000202077a22d800020094218fc0000300"));
    Head h;
    size_t at = 0;
    CHECK(readHead(have, h, at) && h.type == HAVE && h.owner == "W1AW" && h.board == 2);
    std::set<std::pair<std::string, uint16_t>> theirs;
    CHECK(Held::readHave(have, at, theirs));
    CHECK(theirs == (std::set<std::pair<std::string, uint16_t>>{{"AG7EW", 2}, {"W1AW", 3}}));

    // A request is a summary with type 5, read the same way.
    std::vector<uint8_t> request = have;
    request[0] = REQUEST;
    CHECK(readHead(request, h, at) && h.type == REQUEST && h.owner == "W1AW" && h.board == 2);
    std::set<std::pair<std::string, uint16_t>> asked;
    CHECK(Held::readHave(request, at, asked) && asked == theirs);

    // What a far end holding only AG7EW's lacks: W1AW's batch, as a copy.
    std::vector<std::vector<uint8_t>> copies = held.copiesFor({{"AG7EW", 2}}, 2000);
    CHECK_EQ(copies.size(), (size_t)1);
    if (copies.size() == 1)
    {
        CHECK_EQ(hex(copies[0]), std::string("040194218fc06b0b55e85f") + FACE);
        auto back = Held::readCopies(copies[0]);
        CHECK(back.size() == 1 && std::get<0>(back[0]) == "W1AW" && std::get<1>(back[0]) == 1795905000
              && std::get<2>(back[0]) == b.bytes());
    }
    // A record room too small for two: two records.
    Held two = held;
    CHECK_EQ(two.copiesFor({}, 100).size(), (size_t)2);
    // Its tally: the stamp, and each author's top.
    CHECK_EQ(held.stamp(), (uint16_t)0x472B);
    std::vector<uint8_t> tally = held.tally("W1AW", 2);
    CHECK_EQ(hex(tally), std::string("0694218fc00002472b02077a22d8000294218fc00003"));
    CHECK(readHead(tally, h, at) && h.type == TALLY && h.owner == "W1AW" && h.board == 2);
    uint16_t stamp = 0;
    std::map<std::string, uint16_t> named;
    CHECK(Held::readTally(tally, at, stamp, named) && stamp == 0x472B);
    CHECK(named == (std::map<std::string, uint16_t>{{"AG7EW", 2}, {"W1AW", 3}}));
    CHECK_EQ(held.lacking(named), (size_t)3);      // AG7EW's 1, W1AW's 1 and 2
    CHECK_EQ(held.lacking({{"AG7EW", 2}}), (size_t)1);
    CHECK_EQ(held.next("AG7EW"), (uint16_t)3);
    CHECK_EQ(held.next("K7ABC"), (uint16_t)1);
    return ragtime_test::finish();
}
