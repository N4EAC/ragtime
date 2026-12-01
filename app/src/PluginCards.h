// Plugins' cards in the Broadcast and Session tabs (docs/PLUGINS.md,
// "Cards in chat"): a plugin's line with a picture it paints under it and
// up to four buttons, on this station only. The line itself is a note row
// in the chat engine; this keeps the rest by the row: the card as the
// plugin last gave it, its picture painted for the window, and which
// plugin's it is, so a click goes back to it.
#ifndef RAGTIME_APP_PLUGIN_CARDS_H
#define RAGTIME_APP_PLUGIN_CARDS_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

#include <wx/string.h>

#include "ragtime/plugin/Link.h"

class PluginTabs;
class wxWindow;

class PluginCards
{
public:
    static constexpr size_t KEPT = 128;     // cards kept per tab, the newest


    explicit PluginCards(const PluginTabs* tabs) : tabs_(tabs) {}
    ~PluginCards();

    // The row a plugin's card already shows in, by its id: 0 for none.
    uint64_t rowOf(const std::string& plugin, const std::string& tab, const std::string& id) const;
    // A card in a row: put there, or put in place of the one there.
    void put(const std::string& tab, uint64_t row, const std::string& plugin, const ragtime::plugin::Card& card);
    // The row is gone from its tab.
    void forget(const std::string& tab, uint64_t row);

    // What goes under the row's line: the picture, linked to "card" when
    // the card has an id, and its buttons, linked to "card:<id>"; "" when
    // the row has no card. `picked`: the row is selected.
    wxString html(const std::string& tab, uint64_t row, bool picked, const wxWindow* window);
    // A click on the row's "card" or "card:<button>" link: the plugin and
    // the card's id. False when the row has no card with an id.
    bool clicked(const std::string& tab, uint64_t row, std::string& plugin, std::string& id) const;

private:
    struct Shown
    {
        std::string plugin;
        ragtime::plugin::Card card;
        std::string memoryName;     // its picture in wxHTML's memory files
        int px = 0, py = 0;         // as painted, in pixels
        double scale = 0;
        ragtime::plugin::Theme theme;   // as painted: another theme paints it again
        bool painted = false;
    };
    using Key = std::pair<std::string, uint64_t>;   // tab, row

    void drop(Shown& s);

    const PluginTabs* tabs_;
    std::map<Key, Shown> shown_;
    int nextName_ = 1;
};

#endif
