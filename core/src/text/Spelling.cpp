#include "ragtime/text/Spelling.h"

#include <algorithm>
#include <cstdint>
#include <unordered_set>
#include <utility>

namespace ragtime
{
namespace text
{

namespace
{

// Ham and radio words, lower case, that a dictionary flags. Q-codes are
// matched by their shape instead (isHamWord).
const char* const HAM_WORDS[] = {
    // CW and chat abbreviations
    "abt", "agn", "ant", "bcnu", "bk", "btu", "cfm", "cl", "condx", "cpy", "cq", "cuagn", "cul", "cw", "de",
    "dr", "dx", "es", "fb", "fer", "fm", "ga", "ge", "gl", "gm", "gn", "gud", "hi", "hpe", "hr", "hrd", "hv",
    "hw", "kn", "mni", "msg", "nr", "nw", "ob", "om", "op", "opr", "pls", "pse", "pwr", "rcvd", "rcvr", "rfi",
    "rig", "rpt", "rprt", "rst", "rx", "sig", "sigs", "sk", "sked", "skeds", "sri", "stn", "tfc", "tks", "tmw",
    "tmrw", "tnx", "tu", "tx", "txt", "ur", "vy", "wkd", "wkg", "wpm", "wx", "xcvr", "xmtr", "xyl", "yl", "trx",
    "nite", "wid", "gd", "hrs", "cuz", "thx", "pkt", "lol", "btw", "imo", "fwiw", "ok", "elmer", "elmers",
    "ragchew", "ragchews", "ragchewed", "ragchewing", "ragchewer", "ragchewers", "hamfest", "hamfests",
    "hamshack", "contester", "contesters", "dxer", "dxers", "dxing", "dxcc", "dxpedition", "dxpeditions",
    "greyline", "grayline", "qsl'd", "qsling", "lids", "sase",
    // modes, bands and gear
    "ssb", "lsb", "usb", "am", "rtty", "psk", "olivia", "contestia", "mfsk", "thor", "jt", "wspr", "ardop",
    "vara", "pactor", "winlink", "aprs", "fldigi", "wsjt", "jtdx", "js", "hf", "vhf", "uhf", "shf", "lf", "mf",
    "swr", "alc", "agc", "ptt", "vfo", "vfos", "cat", "tnc", "tncs", "kiss", "arq", "fec", "snr", "sdr", "sdrs",
    "dsp", "pbt", "nb", "nr", "rit", "xit", "cw", "dbm", "dbi", "dbd", "db", "khz", "mhz", "ghz", "hz", "qrpp",
    "dipole", "dipoles", "yagi", "yagis", "balun", "baluns", "unun", "ununs", "efhw", "ocf", "nvis", "coax",
    "feedline", "feedlines", "hamlib", "rigctld", "rigctl", "icom", "yaesu", "kenwood", "elecraft", "flexradio",
    "ic", "ft", "ts", "kx", "pota", "sota", "iota", "wwff", "arrl", "rsgb", "iaru", "fcc", "ofcom", "ised",
    "dmr", "ysf", "dstar", "fusion", "echolink", "allstar", "repeater", "repeaters", "simplex", "duplex",
    "ctcss", "dcs", "hamclock", "pskreporter", "rbn", "qrz", "eham", "hamqth", "lotw", "eqsl", "adif",
    // Ragtime's own words
    "ragtime", "glissando", "globus", "sotto", "kc2g", "chirp", "chirps", "gearshift",
};

bool isAsciiLetter(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isDigit(unsigned char c)
{
    return c >= '0' && c <= '9';
}

// How many bytes the character at i takes, and what it is to a word.
enum class Kind
{
    Letter,
    Apostrophe,
    Other,
};

std::pair<Kind, size_t> classify(const std::string& s, size_t i)
{
    const unsigned char c = (unsigned char)s[i];
    if (c < 0x80)
    {
        if (isAsciiLetter(c)) return {Kind::Letter, 1};
        if (c == '\'') return {Kind::Apostrophe, 1};
        return {Kind::Other, 1};
    }
    size_t n = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
    if (i + n > s.size()) n = s.size() - i;
    // U+0080 to U+00BF: no-break space, quotes and signs (« » ¡ ¿ °).
    if (c == 0xc2) return {Kind::Other, n};
    // U+2000 to U+206F, general punctuation: dashes, quotes, the ellipsis.
    if (c == 0xe2 && n == 3 && ((unsigned char)s[i + 1] == 0x80 || (unsigned char)s[i + 1] == 0x81))
    {
        // U+2019, the right single quote, is the typographer's apostrophe.
        if ((unsigned char)s[i + 1] == 0x80 && (unsigned char)s[i + 2] == 0x99) return {Kind::Apostrophe, n};
        return {Kind::Other, n};
    }
    return {Kind::Letter, n};
}

bool isSpace(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

// Whether a piece between spaces is never looked at (wordsToCheck).
bool skipPiece(const std::string& piece)
{
    for (unsigned char c : piece)
        if (isDigit(c) || c == '@' || c == '\\' || c == '_') return true;
    return piece.find("://") != std::string::npos;
}

// The words of one piece, from byte from to to of the line.
void wordsOfPiece(const std::string& line, size_t from, size_t to, std::vector<WordSpan>& out)
{
    // The punctuation around it goes.
    size_t a = from, b = to;
    while (a < b && classify(line, a).first != Kind::Letter) a += classify(line, a).second;
    {
        size_t i = a, lastLetterEnd = a;
        while (i < b)
        {
            auto [kind, n] = classify(line, i);
            if (kind == Kind::Letter) lastLetterEnd = i + n;
            i += n;
        }
        b = lastLetterEnd;
    }
    if (a >= b) return;
    // A dot between letters: a domain, a file name, an abbreviation (e.g.).
    for (size_t i = a + 1; i + 1 < b; ++i)
        if (line[i] == '.' && classify(line, i - 1).first == Kind::Letter && isAsciiLetter((unsigned char)line[i + 1]))
            return;
    // Runs of letters with apostrophes inside them.
    size_t i = a;
    while (i < b)
    {
        while (i < b && classify(line, i).first != Kind::Letter) i += classify(line, i).second;
        if (i >= b) break;
        size_t start = i, end = i, letters = 0;
        while (i < b)
        {
            auto [kind, n] = classify(line, i);
            if (kind == Kind::Other) break;
            if (kind == Kind::Letter)
            {
                letters++;
                end = i + n;
            }
            i += n;
        }
        if (letters >= 2) out.push_back({start, end - start});
    }
}

} // namespace

std::vector<WordSpan> wordsToCheck(const std::string& utf8)
{
    std::vector<WordSpan> out;
    size_t i = 0;
    while (i < utf8.size())
    {
        while (i < utf8.size() && isSpace((unsigned char)utf8[i])) ++i;
        size_t start = i;
        while (i < utf8.size() && !isSpace((unsigned char)utf8[i])) ++i;
        if (i > start && !skipPiece(utf8.substr(start, i - start))) wordsOfPiece(utf8, start, i, out);
    }
    return out;
}

std::string foldCase(const std::string& word)
{
    std::string out = word;
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return out;
}

bool isHamWord(const std::string& word)
{
    std::string folded = foldCase(word);
    // The typographer's apostrophe reads as the plain one.
    for (size_t at; (at = folded.find("\xe2\x80\x99")) != std::string::npos;) folded.replace(at, 3, "'");
    // Q-codes, and their plurals (QSOs, QSLs).
    if ((folded.size() == 3 || (folded.size() == 4 && folded[3] == 's')) && folded[0] == 'q' &&
        isAsciiLetter((unsigned char)folded[1]) && isAsciiLetter((unsigned char)folded[2]))
        return true;
    static const std::unordered_set<std::string> words(std::begin(HAM_WORDS), std::end(HAM_WORDS));
    return words.count(folded) != 0;
}

std::vector<std::string> parseWordList(const std::string& text)
{
    std::vector<std::string> out;
    size_t i = 0;
    while (i <= text.size())
    {
        size_t end = text.find('\n', i);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(i, end - i);
        size_t hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        size_t a = 0, b = line.size();
        while (a < b && isSpace((unsigned char)line[a])) ++a;
        while (b > a && isSpace((unsigned char)line[b - 1])) --b;
        if (b > a) out.push_back(line.substr(a, b - a));
        i = end + 1;
    }
    return out;
}

SpellCheck::SpellCheck(Known known) : known_(std::move(known)) {}

void SpellCheck::setDictionary(Known known)
{
    known_ = std::move(known);
    cache_.clear();
}

void SpellCheck::setOwnWords(const std::vector<std::string>& words)
{
    own_.clear();
    for (const std::string& w : words) own_.insert(foldCase(w));
}

void SpellCheck::ignore(const std::string& word)
{
    ignored_.insert(foldCase(word));
}

bool SpellCheck::accepts(const std::string& word)
{
    if (!known_) return true;
    const std::string folded = foldCase(word);
    if (own_.count(folded) != 0 || ignored_.count(folded) != 0 || isHamWord(word)) return true;
    auto it = cache_.find(word);
    if (it != cache_.end()) return it->second;
    // A long session types a lot of words: start again past a few thousand.
    if (cache_.size() > 4096) cache_.clear();
    bool ok = known_(word);
    cache_.emplace(word, ok);
    return ok;
}

std::vector<WordSpan> SpellCheck::misspelled(const std::string& utf8, bool typing)
{
    std::vector<WordSpan> out;
    if (!known_) return out;
    for (const WordSpan& w : wordsToCheck(utf8))
    {
        if (typing && w.start + w.length == utf8.size()) continue;
        if (!accepts(utf8.substr(w.start, w.length))) out.push_back(w);
    }
    return out;
}

WordSpan SpellCheck::flaggedAt(const std::string& utf8, size_t at)
{
    for (const WordSpan& w : misspelled(utf8, false))
        if (at >= w.start && at <= w.start + w.length) return w;
    return {};
}

} // namespace text
} // namespace ragtime
