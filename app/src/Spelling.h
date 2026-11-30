#ifndef RAGTIME_SPELLING_H
#define RAGTIME_SPELLING_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <wx/menu.h>
#include <wx/textctrl.h>

#include "SpellBackend.h"
#include "ragtime/text/Spelling.h"

class wxFrame;

// Spelling in the entry lines: the system's dictionary (SpellBackend.h),
// the ham words and the operator's own (text::SpellCheck), and the menus.
// Misspelled words get a wavy red underline once they are typed; a
// right-click on one offers the dictionary's guesses, Add to my words and
// Ignore. With no dictionary installed it does nothing and says so in the
// Settings menu. One for the whole window.
class Spelling
{
public:
    static Spelling& get();

    // Reads the settings and opens the dictionary.
    void start();

    // Spelling is checked (the box in Settings > Spelling).
    bool enabled() const { return enabled_; }
    void setEnabled(bool on);
    // A dictionary was found (on the Mac: the system's own, always).
    bool available() const;
    // The language picked, empty for the system's own, and the one in use.
    const std::string& chosenLanguage() const { return chosen_; }
    std::string languageInUse() const;
    void setLanguage(const std::string& tag);
    // The languages with a dictionary, read once.
    const std::vector<std::string>& languages();

    // The words to underline in an entry line's text (UTF-8).
    std::vector<ragtime::text::WordSpan> misspelled(const std::string& utf8, bool typing);

    // The operator's words, kept in ownWordsPath(): read again when the
    // file has changed (on the window coming to the front).
    void addOwnWord(const std::string& word);
    void ignore(const std::string& word);
    void reloadOwnWords();
    std::string ownWordsPath() const;

    // Calls fn whenever the underlines may change (a word added, the
    // language or the box changed), until owner is destroyed.
    void onChange(wxWindow* owner, std::function<void()> fn);

    // Settings > Spelling: the box, the languages and Edit my words.
    void addMenu(wxFrame* frame, wxMenu* settings);

    // An entry line's right-click menu for a misspelled word, and on the
    // Mac the system's own checking. remark draws the line's underlines
    // again (with misspelled()).
    void attach(wxTextCtrl* entry, std::function<void()> remark);

private:
    Spelling() = default;
    void open();
    // The words file, made with its heading if there is none yet.
    std::string wordsFile();
    void changed();
    bool showWordMenu(wxTextCtrl* entry, wxPoint where);

    bool started_ = false;
    bool enabled_ = true;
    std::string chosen_;
    std::unique_ptr<SpellBackend> backend_;
    ragtime::text::SpellCheck check_;
    std::vector<std::string> languages_;
    bool languagesRead_ = false;
    long wordsTime_ = -1;
    struct Listener
    {
        wxWindow* owner;
        std::function<void()> fn;
    };
    std::vector<Listener> listeners_;
};

// Whether the caret is at the end of the line: its last word is still
// being typed.
bool typingAtEnd(const wxTextCtrl* entry);

#endif
