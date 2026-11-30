// The system's spell checker through SpellBackend, with the words a ham
// types (text::SpellCheck on top). Skipped (77) on a system with no
// English dictionary.
#include <cstdio>
#include <string>
#include <vector>

#include "Check.h"
#include "SpellBackend.h"
#include "ragtime/text/Spelling.h"

int main()
{
    std::unique_ptr<SpellBackend> speller = openSpellBackend({"en_US", "en"});
    if (!speller)
    {
        std::printf("no English dictionary here: skipped\n");
        return 77;
    }
    std::printf("%s, %s\n", speller->source().c_str(), speller->language().c_str());
    CHECK(speller->language().rfind("en", 0) == 0);

    // Listed among the languages.
    bool listed = false;
    for (const std::string& tag : spellLanguages()) listed = listed || tag == speller->language();
    CHECK(listed);

    CHECK(speller->known("antenna"));
    CHECK(speller->known("Hello"));
    CHECK(speller->known("don't"));
    CHECK(!speller->known("wrking"));
    CHECK(!speller->known("teh"));

    bool working = false;
    for (const std::string& guess : speller->suggest("wrking", 6)) working = working || guess == "working";
    CHECK(working);
    CHECK(speller->suggest("wrking", 2).size() <= 2);

    // A line as typed: callsigns, squares, Q-codes and ham words pass.
    ragtime::text::SpellCheck check([&](const std::string& w) { return speller->known(w); });
    const std::string line = "@W1AW tnx fer the QSO OM, ur sigs are FB here in CN87, the antena is up. 73 de KC2G/P";
    std::string flagged;
    for (const auto& w : check.misspelled(line, false)) flagged += line.substr(w.start, w.length) + "|";
    CHECK_EQ(flagged, std::string("antena|"));

    // Nothing for a language there is no dictionary for.
    CHECK(openSpellBackend({"xx_YY"}) == nullptr);
    return ragtime_test::finish();
}
