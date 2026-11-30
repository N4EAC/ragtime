// A plugin's tabs (docs/PLUGINS.md, "Tabs"): what the plugin says a tab
// holds, read from its JSON, and the drawing its paint callback answers
// with. Ragtime keeps the controls (standard widgets the plugin describes)
// and replays the drawing; what is drawn, and what a click on it means, is
// the plugin's. No widgets or drawing here: the app does both.
#ifndef RAGTIME_PLUGIN_TAB_H
#define RAGTIME_PLUGIN_TAB_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ragtime/json/Json.h"

namespace ragtime::plugin
{

// How many tabs a plugin may have open, layers a tab may have, and drawing
// a layer may hold.
constexpr size_t MAX_TABS = 8;
constexpr size_t MAX_LAYERS = 8;
constexpr size_t MAX_PAINT_OPS = 200000;
constexpr size_t MAX_CONTROLS = 64;
constexpr size_t MAX_LIST_ROWS = 2000;     // a list's or a table's
constexpr size_t MAX_TABLE_COLUMNS = 12;
constexpr size_t MAX_MEASURE = 200;     // texts tab.measure takes at once
constexpr size_t MAX_TAB_ID = 32;
// Pictures a plugin hands Ragtime to draw: each, and all of a plugin's.
constexpr size_t MAX_IMAGE_BYTES = 2u * 1024 * 1024;
constexpr size_t MAX_IMAGES_BYTES = 16u * 1024 * 1024;
// Forms and popup menus a plugin may have up at once.
constexpr size_t MAX_ASKS = 3;

// The theme's colours, which a plugin may name instead of giving one
// ("@window", docs/PLUGINS.md "Light and dark"): Ragtime fills in the
// colour of the moment as it draws, so they follow the theme with no
// repaint. Window and Text are a list's or a text field's; Face and
// FaceText the tab's own background and its labels; Grey greyed text;
// Highlight and HighlightText a selection.
enum class ThemeColour : uint8_t
{
    None = 0,
    Window,
    Text,
    Face,
    FaceText,
    Grey,
    Highlight,
    HighlightText,
};
constexpr size_t THEME_COLOURS = 7;
// "window", "text", "face", "face_text", "grey", "highlight",
// "highlight_text"; "" for None.
const char* themeColourName(ThemeColour c);
// The name without its "@"; None when it isn't one.
ThemeColour themeColourNamed(const std::string& name);

struct Colour
{
    uint8_t r = 0, g = 0, b = 0, a = 255;
    bool none = false;      // null: nothing drawn
    ThemeColour theme = ThemeColour::None;  // named: the theme's, as drawn
    bool operator==(const Colour& o) const
    {
        if (none || o.none) return none == o.none;
        if (theme != ThemeColour::None || o.theme != ThemeColour::None) return theme == o.theme;
        return r == o.r && g == o.g && b == o.b && a == o.a;
    }
    bool operator!=(const Colour& o) const { return !(*this == o); }
};

// "#rgb", "#rrggbb" or "#rrggbbaa", a theme colour's name ("@text"), or
// JSON null for none.
bool parseColour(const json::Value& v, Colour& out);
std::string colourString(const Colour& c);

// What a plugin is told of the theme: dark or light, and its colours, in
// the hello answer, each tab.paint and theme.changed.
struct Theme
{
    bool dark = false;
    Colour colours[THEME_COLOURS] = {
        {255, 255, 255}, {0, 0, 0}, {239, 239, 239}, {0, 0, 0}, {128, 128, 128}, {53, 132, 228}, {255, 255, 255},
    };
    const Colour& of(ThemeColour c) const;
    Colour& of(ThemeColour c);
    bool operator==(const Theme& o) const;
    bool operator!=(const Theme& o) const { return !(*this == o); }
};
json::Value themeValue(const Theme& theme);

// A tab's id, the plugin's own: 1 to MAX_TAB_ID of letters, digits and
// "-_.:".
bool validTabId(const std::string& id);

// --- What a tab holds -------------------------------------------------------

struct Option
{
    std::string value;
    std::string label;
    Colour colour{0, 0, 0, 255, true};     // a swatch, when given
    std::string tip;
    bool operator==(const Option& o) const
    {
        return value == o.value && label == o.label && colour == o.colour && tip == o.tip;
    }
};

struct PopupItem
{
    std::string id;
    std::string label;
    bool enabled = true;
    std::optional<bool> checked;    // a tick, when given
    bool separator = false;
    bool operator==(const PopupItem& o) const
    {
        return id == o.id && label == o.label && enabled == o.enabled && checked == o.checked
               && separator == o.separator;
    }
};

// A table's column: its heading, and its cells to the right (numbers).
struct Column
{
    std::string label;
    bool right = false;
    bool operator==(const Column& o) const { return label == o.label && right == o.right; }
};

// A table's row: its id, and a cell for each column.
struct TableRow
{
    std::string id;
    std::vector<std::string> cells;
    bool operator==(const TableRow& o) const { return id == o.id && cells == o.cells; }
};

struct Control
{
    enum class Kind
    {
        Button,     // pressed: tab.control with no value
        Choice,     // one of its options, as buttons in a row: value
        Menu,       // a button with a menu: the item picked
        Check,      // ticked or not: value true or false
        Label,      // words
        Entry,      // a typing line: Enter sends what was typed
        Slider,     // a number between lo and hi, in steps
        List,       // rows to pick from, scrolling: the row's id
        Table,      // rows in columns under headings: the row's id
        Space,      // a small gap
        Stretch,    // pushes what follows to the far end
    };
    Kind kind = Kind::Label;
    std::string id;
    std::string label;
    std::string tip;
    bool enabled = true;
    bool checked = false;           // Check
    std::string value;              // Choice: the option picked; Entry: its text
    std::vector<Option> options;    // Choice
    std::vector<PopupItem> items;   // Menu's items; List's rows (id and label)
    std::string placeholder;        // Entry
    size_t max = 200;               // Entry: characters at most
    double number = 0, lo = 0, hi = 100, step = 1;     // Slider
    bool live = false;              // Entry, Slider: sent as it changes too, not only when done
    bool follow = false;            // List: kept scrolled to its last row as rows come
    std::vector<Column> columns;    // Table
    std::vector<TableRow> rows;     // Table
    bool operator==(const Control& o) const
    {
        return kind == o.kind && id == o.id && label == o.label && tip == o.tip && enabled == o.enabled
               && checked == o.checked && value == o.value && options == o.options && items == o.items
               && placeholder == o.placeholder && max == o.max && number == o.number && lo == o.lo && hi == o.hi
               && step == o.step && live == o.live && follow == o.follow && columns == o.columns && rows == o.rows;
    }
    // The same widgets: only words, ticks, values and greying differ.
    bool sameShape(const Control& o) const;
};

struct CanvasSpec
{
    bool present = false;
    Colour background{255, 255, 255, 255, false};
    std::vector<std::string> layers{"main"};    // painted in this order, the first lowest
    bool hover = false;     // pointer moves with no button down go to the plugin too
    bool keys = false;      // keys pressed on the canvas go to the plugin
    bool operator==(const CanvasSpec& o) const
    {
        return present == o.present && background == o.background && layers == o.layers && hover == o.hover
               && keys == o.keys;
    }
};

struct TabLayout
{
    std::string title;
    std::vector<Control> toolbar;   // a row along the top
    std::vector<Control> side;      // a column at the right
    std::vector<Control> bottom;    // a row along the bottom, above the status line
    std::string status;
    CanvasSpec canvas;
};

// tab.open's params (title, toolbar, side, bottom, status, canvas).
bool parseLayout(const json::Value& params, TabLayout& out, std::string& error);
// tab.update's params: each section given replaces that one.
bool applyUpdate(const json::Value& params, TabLayout& layout, std::string& error);
bool parseControls(const json::Value& list, std::vector<Control>& out, std::string& error);
bool parsePopup(const json::Value& list, std::vector<PopupItem>& out, std::string& error);

// --- Forms: tab.ask ------------------------------------------------------------

struct Field
{
    enum class Kind
    {
        Text,
        Check,
        Choice,     // radio buttons
        Note,       // words only
    };
    Kind kind = Kind::Note;
    std::string id;
    std::string label;
    std::string value;              // Text: its first words; Choice: the option picked
    bool checked = false;           // Check
    std::vector<Option> options;    // Choice
    bool enabled = true;
    // Enabled only while another field has this value (a Choice's value,
    // or "true"/"false" for a Check).
    std::string whenField;
    std::string whenValue;
    size_t max = 200;
};

struct Form
{
    std::string title;
    std::string text;
    std::vector<Field> fields;
    std::string ok = "OK";
    std::string cancel = "Cancel";  // "" for none: a message with one button
};

bool parseForm(const json::Value& params, Form& out, std::string& error);

// --- Drawing ---------------------------------------------------------------------

// tab.measure's font: the same as a paint's "font" op.
struct FontSpec
{
    double size = 14;
    bool bold = false, italic = false;
    std::string family;
};

bool parseFontSpec(const json::Value& v, FontSpec& out);

struct Gradient
{
    bool radial = false;
    // Linear: from (x0, y0) to (x1, y1). Radial: centre (x0, y0), radius x1.
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::vector<std::pair<double, Colour>> stops;
};

struct PaintOp
{
    enum class Kind
    {
        Pen,        // colour (none: no outline), width, dash, cap, join
        Brush,      // colour (none: no fill), or gradient
        Font,       // size in pixels, bold, italic, family
        TextColour,
        Lines,      // a polyline through points, with the pen
        Polygon,    // filled with the brush, outlined with the pen
        Rect,       // x, y, w, h, corner radius
        Ellipse,    // x, y, w, h
        Text,       // x, y, text, anchor
        Image,      // image id, x, y, w, h
        Push,       // keep pen, brush, font, transform and clip
        Pop,
        Translate,  // dx, dy
        Scale,      // sx, sy
        Rotate,     // radians
        Clip,       // x, y, w, h (within the clip so far)
    };
    enum class Cap
    {
        Round,
        Butt,
        Square,
    };
    enum class Join
    {
        Round,
        Miter,
        Bevel,
    };
    Kind kind = Kind::Push;
    std::vector<double> nums;       // points, or the numbers the kind takes
    std::string text;               // Text's words, Image's id, Font's family
    std::string anchor;             // Text: "nw" (the default), "n", "ne", "w", "c", "e", "sw", "s", "se"
    Colour colour;
    double width = 1;
    double dashOn = 0, dashOff = 0; // pixels; 0 for a solid line
    Cap cap = Cap::Round;
    Join join = Join::Round;
    bool bold = false, italic = false;
    std::optional<Gradient> gradient;
};

// A paint callback's answer, {"ops": [...]}: each op an array, its name
// first (docs/PLUGINS.md, "Drawing"). False, with the reason and the op's
// place in error, at the first one that isn't.
bool parsePaint(const json::Value& ops, std::vector<PaintOp>& out, std::string& error,
                size_t maxOps = MAX_PAINT_OPS);

} // namespace ragtime::plugin

#endif
