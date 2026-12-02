#ifndef RAGTIME_SPELL_BACKEND_H
#define RAGTIME_SPELL_BACKEND_H

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

// The system's own spell checker, found at run time, never linked, so
// Ragtime runs the same without one:
//  - Linux and the other Unixes: Enchant 2 (libenchant-2, the GNOME and KDE
//    dictionaries: Hunspell, Nuspell, Aspell), else Hunspell itself
//    (libhunspell-1.7) with the .dic and .aff files in the usual folders.
//  - Windows 8 and later: the Windows spell checker (ISpellChecker).
//  - macOS: none here; the entry lines turn on the Mac's own checking
//    (wxTextCtrl::EnableProofCheck) instead.
// Words go in and out as UTF-8. No wx, so it is tested without a window.
class SpellBackend
{
public:
    virtual ~SpellBackend() = default;

    // True when the dictionary knows the word.
    virtual bool known(const std::string& word) = 0;
    // Its best guesses for a word it doesn't know, best first.
    virtual std::vector<std::string> suggest(const std::string& word, size_t most) = 0;
    // The dictionary's language as the system names it (en_US, en-GB).
    virtual std::string language() const = 0;
    // Where it came from: "Enchant", "Hunspell" or "Windows".
    virtual std::string source() const = 0;
};

// The languages the system has a dictionary for, sorted.
std::vector<std::string> spellLanguages();

// The checker for the first of the languages it has a dictionary for (en_US
// and en-US are the same; en finds en_US or any other en_), or nullptr when
// there is none or no checker.
std::unique_ptr<SpellBackend> openSpellBackend(const std::vector<std::string>& languages);

#endif
