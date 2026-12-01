#ifndef RAGTIME_KEPT_ROWS_LIST_H
#define RAGTIME_KEPT_ROWS_LIST_H

#include <cstddef>
#include <vector>

#include <wx/htmllbox.h>

// An HTML list redrawn on a clock (the narrow station list, Recent work)
// that rebuilds only the rows whose HTML changed.
//
// Both lists are refreshed once a second, for the "20 s ago" and the
// bells. They used to call RefreshAll each time, which costs far more than
// it looks: wx forgets every row's layout, parses each row's HTML again to
// measure the list, and sets the scroll bar, and GTK answers a scroll bar
// set by laying the window out again. A Ragtime doing nothing spent a
// fifth of a core on it with a few dozen stations in Recent work
// (KM6LYW, 2026-12-01). Here a row's HTML is compared with what wx last
// built, as ChatList does, and only a row that differs is redrawn.
class KeptRowsList : public wxHtmlListBox
{
public:
    KeptRowsList(wxWindow* parent, long style);

    // The list as it now stands, count rows: a new count lays it out
    // again; the same count redraws only the rows whose HTML changed.
    void showRows(size_t count);

protected:
    // A row's HTML, without the picked row's colours (listText adds those).
    virtual wxString rowHtml(size_t n) const = 0;

private:
    wxString OnGetItem(size_t n) const final { return rowHtml(n); }
    wxString OnGetItemMarkup(size_t n) const final;
    // The HTML each row was last built from, as wx asked for it.
    mutable std::vector<wxString> kept_;
};

#endif
