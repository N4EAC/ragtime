// plugin::parseLayout, applyUpdate, parseForm and parsePaint: a plugin's
// tabs as Ragtime reads them (docs/PLUGINS.md, "Tabs").
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/json/Json.h"
#include "ragtime/plugin/Link.h"
#include "ragtime/plugin/Tab.h"

using namespace ragtime;
using namespace ragtime::plugin;

namespace
{

json::Value J(const std::string& text)
{
    json::Value v;
    std::string error;
    if (!json::parse(text, v, &error)) std::fprintf(stderr, "bad test JSON: %s\n", error.c_str());
    return v;
}

void testColours()
{
    Colour c;
    CHECK(parseColour(J("\"#d62728\""), c));
    CHECK_EQ((int)c.r, 0xd6);
    CHECK_EQ((int)c.b, 0x28);
    CHECK_EQ((int)c.a, 255);
    CHECK(parseColour(J("\"#fff\""), c));
    CHECK_EQ((int)c.g, 255);
    CHECK(parseColour(J("\"#00000080\""), c));
    CHECK_EQ((int)c.a, 0x80);
    CHECK(parseColour(J("null"), c));
    CHECK(c.none);
    CHECK(!parseColour(J("\"red\""), c));
    CHECK(!parseColour(J("\"#12345\""), c));
    CHECK(validTabId("board:3.W1AW-2"));
    CHECK(!validTabId(""));
    CHECK(!validTabId("a b"));

    // The theme's colours, by name.
    CHECK(parseColour(J("\"@text\""), c));
    CHECK(c.theme == ThemeColour::Text);
    CHECK_EQ(colourString(c), std::string("@text"));
    CHECK(parseColour(J("\"@highlight_text\""), c));
    CHECK(c.theme == ThemeColour::HighlightText);
    CHECK(!parseColour(J("\"@paper\""), c));
    CHECK(!parseColour(J("\"@\""), c));
    Colour a, b;
    CHECK(parseColour(J("\"@face\""), a));
    CHECK(parseColour(J("\"#efefef\""), b));
    CHECK(a != b);          // a name is not the colour it names now
    CHECK_EQ(colourString(b), std::string("#efefef"));
    for (size_t i = 1; i <= THEME_COLOURS; i++)
        CHECK(themeColourNamed(themeColourName((ThemeColour)i)) == (ThemeColour)i);
    CHECK(!validTabId(std::string(33, 'a')));
}

void testLayout()
{
    TabLayout t;
    std::string error;
    CHECK(parseLayout(J(R"({"title":"Board · Weather",
        "toolbar":[{"kind":"choice","id":"tool","value":"pen","options":[{"value":"pen","label":"Pen"},
                   {"value":"0","colour":"#000000","tip":"black"}]},
                   {"kind":"space"},
                   {"kind":"menu","id":"board","label":"Board","items":[{"id":"lock","label":"Lock"},
                    {"separator":true},{"id":"close","label":"Close the board","enabled":false}]},
                   {"kind":"stretch"},{"kind":"button","id":"send","label":"Send now","enabled":false}],
        "side":[{"kind":"label","label":"Who"},{"kind":"check","id":"who:W1AW","label":"W1AW","checked":true}],
        "bottom":[{"kind":"entry","id":"chat","placeholder":"Say something","max":80}],
        "status":"Nothing waiting",
        "canvas":{"background":"#e4e4e4","layers":["board","live"],"keys":true}})"),
                      t, error));
    CHECK_EQ(error, std::string());
    CHECK_EQ(t.title, std::string("Board · Weather"));
    CHECK_EQ(t.toolbar.size(), (size_t)5);
    CHECK(t.toolbar[0].kind == Control::Kind::Choice);
    CHECK_EQ(t.toolbar[0].options.size(), (size_t)2);
    CHECK(t.toolbar[0].options[0].colour.none);
    CHECK(!t.toolbar[0].options[1].colour.none);
    CHECK_EQ(t.toolbar[2].items.size(), (size_t)3);
    CHECK(t.toolbar[2].items[1].separator);
    CHECK(!t.toolbar[2].items[2].enabled);
    CHECK(!t.toolbar[4].enabled);
    CHECK(t.side[1].checked);
    CHECK_EQ(t.bottom[0].max, (size_t)80);
    CHECK(t.canvas.present);
    CHECK_EQ(t.canvas.layers.size(), (size_t)2);
    CHECK(t.canvas.keys);
    CHECK(!t.canvas.hover);

    // An update replaces the sections it names, and keeps the rest.
    TabLayout before = t;
    CHECK(applyUpdate(J(R"({"status":"2 waiting","toolbar":[{"kind":"button","id":"send","label":"Send now"}]})"), t,
                      error));
    CHECK_EQ(t.status, std::string("2 waiting"));
    CHECK_EQ(t.toolbar.size(), (size_t)1);
    CHECK(t.side == before.side);
    CHECK(t.canvas == before.canvas);
    CHECK(!applyUpdate(J(R"({"side":[{"kind":"wobble"}]})"), t, error));
    CHECK_EQ(t.status, std::string("2 waiting"));     // a bad update changes nothing

    // Shapes: only words and values differ, or the widgets do.
    Control a = before.toolbar[0], b = before.toolbar[0];
    b.value = "0";
    CHECK(a.sameShape(b));
    b.options[1].colour.r = 1;
    CHECK(!a.sameShape(b));

    // What is refused.
    CHECK(!parseLayout(J(R"({"toolbar":[]})"), t, error));                                 // no title
    CHECK(!parseLayout(J(R"({"title":"x","toolbar":[{"kind":"button"}]})"), t, error));   // no id
    CHECK(!parseLayout(J(R"({"title":"x","canvas":{"layers":["a","a"]}})"), t, error));
    CHECK(!parseLayout(J(R"({"title":"x","canvas":{"layers":[]}})"), t, error));
    CHECK(!parseLayout(J(R"({"title":"x","canvas":{"background":"blue"}})"), t, error));
    CHECK(parseLayout(J(R"({"title":"List only"})"), t, error));
    CHECK(!t.canvas.present);

    // A slider and a list.
    CHECK(parseLayout(J(R"({"title":"Aim","bottom":[
        {"kind":"slider","id":"angle","lo":0,"hi":90,"step":1,"value":45,"live":true},
        {"kind":"list","id":"chat","follow":true,"rows":[{"id":"1","label":"W1AW: hi"},{"id":"2","label":"me: 73"}]}]})"),
                      t, error));
    CHECK(t.bottom[0].kind == Control::Kind::Slider);
    CHECK_EQ(t.bottom[0].number, 45.0);
    CHECK(t.bottom[0].live);
    CHECK(t.bottom[1].kind == Control::Kind::List);
    CHECK_EQ(t.bottom[1].items.size(), (size_t)2);
    CHECK(t.bottom[1].follow);
    CHECK(!parseLayout(J(R"({"title":"x","toolbar":[{"kind":"slider","id":"s","lo":5,"hi":5}]})"), t, error));
    CHECK(!parseLayout(J(R"({"title":"x","toolbar":[{"kind":"list","id":"l","rows":[{"label":"no id"}]}]})"), t, error));

    // A table: headings, a cell per column (short rows filled out, long
    // ones cut), numbers as words.
    CHECK(parseLayout(J(R"({"title":"Boards","side":[
        {"kind":"table","id":"boards","value":"b",
         "columns":["Board",{"label":"Marks","align":"right"}],
         "rows":[{"id":"a","cells":["Net map",12]},{"id":"b","cells":["Short"]},{"id":"c","cells":["x","y","z"]}]}]})"),
                      t, error));
    const Control& table = t.side[0];
    CHECK(table.kind == Control::Kind::Table);
    CHECK_EQ(table.columns.size(), (size_t)2);
    CHECK(!table.columns[0].right);
    CHECK(table.columns[1].right);
    CHECK_EQ(table.columns[1].label, std::string("Marks"));
    CHECK_EQ(table.rows.size(), (size_t)3);
    CHECK_EQ(table.rows[0].cells[1], std::string("12"));
    CHECK_EQ(table.rows[1].cells.size(), (size_t)2);
    CHECK_EQ(table.rows[1].cells[1], std::string());
    CHECK_EQ(table.rows[2].cells.size(), (size_t)2);
    CHECK_EQ(table.value, std::string("b"));
    // New rows keep the widget; new columns make another.
    Control more = table;
    more.rows.pop_back();
    CHECK(more.sameShape(table));
    more.columns[1].right = false;
    CHECK(!more.sameShape(table));
    CHECK(!parseLayout(J(R"({"title":"x","side":[{"kind":"table","id":"t","rows":[]}]})"), t, error));     // no columns
    CHECK(!parseLayout(J(R"({"title":"x","side":[{"kind":"table","id":"t","columns":["A"],"rows":[{"cells":["1"]}]}]})"),
                       t, error));     // a row with no id
    CHECK(!parseLayout(J(R"({"title":"x","side":[{"kind":"table","columns":["A"]}]})"), t, error));       // no id
}

void testForm()
{
    Form f;
    std::string error;
    CHECK(parseForm(J(R"({"title":"New board","fields":[
        {"kind":"text","id":"title","label":"Title","value":"Board with W1AW","max":40},
        {"kind":"choice","id":"home","value":"net","options":[{"value":"net","label":"On D2G"},
                                                             {"value":"ragchew","label":"In a ragchew"}]},
        {"kind":"check","id":"sealed","label":"Seal this board","when":{"field":"home","is":"net"}},
        {"kind":"note","label":"A ragchew board goes only to the station you show it to."}],
        "ok":"Open board"})"),
                    f, error));
    CHECK_EQ(f.fields.size(), (size_t)4);
    CHECK_EQ(f.ok, std::string("Open board"));
    CHECK_EQ(f.cancel, std::string("Cancel"));
    CHECK_EQ(f.fields[0].max, (size_t)40);
    CHECK_EQ(f.fields[2].whenField, std::string("home"));
    CHECK_EQ(f.fields[2].whenValue, std::string("net"));
    CHECK(parseForm(J(R"({"title":"Telautograph","text":"Not a locator.","cancel":null})"), f, error));
    CHECK_EQ(f.cancel, std::string());
    CHECK(!parseForm(J(R"({"fields":[{"kind":"text"}]})"), f, error));
}

void testPaint()
{
    std::vector<PaintOp> ops;
    std::string error;
    CHECK(parsePaint(J(R"([["push"],["scale",0.5,0.5],["pen","#000000",4,{"dash":[6,4],"cap":"butt"}],
        ["brush",null],["lines",[0,0,10,10,20,0]],["brush",{"linear":[0,0,0,100],"stops":[[0,"#fff"],[1,"#000"]]}],
        ["rect",1,2,3,4,2],["ellipse",0,0,8,8],["font",18,{"italic":true}],["textcolour","#333"],
        ["text",5,5,"Hello","c"],["image","tank-teal",0,0,32,20],["rotate",0.5],["clip",0,0,100,100],
        ["polygon",[0,0,4,0,2,3]],["pop"]])"),
                     ops, error));
    CHECK_EQ(error, std::string());
    CHECK_EQ(ops.size(), (size_t)16);
    CHECK(ops[2].kind == PaintOp::Kind::Pen);
    CHECK_EQ(ops[2].width, 4.0);
    CHECK_EQ(ops[2].dashOn, 6.0);
    CHECK(ops[2].cap == PaintOp::Cap::Butt);
    CHECK(ops[3].colour.none);
    CHECK_EQ(ops[4].nums.size(), (size_t)6);
    CHECK(ops[5].gradient.has_value());
    CHECK_EQ(ops[5].gradient->stops.size(), (size_t)2);
    CHECK_EQ(ops[6].nums.size(), (size_t)5);
    CHECK(ops[8].italic);
    CHECK_EQ(ops[10].anchor, std::string("c"));
    CHECK_EQ(ops[11].text, std::string("tank-teal"));

    CHECK(!parsePaint(J(R"([["lines",[0,0,1]]])"), ops, error));        // an odd count
    CHECK(error.find("op 0") != std::string::npos);
    CHECK(ops.empty());
    CHECK(!parsePaint(J(R"([["polygon",[0,0,1,1]]])"), ops, error));    // two points
    CHECK(!parsePaint(J(R"([["pop"]])"), ops, error));
    CHECK(!parsePaint(J(R"([["text",0,0,"x","middle"]])"), ops, error));
    CHECK(!parsePaint(J(R"([["wobble"]])"), ops, error));
    CHECK(!parsePaint(J(R"([["pen","#000",-1]])"), ops, error));
    CHECK(!parsePaint(J(R"([["rect",0,0,1]])"), ops, error));
    CHECK(!parsePaint(J(R"({"ops":[]})"), ops, error));
    CHECK(!parsePaint(J(R"([["push"],["push"]])"), ops, error, 1));     // too many
    CHECK(parsePaint(J(R"([["push"]])"), ops, error));                 // left pushed: Ragtime pops it
}

// A Link with a pretend plugin on its far end and a pretend app beside it.
struct Bench
{
    std::vector<json::Value> got;               // lines Ragtime wrote the plugin
    std::vector<std::string> opened, gone, painted;
    std::vector<std::vector<std::string>> refreshed;
    std::vector<PaintOp> lastOps;
    TabLayout lastLayout;
    bool lastFocus = false;
    std::vector<uint64_t> asks, popups;
    Form lastForm;
    int bells = 0;
    Link link;

    explicit Bench(const std::string& hello = R"({"jsonrpc":"2.0","id":1,"method":"hello","params":{"api":1,"app":3}})",
                   const std::string& commit = std::string())
        : link(manifest(commit), callbacks())
    {
        link.setStation({"AG7EW", "CN85pm"});
        say(hello);
    }

    static Manifest manifest(const std::string& commit)
    {
        Manifest m;
        m.commit = commit;
        m.id = "telautograph";
        m.name = "Telautograph";
        m.app = 3;
        m.run = {"python3"};
        return m;
    }

    Link::Callbacks callbacks()
    {
        Link::Callbacks cb;
        cb.write = [this](const std::string& line) {
            json::Value v;
            std::string error;
            CHECK(json::parse(line.substr(0, line.size() - 1), v, &error));
            got.push_back(v);
        };
        cb.tabChanged = [this](const std::string& tab, const TabLayout& layout, bool isNew, bool focus) {
            if (isNew) opened.push_back(tab);
            lastLayout = layout;
            lastFocus = focus;
        };
        cb.tabGone = [this](const std::string& tab) { gone.push_back(tab); };
        cb.tabRefresh = [this](const std::string&, const std::vector<std::string>& layers) {
            refreshed.push_back(layers);
        };
        cb.painted = [this](const std::string& tab, const std::string& layer, std::vector<PaintOp> ops) {
            painted.push_back(tab + "/" + layer);
            lastOps = std::move(ops);
        };
        cb.image = [](const std::string&, const std::vector<uint8_t>& png) {
            return png.size() >= 4 && png[1] == 'P' ? std::string() : std::string("not a PNG");
        };
        cb.ask = [this](uint64_t token, const std::string&, const Form& f) {
            asks.push_back(token);
            lastForm = f;
        };
        cb.popup = [this](uint64_t token, const std::string&, const std::vector<PopupItem>&) {
            popups.push_back(token);
        };
        cb.bell = [this]() { bells++; };
        cb.measure = [](const FontSpec& font, const std::vector<std::string>& texts) {
            std::vector<std::pair<double, double>> out;
            for (const std::string& t : texts) out.push_back({font.size * 0.5 * (double)t.size(), font.size * 1.2});
            return out;
        };
        return cb;
    }

    void say(const std::string& line, uint64_t nowMs = 0) { link.onLine(line, nowMs); }

    const json::Value* last(const std::string& method) const
    {
        for (auto it = got.rbegin(); it != got.rend(); ++it)
        {
            const std::string* m = it->stringAt("method");
            if (m != nullptr && *m == method) return &*it;
        }
        return nullptr;
    }
    const json::Value* answer(double id) const
    {
        for (auto it = got.rbegin(); it != got.rend(); ++it)
        {
            auto n = it->numberAt("id");
            if (n && *n == id && it->member("method") == nullptr) return &*it;
        }
        return nullptr;
    }
    bool ok(double id) const { return answer(id) != nullptr && answer(id)->member("result") != nullptr; }
    size_t count(const std::string& method) const
    {
        size_t n = 0;
        for (const json::Value& v : got)
        {
            const std::string* m = v.stringAt("method");
            if (m != nullptr && *m == method) n++;
        }
        return n;
    }
};

// A plugin's commit: plugin.json's, and what its hello says.
void testHelloCommit()
{
    {
        Bench b(R"({"jsonrpc":"2.0","id":1,"method":"hello","params":{"api":1,"app":3,"version":"0.2.0"}})", "da438c7");
        CHECK(b.link.started());
        CHECK_EQ(b.link.commit(), std::string("da438c7"));
        CHECK(!b.link.commitDiffers());
    }
    {
        Bench b(R"({"jsonrpc":"2.0","id":1,"method":"hello","params":{"api":1,"app":3,"commit":"DA438C7E0F"}})",
                "da438c7");
        CHECK_EQ(b.link.commit(), std::string("da438c7e0f"));
        CHECK(!b.link.commitDiffers());     // the same commit, longer
    }
    {
        Bench b(R"({"jsonrpc":"2.0","id":1,"method":"hello","params":{"api":1,"app":3,"commit":"1234abc"}})",
                "da438c7");
        CHECK(b.link.commitDiffers());
    }
    {
        Bench b(R"({"jsonrpc":"2.0","id":1,"method":"hello","params":{"api":1,"app":3,"commit":"main"}})");
        CHECK(!b.link.started());           // refused: not a commit
    }
}

void testLinkTabs()
{
    Bench b;
    const json::Value* hello = b.answer(1);
    CHECK(hello != nullptr && hello->objectAt("result") && *hello->objectAt("result")->boolAt("tabs"));

    b.say(R"({"jsonrpc":"2.0","id":2,"method":"tab.open","params":{"tab":"boards","title":"Boards"}})");
    CHECK(b.ok(2));
    CHECK_EQ(b.opened.size(), (size_t)1);
    CHECK(b.lastFocus);         // a new tab is shown unless the plugin says not
    b.say(R"({"jsonrpc":"2.0","id":3,"method":"tab.open","params":{"tab":"b:1","title":"Board · Wx","focus":false,
        "toolbar":[{"kind":"choice","id":"tool","value":"pen","options":[{"value":"pen"},{"value":"text"}]}],
        "canvas":{"layers":["board","live"]}}})");
    CHECK(b.ok(3));
    CHECK(!b.lastFocus);
    CHECK_EQ(b.link.tabs().size(), (size_t)2);
    // Opened again: changed, not a second tab.
    b.say(R"({"jsonrpc":"2.0","id":4,"method":"tab.open","params":{"tab":"boards","title":"Boards, 2"}})");
    CHECK_EQ(b.opened.size(), (size_t)2);
    CHECK_EQ(b.link.tabs().at("boards").title, std::string("Boards, 2"));
    // Refused: a bad id, a bad layout, too many tabs.
    b.say(R"({"jsonrpc":"2.0","id":5,"method":"tab.open","params":{"tab":"a b","title":"x"}})");
    CHECK(!b.ok(5));
    b.say(R"({"jsonrpc":"2.0","id":6,"method":"tab.open","params":{"tab":"x","title":""}})");
    CHECK(!b.ok(6));
    for (int i = 0; i < 7; i++)
        b.say(R"({"jsonrpc":"2.0","id":)" + std::to_string(100 + i) + R"(,"method":"tab.open","params":{"tab":"t)"
              + std::to_string(i) + R"(","title":"t"}})");
    CHECK_EQ(b.link.tabs().size(), MAX_TABS);
    CHECK(!b.ok(106));

    // The operator picks a tool: the plugin hears it, and the layout keeps it.
    b.link.control("b:1", "tool", json::Value::of("text"), 1000);
    const json::Value* c = b.last("tab.control");
    CHECK(c != nullptr && *c->objectAt("params")->stringAt("value") == "text");
    CHECK_EQ(b.link.tabs().at("b:1").toolbar[0].value, std::string("text"));
    b.link.control("b:1", "tool", json::Value::of("pen"), 1001, "change");
    CHECK_EQ(*b.last("tab.control")->objectAt("params")->stringAt("what"), std::string("change"));
    // An update as a notification: the status changes, the rest stays.
    b.say(R"({"jsonrpc":"2.0","method":"tab.update","params":{"tab":"b:1","status":"2 waiting"}})");
    CHECK_EQ(b.lastLayout.status, std::string("2 waiting"));
    CHECK_EQ(b.lastLayout.toolbar[0].value, std::string("pen"));

    // Paint: one asked per layer at a time; asked again, the latest size once.
    b.link.paint("b:1", "board", 800, 600, 1, 2000);
    b.link.paint("b:1", "board", 900, 600, 1, 2010);
    b.link.paint("b:1", "live", 800, 600, 1, 2010);
    CHECK_EQ(b.count("tab.paint"), (size_t)2);
    double first = 0;
    for (const json::Value& v : b.got)
    {
        const std::string* m = v.stringAt("method");
        if (m && *m == "tab.paint" && *v.objectAt("params")->stringAt("layer") == "board") first = *v.numberAt("id");
    }
    b.say(R"({"jsonrpc":"2.0","id":)" + std::to_string((int)first)
          + R"(,"result":{"ops":[["pen","#000",2],["lines",[0,0,5,5]]]}})", 2020);
    CHECK_EQ(b.painted.size(), (size_t)1);
    CHECK_EQ(b.painted[0], std::string("b:1/board"));
    CHECK_EQ(b.lastOps.size(), (size_t)2);
    CHECK_EQ(b.count("tab.paint"), (size_t)3);      // the one asked meanwhile
    const json::Value* again = b.last("tab.paint");
    CHECK(again != nullptr && *again->objectAt("params")->numberAt("width") == 900.0);
    double second = *again->numberAt("id");
    // A bad answer: nothing drawn for that layer, and the problem said.
    b.say(R"({"jsonrpc":"2.0","id":)" + std::to_string((int)second) + R"(,"result":{"ops":[["wobble"]]}})", 2030);
    CHECK_EQ(b.painted.size(), (size_t)2);
    CHECK(b.lastOps.empty());
    CHECK(b.link.problem().find("wobble") != std::string::npos);
    // Unanswered past PAINT_WAIT_MS: asked again.
    size_t paints = b.count("tab.paint");
    b.link.paint("b:1", "live", 800, 600, 1, 2010 + PAINT_WAIT_MS);
    CHECK_EQ(b.count("tab.paint"), paints + 1);

    // Refresh names layers it has, or all.
    b.say(R"({"jsonrpc":"2.0","method":"tab.refresh","params":{"tab":"b:1","layers":["live"]}})");
    CHECK_EQ(b.refreshed.size(), (size_t)1);
    CHECK_EQ(b.refreshed[0].size(), (size_t)1);
    b.say(R"({"jsonrpc":"2.0","method":"tab.refresh","params":{"tab":"b:1"}})");
    CHECK(b.refreshed.back().empty());

    // The pointer and keys go to the plugin.
    PointerEvent pe;
    pe.what = "down";
    pe.button = 1;
    pe.x = 10;
    pe.y = 20;
    b.link.pointer("b:1", pe, 3000);
    const json::Value* pp = b.last("tab.pointer");
    CHECK(pp != nullptr && *pp->objectAt("params")->numberAt("y") == 20.0);
    CHECK(pp != nullptr && *pp->objectAt("params")->stringAt("button") == "left");
    KeyEvent ke;
    ke.key = "Left";
    b.link.key("b:1", ke, 3000);
    CHECK(b.last("tab.key") != nullptr);
    b.link.pointer("nope", pe, 3000);       // no such tab: nothing
    CHECK_EQ(b.count("tab.pointer"), (size_t)1);

    // A form, answered later; a popup; at most MAX_ASKS up at once.
    b.say(R"({"jsonrpc":"2.0","id":7,"method":"tab.ask","params":{"tab":"b:1","title":"Pin","fields":[{"kind":"text","id":"note"}]}})");
    CHECK_EQ(b.asks.size(), (size_t)1);
    CHECK(b.answer(7) == nullptr);
    json::Value values = json::Value::object();
    values.set("note", json::Value::of("here"));
    b.link.answerAsk(b.asks[0], values, 3100);
    CHECK(b.ok(7));
    CHECK_EQ(*b.answer(7)->objectAt("result")->objectAt("values")->stringAt("note"), std::string("here"));
    b.say(R"({"jsonrpc":"2.0","id":8,"method":"tab.popup","params":{"tab":"b:1","items":[{"id":"hide","label":"Hide"}]}})");
    CHECK_EQ(b.popups.size(), (size_t)1);
    b.link.answerPopup(b.popups[0], "", 3200);
    CHECK(b.answer(8)->objectAt("result")->member("item")->isNull());
    for (int i = 0; i < 4; i++)
        b.say(R"({"jsonrpc":"2.0","id":)" + std::to_string(20 + i)
              + R"(,"method":"tab.ask","params":{"title":"x"}})");
    CHECK_EQ(b.asks.size(), (size_t)1 + MAX_ASKS);
    CHECK(!b.ok(23));
    b.say(R"({"jsonrpc":"2.0","method":"tab.ask","params":{"title":"x"}})");    // must be a request
    CHECK_EQ(b.asks.size(), (size_t)1 + MAX_ASKS);

    // Pictures: PNG bytes by id, the app's say on whether it can show them.
    b.say(R"({"jsonrpc":"2.0","id":9,"method":"tab.image","params":{"image":"tank","png":"iVBORw0KGgo="}})");
    CHECK(b.ok(9));
    b.say(R"({"jsonrpc":"2.0","id":10,"method":"tab.image","params":{"image":"tank","png":"AAAA"}})");
    CHECK(!b.ok(10));
    b.say(R"({"jsonrpc":"2.0","id":11,"method":"tab.measure","params":{"font":{"size":20},"texts":["abcd",""]}})");
    CHECK(b.ok(11));
    const json::Value* sizes = b.ok(11) ? b.answer(11)->objectAt("result")->arrayAt("sizes") : nullptr;
    CHECK(sizes != nullptr && sizes->items.size() == 2 && sizes->items[0].items[0].number == 40.0);
    b.say(R"({"jsonrpc":"2.0","id":12,"method":"tab.measure","params":{"texts":["x"]}})");
    CHECK(!b.ok(12));
    b.say(R"({"jsonrpc":"2.0","method":"tab.bell"})");
    CHECK_EQ(b.bells, 1);

    // The operator closes one; the plugin closes another.
    b.link.closeTab("b:1", 4000);
    CHECK(b.last("tab.closed") != nullptr);
    CHECK_EQ(b.link.tabs().count("b:1"), (size_t)0);
    b.link.paint("b:1", "board", 1, 1, 1, 4100);     // gone: not asked
    CHECK_EQ(b.count("tab.paint"), paints + 1);
    b.say(R"({"jsonrpc":"2.0","method":"tab.close","params":{"tab":"boards"}})");
    CHECK_EQ(b.gone.size(), (size_t)1);
    CHECK_EQ(b.link.tabs().count("boards"), (size_t)0);
}

// Light or dark: in the hello answer and each paint, and a change told,
// with every painted layer asked again.
void testTheme()
{
    Theme dark;
    dark.dark = true;
    dark.of(ThemeColour::Window) = Colour{30, 30, 30};
    dark.of(ThemeColour::Text) = Colour{238, 238, 238};

    {
        Bench b;
        const json::Value* theme = b.answer(1)->objectAt("result")->objectAt("theme");
        CHECK(theme != nullptr && !*theme->boolAt("dark"));
        CHECK_EQ(*theme->stringAt("window"), std::string("#ffffff"));
        CHECK_EQ(*theme->stringAt("highlight_text"), std::string("#ffffff"));
    }

    Bench b;
    b.say(R"({"jsonrpc":"2.0","id":2,"method":"tab.open","params":{"tab":"b:1","title":"Board",
        "canvas":{"background":"@face","layers":["board","live"]}}})");
    CHECK(b.ok(2));
    CHECK(b.link.tabs().at("b:1").canvas.background.theme == ThemeColour::Face);
    b.link.paint("b:1", "board", 800, 600, 1, 1000);
    const json::Value* p = b.last("tab.paint");
    CHECK(p != nullptr && !*p->objectAt("params")->objectAt("theme")->boolAt("dark"));
    b.say(R"({"jsonrpc":"2.0","id":)" + std::to_string((int)*p->numberAt("id"))
          + R"(,"result":{"ops":[["pen","@text",2],["lines",[0,0,5,5]]]}})", 1010);
    CHECK_EQ(b.painted.size(), (size_t)1);
    CHECK(b.lastOps[0].colour.theme == ThemeColour::Text);

    size_t paints = b.count("tab.paint");
    b.link.setTheme(dark, 2000);
    const json::Value* changed = b.last("theme.changed");
    CHECK(changed != nullptr && *changed->objectAt("params")->objectAt("theme")->boolAt("dark"));
    CHECK_EQ(*changed->objectAt("params")->objectAt("theme")->stringAt("window"), std::string("#1e1e1e"));
    // The board was painted: asked again, in the dark. Live never was.
    CHECK_EQ(b.count("tab.paint"), paints + 1);
    const json::Value* again = b.last("tab.paint");
    CHECK_EQ(*again->objectAt("params")->stringAt("layer"), std::string("board"));
    CHECK(*again->objectAt("params")->objectAt("theme")->boolAt("dark"));
    // The same theme again: nothing said.
    b.link.setTheme(dark, 2100);
    CHECK_EQ(b.count("theme.changed"), (size_t)1);

    // Set before the hello: the answer has it, and nothing else is said.
    std::vector<std::string> lines;
    Link::Callbacks cb;
    cb.write = [&lines](const std::string& line) { lines.push_back(line); };
    Link early(Bench::manifest(std::string()), cb);
    early.setTheme(dark, 0);
    CHECK(lines.empty());
    early.onLine(R"({"jsonrpc":"2.0","id":1,"method":"hello","params":{"api":1,"app":3}})", 0);
    CHECK(!lines.empty() && lines[0].find(R"("dark":true)") != std::string::npos);
    for (const std::string& line : lines) CHECK(line.find("theme.changed") == std::string::npos);
}

} // namespace

int main()
{
    testColours();
    testLayout();
    testForm();
    testPaint();
    testLinkTabs();
    testHelloCommit();
    testTheme();
    return ragtime_test::finish();
}
