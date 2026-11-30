// The spell checker's word picking, ham words and own words, with a pretend
// dictionary (text::SpellCheck).
#include <set>
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/text/Spelling.h"

using namespace ragtime::text;

namespace
{

std::vector<std::string> words(const std::string& line)
{
    std::vector<std::string> out;
    for (const WordSpan& w : wordsToCheck(line)) out.push_back(line.substr(w.start, w.length));
    return out;
}

std::string joined(const std::vector<std::string>& list)
{
    std::string out;
    for (const std::string& w : list) out += (out.empty() ? "" : "|") + w;
    return out;
}

// A dictionary of a few words, case-insensitive as real ones are for
// capitals at the start.
std::set<std::string> dictionary = {"the", "rig", "is", "working", "fine", "today", "don't", "hello", "good",
                                    "morning", "well", "known", "café", "antenna"};
int lookups = 0;

bool known(const std::string& word)
{
    lookups++;
    return dictionary.count(foldCase(word)) != 0;
}

std::string flagged(SpellCheck& check, const std::string& line, bool typing = false)
{
    std::vector<std::string> out;
    for (const WordSpan& w : check.misspelled(line, typing)) out.push_back(line.substr(w.start, w.length));
    return joined(out);
}

} // namespace

int main()
{
    // Pieces with a digit are callsigns, squares, numbers: never looked at.
    CHECK_EQ(joined(words("@W1AW hello from CN87 on 14.105, 73")), std::string("hello|from|on"));
    CHECK_EQ(joined(words("W1AW/P de KC2G/M QRV")), std::string("de|QRV"));
    CHECK_EQ(joined(words("FT8 and JS8Call")), std::string("and"));
    // Punctuation around words goes, apostrophes inside stay.
    CHECK_EQ(joined(words("\"Hello,\" (world)! don't 'quote'")), std::string("Hello|world|don't|quote"));
    CHECK_EQ(joined(words("don\xe2\x80\x99t")), std::string("don\xe2\x80\x99t"));
    // Hyphens and slashes split; dashes and ellipses are punctuation.
    CHECK_EQ(joined(words("well-known rig/antenna")), std::string("well|known|rig|antenna"));
    CHECK_EQ(joined(words("wait\xe2\x80\x94what\xe2\x80\xa6")), std::string("wait|what"));
    // Links, addresses, file names and e.g. are left alone.
    CHECK_EQ(joined(words("see https://example.org or example.com, me@example.net, my_file e.g. here")),
             std::string("see|or|here"));
    // Single letters are left alone; non-ASCII letters are letters.
    CHECK_EQ(joined(words("a I café")), std::string("café"));
    CHECK(words("").empty());
    CHECK(words("   ").empty());
    // Spans are byte offsets.
    {
        auto spans = wordsToCheck("  hi, café!");
        CHECK_EQ(spans.size(), (size_t)2);
        if (spans.size() == 2)
        {
            CHECK_EQ(spans[0].start, (size_t)2);
            CHECK_EQ(spans[0].length, (size_t)2);
            CHECK_EQ(spans[1].start, (size_t)6);
            CHECK_EQ(spans[1].length, (size_t)5);
        }
    }

    // Ham words, whatever the case.
    CHECK(isHamWord("QTH"));
    CHECK(isHamWord("qsl"));
    CHECK(isHamWord("QSOs"));
    CHECK(isHamWord("TNX"));
    CHECK(isHamWord("Tnx"));
    CHECK(isHamWord("ragchew"));
    CHECK(isHamWord("Hamlib"));
    CHECK(isHamWord("qsl\xe2\x80\x99" "d"));
    CHECK(!isHamWord("teh"));
    CHECK(!isHamWord("Q"));
    CHECK(!isHamWord("QTHX"));

    // Own words: one a line, comments and blanks dropped.
    CHECK_EQ(joined(parseWordList("# my words\nSpud\n  Tralfaz  # the dog\n\n\r\nzork\r\n")),
             std::string("Spud|Tralfaz|zork"));

    // No dictionary: nothing is flagged.
    {
        SpellCheck none;
        CHECK(!none.hasDictionary());
        CHECK_EQ(flagged(none, "teh rgi is wrkng "), std::string());
        CHECK(none.accepts("xyzzy"));
    }

    SpellCheck check(known);
    CHECK(check.hasDictionary());
    CHECK_EQ(flagged(check, "Teh rig is wrking fine tnx OM, QTH CN87 "), std::string("Teh|wrking"));
    // The word still being typed isn't flagged until it ends.
    CHECK_EQ(flagged(check, "the rig is wrkin", true), std::string());
    CHECK_EQ(flagged(check, "the rig is wrkin", false), std::string("wrkin"));
    CHECK_EQ(flagged(check, "the rig is wrkin ", true), std::string("wrkin"));
    CHECK_EQ(flagged(check, "wrkin.", true), std::string("wrkin"));

    // The dictionary is asked once a word.
    lookups = 0;
    check.misspelled("zorp zorp zorp ", false);
    check.misspelled("zorp ", false);
    CHECK_EQ(lookups, 1);

    // Own words and ignored words pass, whatever the case.
    check.setOwnWords({"Spud"});
    CHECK_EQ(flagged(check, "spud and SPUD zorp "), std::string("and|zorp"));
    check.ignore("Zorp");
    CHECK_EQ(flagged(check, "zorp ZORP "), std::string());
    // New own words keep what was ignored.
    check.setOwnWords({});
    CHECK_EQ(flagged(check, "spud zorp "), std::string("spud"));

    // The flagged word under a click: inside it or just after it.
    {
        const std::string line = "the wrkng rig";
        WordSpan w = check.flaggedAt(line, 6);
        CHECK_EQ(w.start, (size_t)4);
        CHECK_EQ(w.length, (size_t)5);
        CHECK_EQ(check.flaggedAt(line, 9).length, (size_t)5);
        CHECK_EQ(check.flaggedAt(line, 1).length, (size_t)0);
        CHECK_EQ(check.flaggedAt(line, 12).length, (size_t)0);
    }

    // A new dictionary forgets the old one's answers.
    check.setDictionary([](const std::string&) { return true; });
    CHECK_EQ(flagged(check, "wrkng "), std::string());
    check.setDictionary(nullptr);
    CHECK(!check.hasDictionary());

    return ragtime_test::finish();
}
