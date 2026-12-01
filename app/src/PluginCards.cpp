#include "PluginCards.h"

#include <wx/filesys.h>
#include <wx/fs_mem.h>
#include <wx/image.h>
#include <wx/window.h>

#include "Html.h"
#include "PluginTabs.h"

namespace
{

void addMemoryHandlers()
{
    if (!wxFileSystem::HasHandlerForPath("memory:x")) wxFileSystem::AddHandler(new wxMemoryFSHandler);
    if (wxImage::FindHandler(wxBITMAP_TYPE_PNG) == nullptr) wxImage::AddHandler(new wxPNGHandler);
}

wxString escaped(const std::string& s)
{
    wxString out;
    for (wxUniChar c : wxString::FromUTF8(s))
    {
        if (c == '&') out << "&amp;";
        else if (c == '<') out << "&lt;";
        else if (c == '>') out << "&gt;";
        else if (c == '"') out << "&quot;";
        else out << c;
    }
    return out;
}

} // namespace

PluginCards::~PluginCards()
{
    for (auto& [key, s] : shown_) drop(s);
}

uint64_t PluginCards::rowOf(const std::string& plugin, const std::string& tab, const std::string& id) const
{
    if (id.empty()) return 0;
    for (const auto& [key, s] : shown_)
        if (key.first == tab && s.plugin == plugin && s.card.id == id) return key.second;
    return 0;
}

void PluginCards::put(const std::string& tab, uint64_t row, const std::string& plugin,
                      const ragtime::plugin::Card& card)
{
    Shown& s = shown_[{tab, row}];
    drop(s);
    s.plugin = plugin;
    s.card = card;
    // Rows only ever count up, so a tab's first is its oldest: past the
    // most kept, it has long scrolled away or gone with its session.
    size_t inTab = 0;
    for (const auto& [key, shown] : shown_) inTab += key.first == tab ? 1 : 0;
    if (inTab > KEPT) forget(tab, shown_.lower_bound({tab, 0})->first.second);
}

void PluginCards::forget(const std::string& tab, uint64_t row)
{
    auto it = shown_.find({tab, row});
    if (it == shown_.end()) return;
    drop(it->second);
    shown_.erase(it);
}

void PluginCards::drop(Shown& s)
{
    if (!s.memoryName.empty()) wxMemoryFSHandler::RemoveFile(s.memoryName);
    s.memoryName.clear();
    s.painted = false;
}

wxString PluginCards::html(const std::string& tab, uint64_t row, bool picked, const wxWindow* window)
{
    auto it = shown_.find({tab, row});
    if (it == shown_.end()) return wxString();
    Shown& s = it->second;
    const ragtime::plugin::Card& c = s.card;
    wxString out;
    if (c.width > 0 && tabs_ != nullptr)
    {
        double scale = window != nullptr ? window->FromDIP(1000) / 1000.0 : 1.0;
        const ragtime::plugin::Theme theme = PluginTabs::theme();
        if (!s.painted || s.scale != scale || s.theme != theme)
        {
            drop(s);
            addMemoryHandlers();
            wxImage img = tabs_->paintCard(s.plugin, c, scale);
            // A new name each time, so wxHTML never shows one it cached.
            s.memoryName = wxString::Format("ragtime-card-%d.png", nextName_++).ToStdString();
            wxMemoryFSHandler::AddFile(s.memoryName, img, wxBITMAP_TYPE_PNG);
            s.px = img.GetWidth();
            s.py = img.GetHeight();
            s.scale = scale;
            s.theme = theme;
            s.painted = true;
        }
        wxString img = wxString::Format("<img src=\"memory:%s\" width=\"%d\" height=\"%d\">",
                                        wxString(s.memoryName), s.px, s.py);
        out << "<br>" << (c.id.empty() ? img : "<a href=\"card\">" + img + "</a>");
    }
    if (!c.buttons.empty())
    {
        out << "<table cellspacing=\"4\" cellpadding=\"3\" border=\"1\"><tr>";
        for (const ragtime::plugin::CardButton& b : c.buttons)
            out << "<td nowrap>" << htmlLink("card:" + escaped(b.id), escaped(b.label), picked) << "</td>";
        out << "</tr></table>";
    }
    return out;
}

bool PluginCards::clicked(const std::string& tab, uint64_t row, std::string& plugin, std::string& id) const
{
    auto it = shown_.find({tab, row});
    if (it == shown_.end() || it->second.card.id.empty()) return false;
    plugin = it->second.plugin;
    id = it->second.card.id;
    return true;
}
