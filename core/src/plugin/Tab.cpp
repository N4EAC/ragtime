#include "ragtime/plugin/Tab.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ragtime::plugin
{

namespace
{

int hexDigit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool finite(const json::Value& v, double& out)
{
    if (!v.isNumber() || !std::isfinite(v.number)) return false;
    out = v.number;
    return true;
}

std::string str(const json::Value& v, const char* key, size_t max = 400)
{
    const std::string* s = v.stringAt(key);
    if (s == nullptr) return std::string();
    return s->size() > max ? s->substr(0, max) : *s;
}

bool parseOption(const json::Value& v, Option& o, std::string& error)
{
    if (!v.isObject())
    {
        error = "an option isn't an object";
        return false;
    }
    o.value = str(v, "value", 64);
    o.label = str(v, "label", 80);
    o.tip = str(v, "tip");
    if (const json::Value* c = v.member("colour"))
    {
        if (!parseColour(*c, o.colour))
        {
            error = "an option's colour isn't #rrggbb";
            return false;
        }
    }
    return true;
}

bool parseOptions(const json::Value& v, std::vector<Option>& out, std::string& error)
{
    const json::Value* list = v.arrayAt("options");
    out.clear();
    if (list == nullptr) return true;
    if (list->items.size() > MAX_CONTROLS)
    {
        error = "too many options";
        return false;
    }
    for (const json::Value& item : list->items)
    {
        Option o;
        if (!parseOption(item, o, error)) return false;
        out.push_back(std::move(o));
    }
    return true;
}

// A table's columns and rows: each row a cell for each column, short
// rows filled out with empty cells.
bool parseTable(const json::Value& v, Control& c, std::string& error)
{
    const json::Value* columns = v.arrayAt("columns");
    if (columns == nullptr || columns->items.empty() || columns->items.size() > MAX_TABLE_COLUMNS)
    {
        error = "a table has 1 to 12 columns";
        return false;
    }
    for (const json::Value& col : columns->items)
    {
        Column k;
        if (col.isString())
        {
            k.label = col.string.size() > 80 ? col.string.substr(0, 80) : col.string;
        }
        else if (col.isObject())
        {
            k.label = str(col, "label", 80);
            k.right = str(col, "align", 8) == "right";
        }
        else
        {
            error = "a table's column isn't words or an object";
            return false;
        }
        c.columns.push_back(std::move(k));
    }
    const json::Value* rows = v.arrayAt("rows");
    if (rows == nullptr) return true;
    if (rows->items.size() > MAX_LIST_ROWS)
    {
        error = "a table has 2000 rows at most";
        return false;
    }
    for (const json::Value& row : rows->items)
    {
        TableRow r;
        r.id = row.isObject() ? str(row, "id", 64) : std::string();
        const json::Value* cells = row.isObject() ? row.arrayAt("cells") : nullptr;
        if (r.id.empty() || cells == nullptr)
        {
            error = "a table's row needs an id and cells";
            return false;
        }
        for (const json::Value& cell : cells->items)
        {
            if (r.cells.size() == c.columns.size()) break;
            std::string text = cell.isString() ? cell.string : cell.isNumber() ? json::write(cell) : std::string();
            r.cells.push_back(text.size() > 200 ? text.substr(0, 200) : text);
        }
        r.cells.resize(c.columns.size());
        c.rows.push_back(std::move(r));
    }
    return true;
}

bool parseControl(const json::Value& v, Control& c, std::string& error)
{
    if (!v.isObject())
    {
        error = "a control isn't an object";
        return false;
    }
    const std::string kind = str(v, "kind", 16);
    if (kind == "button") c.kind = Control::Kind::Button;
    else if (kind == "choice") c.kind = Control::Kind::Choice;
    else if (kind == "menu") c.kind = Control::Kind::Menu;
    else if (kind == "check") c.kind = Control::Kind::Check;
    else if (kind == "label") c.kind = Control::Kind::Label;
    else if (kind == "entry") c.kind = Control::Kind::Entry;
    else if (kind == "slider") c.kind = Control::Kind::Slider;
    else if (kind == "list") c.kind = Control::Kind::List;
    else if (kind == "table") c.kind = Control::Kind::Table;
    else if (kind == "space") c.kind = Control::Kind::Space;
    else if (kind == "stretch") c.kind = Control::Kind::Stretch;
    else
    {
        error = "no such control kind: " + kind;
        return false;
    }
    c.id = str(v, "id", 64);
    c.label = str(v, "label", 200);
    c.tip = str(v, "tip");
    c.enabled = v.boolAt("enabled").value_or(true);
    c.checked = v.boolAt("checked").value_or(false);
    c.value = str(v, "value", 2000);
    c.placeholder = str(v, "placeholder", 200);
    if (auto max = v.numberAt("max"))
    {
        if (!std::isfinite(*max) || *max < 1) *max = 1;
        c.max = *max > 2000 ? 2000 : (size_t)*max;
    }
    c.live = v.boolAt("live").value_or(false);
    c.follow = v.boolAt("follow").value_or(false);
    if (c.kind == Control::Kind::Slider)
    {
        c.lo = v.numberAt("lo").value_or(0);
        c.hi = v.numberAt("hi").value_or(100);
        c.step = v.numberAt("step").value_or(1);
        c.number = v.numberAt("value").value_or(c.lo);
        if (!std::isfinite(c.lo) || !std::isfinite(c.hi) || !std::isfinite(c.step) || !std::isfinite(c.number)
            || c.hi <= c.lo || c.step <= 0 || (c.hi - c.lo) / c.step > 100000)
        {
            error = "a slider needs lo < hi and a step that makes at most 100000 of them";
            return false;
        }
        c.number = std::min(c.hi, std::max(c.lo, c.number));
        c.value.clear();
    }
    bool needsId = c.kind == Control::Kind::Button || c.kind == Control::Kind::Choice || c.kind == Control::Kind::Menu
                   || c.kind == Control::Kind::Check || c.kind == Control::Kind::Entry
                   || c.kind == Control::Kind::Slider || c.kind == Control::Kind::List
                   || c.kind == Control::Kind::Table;
    if (needsId && c.id.empty())
    {
        error = "a " + kind + " needs an id";
        return false;
    }
    if (!parseOptions(v, c.options, error)) return false;
    if (c.kind == Control::Kind::Table) return parseTable(v, c, error);
    if (const json::Value* items = v.arrayAt(c.kind == Control::Kind::List ? "rows" : "items"))
    {
        if (c.kind == Control::Kind::List)
        {
            // A list may be long: a chat's lines, a game's moves.
            if (items->items.size() > MAX_LIST_ROWS)
            {
                error = "a list has 2000 rows at most";
                return false;
            }
            for (const json::Value& row : items->items)
            {
                PopupItem r;
                r.id = str(row, "id", 64);
                r.label = str(row, "label", 400);
                if (!row.isObject() || r.id.empty())
                {
                    error = "a list's row needs an id";
                    return false;
                }
                c.items.push_back(std::move(r));
            }
        }
        else if (!parsePopup(*items, c.items, error))
        {
            return false;
        }
    }
    return true;
}

bool parseCanvas(const json::Value& v, CanvasSpec& c, std::string& error)
{
    c = CanvasSpec();
    if (v.isNull()) return true;
    if (!v.isObject())
    {
        error = "canvas isn't an object";
        return false;
    }
    c.present = true;
    if (const json::Value* bg = v.member("background"))
    {
        if (!parseColour(*bg, c.background))
        {
            error = "canvas background isn't #rrggbb";
            return false;
        }
    }
    if (const json::Value* layers = v.arrayAt("layers"))
    {
        c.layers.clear();
        for (const json::Value& l : layers->items)
        {
            if (!l.isString() || !validTabId(l.string))
            {
                error = "a layer's name isn't one";
                return false;
            }
            for (const std::string& had : c.layers)
            {
                if (had == l.string)
                {
                    error = "layer " + l.string + " is named twice";
                    return false;
                }
            }
            c.layers.push_back(l.string);
        }
        if (c.layers.empty() || c.layers.size() > MAX_LAYERS)
        {
            error = "a canvas has 1 to 8 layers";
            return false;
        }
    }
    c.hover = v.boolAt("hover").value_or(false);
    c.keys = v.boolAt("keys").value_or(false);
    return true;
}

bool section(const json::Value& params, const char* key, std::vector<Control>& out, std::string& error)
{
    const json::Value* list = params.member(key);
    if (list == nullptr) return true;
    if (list->isNull())
    {
        out.clear();
        return true;
    }
    if (!parseControls(*list, out, error))
    {
        error = std::string(key) + ": " + error;
        return false;
    }
    return true;
}

bool numbers(const json::Value& op, size_t from, size_t count, std::vector<double>& out)
{
    if (op.items.size() < from + count) return false;
    for (size_t i = 0; i < count; i++)
    {
        double d = 0;
        if (!finite(op.items[from + i], d)) return false;
        out.push_back(d);
    }
    return true;
}

bool points(const json::Value& v, size_t least, std::vector<double>& out)
{
    if (!v.isArray() || v.items.size() % 2 != 0 || v.items.size() < least * 2) return false;
    out.reserve(v.items.size());
    for (const json::Value& n : v.items)
    {
        double d = 0;
        if (!finite(n, d)) return false;
        out.push_back(d);
    }
    return true;
}

bool parseGradient(const json::Value& v, Gradient& g)
{
    const json::Value* lin = v.arrayAt("linear");
    const json::Value* rad = v.arrayAt("radial");
    std::vector<double> at;
    if (lin != nullptr)
    {
        if (!numbers(*lin, 0, 4, at)) return false;
        g.x0 = at[0], g.y0 = at[1], g.x1 = at[2], g.y1 = at[3];
    }
    else if (rad != nullptr)
    {
        if (!numbers(*rad, 0, 3, at) || at[2] <= 0) return false;
        g.radial = true;
        g.x0 = at[0], g.y0 = at[1], g.x1 = at[2];
    }
    else
    {
        return false;
    }
    const json::Value* stops = v.arrayAt("stops");
    if (stops == nullptr || stops->items.size() < 2 || stops->items.size() > 16) return false;
    for (const json::Value& s : stops->items)
    {
        double where = 0;
        Colour c;
        if (!s.isArray() || s.items.size() != 2 || !finite(s.items[0], where) || where < 0 || where > 1
            || !parseColour(s.items[1], c) || c.none)
            return false;
        g.stops.push_back({where, c});
    }
    return true;
}

bool parseOp(const json::Value& v, PaintOp& op)
{
    if (!v.isArray() || v.items.empty() || !v.items[0].isString()) return false;
    const std::string& name = v.items[0].string;
    const auto& a = v.items;
    using K = PaintOp::Kind;
    if (name == "pen")
    {
        op.kind = K::Pen;
        if (a.size() < 2 || !parseColour(a[1], op.colour)) return false;
        if (a.size() > 2 && (!finite(a[2], op.width) || op.width < 0 || op.width > 1000)) return false;
        if (a.size() > 3)
        {
            const json::Value& o = a[3];
            if (!o.isObject()) return false;
            if (const json::Value* dash = o.arrayAt("dash"))
            {
                std::vector<double> d;
                if (!numbers(*dash, 0, 2, d) || d[0] < 0 || d[1] < 0) return false;
                op.dashOn = d[0], op.dashOff = d[1];
            }
            const std::string cap = str(o, "cap", 8);
            if (cap == "butt") op.cap = PaintOp::Cap::Butt;
            else if (cap == "square") op.cap = PaintOp::Cap::Square;
            const std::string join = str(o, "join", 8);
            if (join == "miter") op.join = PaintOp::Join::Miter;
            else if (join == "bevel") op.join = PaintOp::Join::Bevel;
        }
        return true;
    }
    if (name == "brush")
    {
        op.kind = K::Brush;
        if (a.size() != 2) return false;
        if (a[1].isObject())
        {
            Gradient g;
            if (!parseGradient(a[1], g)) return false;
            op.gradient = std::move(g);
            return true;
        }
        return parseColour(a[1], op.colour);
    }
    if (name == "font")
    {
        op.kind = K::Font;
        op.nums.clear();
        if (!numbers(v, 1, 1, op.nums) || op.nums[0] <= 0 || op.nums[0] > 2000) return false;
        if (a.size() > 2)
        {
            if (!a[2].isObject()) return false;
            op.bold = a[2].boolAt("bold").value_or(false);
            op.italic = a[2].boolAt("italic").value_or(false);
            op.text = str(a[2], "family", 16);
        }
        return true;
    }
    if (name == "textcolour")
    {
        op.kind = K::TextColour;
        return a.size() == 2 && parseColour(a[1], op.colour);
    }
    if (name == "lines" || name == "polygon")
    {
        op.kind = name == "lines" ? K::Lines : K::Polygon;
        return a.size() == 2 && points(a[1], name == "lines" ? 1 : 3, op.nums);
    }
    if (name == "rect")
    {
        op.kind = K::Rect;
        if (!numbers(v, 1, 4, op.nums)) return false;
        if (a.size() > 5 && !numbers(v, 5, 1, op.nums)) return false;
        return true;
    }
    if (name == "ellipse" || name == "clip")
    {
        op.kind = name == "ellipse" ? K::Ellipse : K::Clip;
        return numbers(v, 1, 4, op.nums);
    }
    if (name == "text")
    {
        op.kind = K::Text;
        if (!numbers(v, 1, 2, op.nums) || a.size() < 4 || !a[3].isString() || a[3].string.size() > 4000) return false;
        op.text = a[3].string;
        if (a.size() > 4)
        {
            if (!a[4].isString()) return false;
            static const char* const anchors[] = {"nw", "n", "ne", "w", "c", "e", "sw", "s", "se"};
            bool known = false;
            for (const char* k : anchors) known = known || a[4].string == k;
            if (!known) return false;
            op.anchor = a[4].string;
        }
        return true;
    }
    if (name == "image")
    {
        op.kind = K::Image;
        if (a.size() < 6 || !a[1].isString() || !validTabId(a[1].string)) return false;
        op.text = a[1].string;
        return numbers(v, 2, 4, op.nums);
    }
    if (name == "push" || name == "pop")
    {
        op.kind = name == "push" ? K::Push : K::Pop;
        return a.size() == 1;
    }
    if (name == "translate" || name == "scale")
    {
        op.kind = name == "translate" ? K::Translate : K::Scale;
        return numbers(v, 1, 2, op.nums);
    }
    if (name == "rotate")
    {
        op.kind = K::Rotate;
        return numbers(v, 1, 1, op.nums);
    }
    return false;
}

} // namespace

bool parseFontSpec(const json::Value& v, FontSpec& out)
{
    out = FontSpec();
    if (!v.isObject()) return false;
    auto size = v.numberAt("size");
    if (!size || !std::isfinite(*size) || *size <= 0 || *size > 2000) return false;
    out.size = *size;
    out.bold = v.boolAt("bold").value_or(false);
    out.italic = v.boolAt("italic").value_or(false);
    out.family = str(v, "family", 16);
    return true;
}

namespace {

const char* const THEME_NAMES[THEME_COLOURS] = {
    "window", "text", "face", "face_text", "grey", "highlight", "highlight_text",
};

} // namespace

const char* themeColourName(ThemeColour c)
{
    size_t i = (size_t)c;
    return i >= 1 && i <= THEME_COLOURS ? THEME_NAMES[i - 1] : "";
}

ThemeColour themeColourNamed(const std::string& name)
{
    for (size_t i = 0; i < THEME_COLOURS; i++)
        if (name == THEME_NAMES[i]) return (ThemeColour)(i + 1);
    return ThemeColour::None;
}

const Colour& Theme::of(ThemeColour c) const
{
    size_t i = (size_t)c;
    return colours[i >= 1 && i <= THEME_COLOURS ? i - 1 : 0];
}

Colour& Theme::of(ThemeColour c)
{
    size_t i = (size_t)c;
    return colours[i >= 1 && i <= THEME_COLOURS ? i - 1 : 0];
}

bool Theme::operator==(const Theme& o) const
{
    if (dark != o.dark) return false;
    for (size_t i = 0; i < THEME_COLOURS; i++)
        if (colours[i] != o.colours[i]) return false;
    return true;
}

std::string colourString(const Colour& c)
{
    if (c.none) return std::string();
    if (c.theme != ThemeColour::None) return std::string("@") + themeColourName(c.theme);
    static const char* const hex = "0123456789abcdef";
    std::string s = "#";
    for (uint8_t x : {c.r, c.g, c.b})
    {
        s += hex[x >> 4];
        s += hex[x & 15];
    }
    if (c.a != 255)
    {
        s += hex[c.a >> 4];
        s += hex[c.a & 15];
    }
    return s;
}

json::Value themeValue(const Theme& theme)
{
    json::Value v = json::Value::object();
    v.set("dark", json::Value::of(theme.dark));
    for (size_t i = 0; i < THEME_COLOURS; i++)
        v.set(THEME_NAMES[i], json::Value::of(colourString(theme.colours[i])));
    return v;
}

bool parseColour(const json::Value& v, Colour& out)
{
    out = Colour();
    if (v.isNull())
    {
        out.none = true;
        return true;
    }
    if (!v.isString()) return false;
    const std::string& s = v.string;
    if (!s.empty() && s[0] == '@')
    {
        out.theme = themeColourNamed(s.substr(1));
        return out.theme != ThemeColour::None;
    }
    if (s.empty() || s[0] != '#') return false;
    std::vector<int> d;
    for (size_t i = 1; i < s.size(); i++)
    {
        int x = hexDigit(s[i]);
        if (x < 0) return false;
        d.push_back(x);
    }
    if (d.size() == 3)
    {
        out.r = (uint8_t)(d[0] * 17), out.g = (uint8_t)(d[1] * 17), out.b = (uint8_t)(d[2] * 17);
        return true;
    }
    if (d.size() != 6 && d.size() != 8) return false;
    out.r = (uint8_t)(d[0] * 16 + d[1]);
    out.g = (uint8_t)(d[2] * 16 + d[3]);
    out.b = (uint8_t)(d[4] * 16 + d[5]);
    if (d.size() == 8) out.a = (uint8_t)(d[6] * 16 + d[7]);
    return true;
}

bool validTabId(const std::string& id)
{
    if (id.empty() || id.size() > MAX_TAB_ID) return false;
    for (char c : id)
    {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'
                  || c == '.' || c == ':';
        if (!ok) return false;
    }
    return true;
}

bool Control::sameShape(const Control& o) const
{
    if (kind != o.kind || id != o.id || options.size() != o.options.size() || columns != o.columns) return false;
    for (size_t i = 0; i < options.size(); i++)
    {
        if (options[i].value != o.options[i].value || options[i].colour != o.options[i].colour) return false;
    }
    return true;
}

bool parseControls(const json::Value& list, std::vector<Control>& out, std::string& error)
{
    out.clear();
    if (!list.isArray())
    {
        error = "not a list of controls";
        return false;
    }
    if (list.items.size() > MAX_CONTROLS)
    {
        error = "more than 64 controls";
        return false;
    }
    for (const json::Value& item : list.items)
    {
        Control c;
        if (!parseControl(item, c, error)) return false;
        out.push_back(std::move(c));
    }
    return true;
}

bool parsePopup(const json::Value& list, std::vector<PopupItem>& out, std::string& error)
{
    out.clear();
    if (!list.isArray() || list.items.size() > MAX_CONTROLS)
    {
        error = "items isn't a list of at most 64";
        return false;
    }
    for (const json::Value& v : list.items)
    {
        if (!v.isObject())
        {
            error = "an item isn't an object";
            return false;
        }
        PopupItem p;
        p.separator = v.boolAt("separator").value_or(false);
        if (!p.separator)
        {
            p.id = str(v, "id", 64);
            p.label = str(v, "label", 200);
            if (p.id.empty() || p.label.empty())
            {
                error = "an item needs an id and a label";
                return false;
            }
            p.enabled = v.boolAt("enabled").value_or(true);
            p.checked = v.boolAt("checked");
        }
        out.push_back(std::move(p));
    }
    return true;
}

bool parseLayout(const json::Value& params, TabLayout& out, std::string& error)
{
    out = TabLayout();
    if (!params.isObject())
    {
        error = "params isn't an object";
        return false;
    }
    out.title = str(params, "title", 80);
    if (out.title.empty())
    {
        error = "a tab needs a title";
        return false;
    }
    out.status = str(params, "status", 1000);
    if (!section(params, "toolbar", out.toolbar, error) || !section(params, "side", out.side, error)
        || !section(params, "bottom", out.bottom, error))
        return false;
    if (const json::Value* canvas = params.member("canvas"))
    {
        if (!parseCanvas(*canvas, out.canvas, error)) return false;
    }
    return true;
}

bool applyUpdate(const json::Value& params, TabLayout& layout, std::string& error)
{
    if (!params.isObject())
    {
        error = "params isn't an object";
        return false;
    }
    TabLayout next = layout;
    if (const std::string* title = params.stringAt("title"))
    {
        if (title->empty())
        {
            error = "a tab needs a title";
            return false;
        }
        next.title = title->size() > 80 ? title->substr(0, 80) : *title;
    }
    if (params.member("status") != nullptr) next.status = str(params, "status", 1000);
    if (!section(params, "toolbar", next.toolbar, error) || !section(params, "side", next.side, error)
        || !section(params, "bottom", next.bottom, error))
        return false;
    if (const json::Value* canvas = params.member("canvas"))
    {
        if (!parseCanvas(*canvas, next.canvas, error)) return false;
    }
    layout = std::move(next);
    return true;
}

bool parseForm(const json::Value& params, Form& out, std::string& error)
{
    out = Form();
    if (!params.isObject())
    {
        error = "params isn't an object";
        return false;
    }
    out.title = str(params, "title", 120);
    out.text = str(params, "text", 2000);
    if (params.member("ok") != nullptr) out.ok = str(params, "ok", 40);
    if (const json::Value* cancel = params.member("cancel")) out.cancel = cancel->isNull() ? "" : str(params, "cancel", 40);
    if (out.ok.empty()) out.ok = "OK";
    if (const json::Value* fields = params.arrayAt("fields"))
    {
        if (fields->items.size() > 16)
        {
            error = "more than 16 fields";
            return false;
        }
        for (const json::Value& v : fields->items)
        {
            if (!v.isObject())
            {
                error = "a field isn't an object";
                return false;
            }
            Field f;
            const std::string kind = str(v, "kind", 16);
            if (kind == "text") f.kind = Field::Kind::Text;
            else if (kind == "check") f.kind = Field::Kind::Check;
            else if (kind == "choice") f.kind = Field::Kind::Choice;
            else if (kind == "note") f.kind = Field::Kind::Note;
            else
            {
                error = "no such field kind: " + kind;
                return false;
            }
            f.id = str(v, "id", 64);
            if (f.kind != Field::Kind::Note && f.id.empty())
            {
                error = "a " + kind + " field needs an id";
                return false;
            }
            f.label = str(v, "label", 400);
            f.value = str(v, "value", 2000);
            f.checked = v.boolAt("checked").value_or(false);
            f.enabled = v.boolAt("enabled").value_or(true);
            if (auto max = v.numberAt("max"))
                f.max = (!std::isfinite(*max) || *max < 1) ? 1 : (*max > 2000 ? 2000 : (size_t)*max);
            if (!parseOptions(v, f.options, error)) return false;
            if (const json::Value* when = v.objectAt("when"))
            {
                f.whenField = str(*when, "field", 64);
                if (const json::Value* is = when->member("is"))
                {
                    if (is->isBool()) f.whenValue = is->boolean ? "true" : "false";
                    else if (is->isString()) f.whenValue = is->string;
                }
            }
            out.fields.push_back(std::move(f));
        }
    }
    return true;
}

bool parsePaint(const json::Value& ops, std::vector<PaintOp>& out, std::string& error, size_t maxOps)
{
    out.clear();
    if (!ops.isArray())
    {
        error = "ops isn't a list";
        return false;
    }
    if (ops.items.size() > maxOps)
    {
        error = "more than " + std::to_string(maxOps) + " ops";
        return false;
    }
    out.reserve(ops.items.size());
    int depth = 0;
    for (size_t i = 0; i < ops.items.size(); i++)
    {
        PaintOp op;
        if (!parseOp(ops.items[i], op))
        {
            std::string name = ops.items[i].isArray() && !ops.items[i].items.empty() && ops.items[i].items[0].isString()
                                   ? ops.items[i].items[0].string
                                   : std::string("?");
            error = "op " + std::to_string(i) + " (" + name + ") isn't one";
            out.clear();
            return false;
        }
        if (op.kind == PaintOp::Kind::Push) depth++;
        if (op.kind == PaintOp::Kind::Pop && --depth < 0)
        {
            error = "op " + std::to_string(i) + " pops more than was pushed";
            out.clear();
            return false;
        }
        out.push_back(std::move(op));
    }
    return true;
}

} // namespace ragtime::plugin
