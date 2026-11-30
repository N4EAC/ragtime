#ifndef RAGTIME_TEXT_SPELLING_H
#define RAGTIME_TEXT_SPELLING_H

#include <cstddef>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace ragtime
{
namespace text
{

// The spell checker's side that needs no dictionary: which words of a typed
// line are worth looking up, the ham words no dictionary knows, the
// operator's own words, and the spans to underline. The dictionary itself
// is the system's (Enchant or Hunspell on Linux, the Windows spell checker),
// handed in as a function, so all of this is tested without one.

// A word in a line, as byte offsets into its UTF-8 text.
struct WordSpan
{
    size_t start = 0;
    size_t length = 0;

    bool operator==(const WordSpan& o) const { return start == o.start && length == o.length; }
};

// The words in utf8 a dictionary should see. The line is cut at spaces
// into pieces, and the punctuation around each is dropped. A piece with a
// digit in it is never looked at: callsigns (W1AW, W1AW/P, @KC2G), grid
// squares (CN87), 73, FT8, frequencies and times all have one. Nor is one
// that looks like a link, an address or a file name ("://", "@", "\",
// "_", or a dot between letters, as in example.com or e.g.). The rest are
// split at hyphens and slashes, and each part of two letters or more is a
// word: letters (any non-ASCII byte counts as part of a letter) and
// apostrophes inside them ("don't").
std::vector<WordSpan> wordsToCheck(const std::string& utf8);

// The Q-codes (Q and two letters: QTH, qsl, QRZ) and the ham and radio
// abbreviations a dictionary doesn't know (TNX, FB, OM, ragchew, SWR,
// Hamlib), whatever their case.
bool isHamWord(const std::string& word);

// The operator's own words: one a line, # starts a comment, spaces around
// are dropped.
std::vector<std::string> parseWordList(const std::string& text);

// ASCII letters folded to lower case; other bytes as they are.
std::string foldCase(const std::string& word);

class SpellCheck
{
public:
    // True when the dictionary knows the word (UTF-8).
    using Known = std::function<bool(const std::string& word)>;

    SpellCheck() = default;
    explicit SpellCheck(Known known);

    // A new dictionary (or none: nothing is flagged). Forgets what it knew.
    void setDictionary(Known known);
    bool hasDictionary() const { return static_cast<bool>(known_); }

    // The operator's own words (the file), and words ignored until Ragtime
    // closes; both match whatever the case.
    void setOwnWords(const std::vector<std::string>& words);
    void ignore(const std::string& word);

    // Whether the word passes: a ham word, one of the operator's, ignored,
    // or known to the dictionary. With no dictionary every word passes.
    bool accepts(const std::string& word);

    // The words to underline in a typed line. With typing set, a word that
    // runs to the line's end is still being typed and isn't flagged yet.
    std::vector<WordSpan> misspelled(const std::string& utf8, bool typing);

    // The flagged word at byte offset at (inside it or just after it), or
    // none (length 0).
    WordSpan flaggedAt(const std::string& utf8, size_t at);

private:
    Known known_;
    std::set<std::string> own_;     // folded
    std::set<std::string> ignored_; // folded
    std::unordered_map<std::string, bool> cache_;   // the dictionary's answers
};

} // namespace text
} // namespace ragtime

#endif
