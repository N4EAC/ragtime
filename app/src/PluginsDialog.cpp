#include "PluginsDialog.h"

#include <string>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/filename.h>
#include <wx/listctrl.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "FilesPage.h"
#include "PluginHost.h"
#include "Prefs.h"

namespace
{

wxString utf8(const std::string& s)
{
    return wxString::FromUTF8(s);
}

enum Column
{
    COL_NAME,
    COL_VERSION,
    COL_APP,
    COL_STATE,
    COL_PROBLEM,
};

} // namespace

PluginsDialog::PluginsDialog(wxWindow* parent, PluginHost& host)
    : wxDialog(parent, wxID_ANY, "Plugins", wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      host_(host), timer_(this)
{
    // A plugin installed since Ragtime started shows up now.
    host_.scan();
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    auto* intro = new wxStaticText(
        this, wxID_ANY,
        "A plugin is a program of its own that Ragtime starts and talks to. It sends and hears through "
        "Ragtime alone, on D2G or in a ragchew, within an airtime budget. To install one, put its folder in "
        "the plugins folder (Open the plugins folder, below), then open this window again and switch it on "
        "here. For the plugins in Ragtime's source, plugins/python/install.py does the copying.");
    intro->Wrap(FromDIP(700));
    sizer->Add(intro, 0, wxALL, 10);

    list_ = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(720, 180)),
                           wxLC_REPORT | wxLC_SINGLE_SEL);
    list_->AppendColumn("Plugin", wxLIST_FORMAT_LEFT, FromDIP(160));
    list_->AppendColumn("Version", wxLIST_FORMAT_LEFT, FromDIP(70));
    list_->AppendColumn("App", wxLIST_FORMAT_RIGHT, FromDIP(50));
    list_->AppendColumn("State", wxLIST_FORMAT_LEFT, FromDIP(130));
    list_->AppendColumn("Problem", wxLIST_FORMAT_LEFT, FromDIP(300));
    sizer->Add(list_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

    about_ = new wxStaticText(this, wxID_ANY, "");
    sizer->Add(about_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10);

    auto* row = new wxBoxSizer(wxHORIZONTAL);
    on_ = new wxCheckBox(this, wxID_ANY, "On");
    on_->SetToolTip("Ragtime runs it: with Ragtime, or when it is needed, as the plugin says");
    sends_ = new wxCheckBox(this, wxID_ANY, "May send on the air");
    sends_->SetToolTip("Untick to have it listen only: what it sends is held");
    seals_ = new wxCheckBox(this, wxID_ANY, "May seal");
    seals_->SetToolTip("A plugin that asks for it may send some of what it sends on D2G sealed, so stations that "
                       "miss it ask for repairs, as sealed messages are. Each seal is a transmission of its own. "
                       "Untick, and it sends nothing sealed");
    restart_ = new wxButton(this, wxID_ANY, "Restart");
    row->Add(on_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);
    row->Add(sends_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);
    row->Add(seals_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);
    row->Add(restart_, 0, wxALIGN_CENTER_VERTICAL);
    sizer->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10);

    sizer->Add(new wxStaticText(this, wxID_ANY, "What it wrote last"), 0, wxLEFT | wxRIGHT | wxTOP, 10);
    log_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(720, 200)),
                          wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    log_->SetFont(wxFont(wxFontInfo().Family(wxFONTFAMILY_TELETYPE)));
    sizer->Add(log_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10);

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    auto* folder = new wxButton(this, wxID_ANY, "Open the plugins folder");
    folder->SetToolTip(utf8(pluginsDir()));
    buttons->Add(folder, 0, wxALIGN_CENTER_VERTICAL);
    buttons->AddStretchSpacer();
    buttons->Add(new wxButton(this, wxID_CLOSE, "Close"), 0, wxALIGN_CENTER_VERTICAL);
    sizer->Add(buttons, 0, wxEXPAND | wxALL, 10);
    SetSizerAndFit(sizer);
    SetEscapeId(wxID_CLOSE);

    list_->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent&) { showPicked(); });
    list_->Bind(wxEVT_LIST_ITEM_DESELECTED, [this](wxListEvent&) { showPicked(); });
    on_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) {
        if (!picked().empty()) host_.setOn(picked(), e.IsChecked());
        refresh();
    });
    sends_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) {
        if (!picked().empty()) host_.setSends(picked(), e.IsChecked());
        refresh();
    });
    seals_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) {
        if (!picked().empty()) host_.setSeals(picked(), e.IsChecked());
        refresh();
    });
    restart_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (!picked().empty()) host_.restart(picked());
        refresh();
    });
    folder->Bind(wxEVT_BUTTON, [](wxCommandEvent&) {
        wxFileName::Mkdir(utf8(pluginsDir()), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        openWithDesktop(pluginsDir());
    });
    Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CLOSE); }, wxID_CLOSE);
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); });

    refresh();
    if (list_->GetItemCount() > 0) list_->SetItemState(0, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
    showPicked();
    timer_.Start(500);
    CentreOnParent();
}

std::string PluginsDialog::picked() const
{
    long row = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    const auto& plugins = host_.plugins();
    if (row < 0 || (size_t)row >= plugins.size()) return std::string();
    return plugins[(size_t)row]->manifest.id;
}

void PluginsDialog::refresh()
{
    const auto& plugins = host_.plugins();
    while ((size_t)list_->GetItemCount() > plugins.size()) list_->DeleteItem(list_->GetItemCount() - 1);
    while ((size_t)list_->GetItemCount() < plugins.size()) list_->InsertItem(list_->GetItemCount(), "");
    auto set = [this](long row, int col, const wxString& text) {
        if (list_->GetItemText(row, col) != text) list_->SetItem(row, col, text);
    };
    for (size_t i = 0; i < plugins.size(); i++)
    {
        const PluginHost::Plugin& p = *plugins[i];
        std::string name = p.manifest.name.empty() ? p.manifest.id : p.manifest.name;
        if (p.dev) name += " (--plugin)";
        set((long)i, COL_NAME, utf8(name));
        set((long)i, COL_VERSION, utf8(p.manifest.version));
        set((long)i, COL_APP, p.manifest.app != 0 ? wxString::Format("%u", (unsigned)p.manifest.app) : wxString());
        set((long)i, COL_STATE, PluginHost::stateName(p.state));
        set((long)i, COL_PROBLEM, utf8(p.problem));
    }
    showPicked();
}

void PluginsDialog::showPicked()
{
    std::string id = picked();
    PluginHost::Plugin* p = id.empty() ? nullptr : host_.find(id);
    bool usable = p != nullptr && p->state != PluginHost::State::Broken;
    on_->Enable(usable && !p->dev);
    on_->SetValue(p != nullptr && p->on);
    sends_->Enable(usable && !p->dev);
    sends_->SetValue(p != nullptr && p->sends);
    // Only a plugin whose plugin.json says "seals": true seals anything.
    seals_->Enable(usable && !p->dev && p->manifest.seals);
    seals_->SetValue(p != nullptr && p->manifest.seals && p->seals);
    restart_->Enable(usable && p->on);
    wxString about;
    if (p != nullptr)
    {
        about = utf8(p->folder);
        if (!p->manifest.url.empty()) about += "   " + utf8(p->manifest.url);
    }
    if (about_->GetLabel() != about) about_->SetLabel(about);

    // The log, put again only when it changed.
    size_t lines = p != nullptr ? p->log.size() : 0;
    std::string last = p != nullptr && !p->log.empty() ? p->log.back() : std::string();
    std::string key = id + "\n" + last;
    if (key == shownFor_ && lines == shownLog_) return;
    shownFor_ = key;
    shownLog_ = lines;
    wxString text;
    if (p != nullptr)
    {
        for (const std::string& line : p->log) text += utf8(line) + "\n";
    }
    log_->ChangeValue(text);
    log_->ShowPosition(log_->GetLastPosition());
}
