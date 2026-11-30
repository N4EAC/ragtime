#ifndef RAGTIME_TAB_BOOK_H
#define RAGTIME_TAB_BOOK_H

// The main window's tabs. wx draws them itself (wxAuiNotebook), the same on
// Linux, Windows and the Mac, because native tabs have no close button on
// any of them (Jeff, 2026-11-30: an [x] on a plugin's tab). Only the pages
// marked closable get the [x], and a middle click closes those too; the
// tab strip takes the theme's colours as it draws, light or dark. A label
// can be bold (lines not yet seen) or greyed (nothing there), as the
// Session tab is.

#include <functional>
#include <map>
#include <memory>

#include <wx/aui/auibook.h>

class TabBook : public wxAuiNotebook
{
public:
    struct Look
    {
        bool closable = false;
        bool bold = false;
        bool grey = false;
    };
    using Looks = std::map<const wxWindow*, Look>;

    explicit TabBook(wxWindow* parent);

    void setClosable(wxWindow* page, bool closable);
    void setStyle(wxWindow* page, bool bold, bool grey);
    Look look(const wxWindow* page) const;

    // A closable page's [x], or a middle click on its tab. The page stays
    // until the callee removes it.
    void onClose(std::function<void(wxWindow* page)> callback) { onClose_ = std::move(callback); }

    bool DeletePage(size_t page) override;

private:
    void redraw();

    std::shared_ptr<Looks> looks_;
    std::function<void(wxWindow*)> onClose_;
};

#endif
