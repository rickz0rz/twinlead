#include <doctest/doctest.h>

#include <fstream>
#include <map>
#include <sstream>

#include "twinlead/theme.hpp"

using namespace twinlead::theme;

namespace {

std::string read_file(const std::string& path)
{
    std::ifstream file(path);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

std::string builtin(const std::string& id) { return read_file(std::string(TWINLEAD_THEMES_DIR) + "/" + id + ".json"); }

bool same_theme(const Theme& a, const Theme& b)
{
    Colors ca = a.colors, cb = b.colors;
    for (const auto& key : color_keys()) {
        if (*color_by_key(ca, key) != *color_by_key(cb, key)) {
            return false;
        }
    }
    const GuideSizes& x = a.guide;
    const GuideSizes& y = b.guide;
    return a.light == b.light && x.row_height == y.row_height && x.row_gap == y.row_gap &&
           x.cell_gap == y.cell_gap && x.channel_width == y.channel_width && x.corner_radius == y.corner_radius &&
           x.border_width == y.border_width && x.title_size == y.title_size &&
           x.channel_number_size == y.channel_number_size && x.time_size == y.time_size;
}

}  // namespace

TEST_CASE("parse_color reads 6 and 8 hex digits")
{
    CHECK((parse_color("#181124") == Color{24, 17, 36, 255}));
    CHECK((parse_color("#a064ff") == Color{160, 100, 255, 255}));
    CHECK((parse_color("#10203040") == Color{16, 32, 48, 64}));
    CHECK_FALSE(parse_color("181124").has_value());
    CHECK_FALSE(parse_color("#18112").has_value());
    CHECK_FALSE(parse_color("#18112G").has_value());
    CHECK_FALSE(parse_color("").has_value());
}

TEST_CASE("format_color writes the alpha only when the color is not opaque")
{
    CHECK(format_color(Color{24, 17, 36, 255}) == "#181124");
    CHECK(format_color(Color{0, 0, 0, 0}) == "#00000000");
}

TEST_CASE("a theme file replaces the values that it has")
{
    Theme theme = parse_theme(R"({
        "name": "Test",
        "light": true,
        "colors": {"background": "#102030", "cell_border": "#FFFFFF80"},
        "guide": {"row_height": 70, "border_width": 1.5}
    })");
    CHECK(theme.name == "Test");
    CHECK(theme.light);
    CHECK((theme.colors.background == Color{16, 32, 48, 255}));
    CHECK((theme.colors.cell_border == Color{255, 255, 255, 128}));
    CHECK(theme.guide.row_height == 70);
    CHECK(theme.guide.border_width == 1.5f);
    // The other values are the defaults.
    CHECK((theme.colors.accent == Colors{}.accent));
    CHECK(theme.guide.row_gap == GuideSizes{}.row_gap);
}

TEST_CASE("extends starts from the named theme")
{
    Theme base;
    base.name = "Base";
    base.light = true;
    base.colors.accent = Color{1, 2, 3, 255};
    base.guide.channel_width = 300;
    std::map<std::string, Theme> themes = {{"base", base}};
    ThemeLookup lookup = [&](const std::string& id) -> std::optional<Theme> {
        auto it = themes.find(id);
        if (it == themes.end()) return std::nullopt;
        return it->second;
    };

    Theme theme = parse_theme(R"({"extends": "base", "colors": {"text": "#000000"}})", lookup);
    CHECK(theme.name.empty());
    CHECK(theme.light);
    CHECK((theme.colors.accent == Color{1, 2, 3, 255}));
    CHECK((theme.colors.text == Color{0, 0, 0, 255}));
    CHECK(theme.guide.channel_width == 300);

    CHECK_THROWS_AS(parse_theme(R"({"extends": "missing"})", lookup), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"extends": "base"})"), ThemeError);
}

namespace {
bool gradient_default_is_circle() { return Backdrop{}.glow_height == 0; }
}  // namespace

TEST_CASE("a backdrop starts from the background color")
{
    Theme flat = parse_theme(R"({"colors": {"background": "#102030"}})");
    CHECK_FALSE(flat.backdrop.has_value());

    Theme glow = parse_theme(R"({
        "colors": {"background": "#102030"},
        "backdrop": {"glow": "#FFFFFF40", "glow_y": 0.2, "glow_radius": 1.5, "glow_height": 0.5}
    })");
    REQUIRE(glow.backdrop.has_value());
    CHECK((glow.backdrop->top == Color{16, 32, 48, 255}));
    CHECK((glow.backdrop->bottom == Color{16, 32, 48, 255}));
    CHECK((glow.backdrop->glow == Color{255, 255, 255, 64}));
    CHECK(glow.backdrop->glow_y == 0.2f);
    CHECK(glow.backdrop->glow_radius == 1.5f);
    CHECK(glow.backdrop->glow_height == 0.5f);
    CHECK(gradient_default_is_circle());

    Theme gradient = parse_theme(R"({"backdrop": {"top": "#000000", "bottom": "#0000FF"}})");
    CHECK((gradient.backdrop->bottom == Color{0, 0, 255, 255}));

    CHECK_THROWS_AS(parse_theme(R"({"backdrop": {"glow_x": 2}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"backdrop": {"middle": "#000000"}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"backdrop": "#000000"})"), ThemeError);
}

TEST_CASE("layout reads the choices")
{
    Theme defaults = parse_theme("{}");
    CHECK(defaults.layout.details == DetailsPosition::Top);
    CHECK(defaults.layout.details_image);
    CHECK(defaults.layout.channel_cell == ChannelCellStyle::Logo);
    CHECK(defaults.layout.focus == FocusStyle::Fill);
    CHECK(defaults.layout.edge_arrows);
    CHECK(defaults.layout.progress_bars);
    CHECK(defaults.layout.header == HeaderStyle::None);
    CHECK(defaults.layout.filter == FilterPosition::Corner);

    Theme theme = parse_theme(R"({"layout": {
        "details": "bottom", "details_image": false, "channel_cell": "number_name",
        "focus": "glossy", "edge_arrows": false, "progress_bars": false, "header": "tabs", "filter": "side"
    }})");
    CHECK(theme.layout.details == DetailsPosition::Bottom);
    CHECK_FALSE(theme.layout.details_image);
    CHECK(theme.layout.channel_cell == ChannelCellStyle::NumberName);
    CHECK(theme.layout.focus == FocusStyle::Glossy);
    CHECK_FALSE(theme.layout.edge_arrows);
    CHECK_FALSE(theme.layout.progress_bars);
    CHECK(theme.layout.header == HeaderStyle::Tabs);
    CHECK(theme.layout.filter == FilterPosition::Side);

    try {
        parse_theme(R"({"layout": {"focus": "shiny"}})");
        FAIL("no error");
    } catch (const ThemeError& error) {
        CHECK(std::string(error.what()) == "layout \"focus\" must be \"fill\" or \"glossy\"");
    }
    CHECK_THROWS_AS(parse_theme(R"({"layout": {"details_image": "no"}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"layout": {"tabs": true}})"), ThemeError);
}

TEST_CASE("parse_theme refuses bad files")
{
    CHECK_THROWS_AS(parse_theme("{"), ThemeError);
    CHECK_THROWS_AS(parse_theme("[]"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"colour": {}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"colors": {"backround": "#000000"}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"colors": {"text": "white"}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"colors": {"text": 255}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"guide": {"row_height": "big"}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"guide": {"row_height": 5}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"guide": {"row_hieght": 60}})"), ThemeError);
    CHECK_THROWS_AS(parse_theme(R"({"light": "yes"})"), ThemeError);
    CHECK_NOTHROW(parse_theme(R"({"comment": "A comment is allowed."})"));

    try {
        parse_theme(R"({"guide": {"row_height": 500}})");
        FAIL("no error");
    } catch (const ThemeError& error) {
        CHECK(std::string(error.what()) == "guide size \"row_height\" must be from 30 to 200");
    }
}

TEST_CASE("the built-in themes are complete")
{
    for (const char* id : {"purple", "dark", "light", "mediacenter7"}) {
        CAPTURE(id);
        std::string text = builtin(id);
        REQUIRE_FALSE(text.empty());
        Theme theme = parse_theme(text);
        CHECK_FALSE(theme.name.empty());
        // A built-in theme sets each color, so that a change of the defaults does not change it.
        std::string colors_only = text.substr(text.find("\"colors\""));
        for (const auto& key : color_keys()) {
            CAPTURE(key);
            CHECK(colors_only.find("\"" + key + "\"") != std::string::npos);
        }
    }
    // The defaults are the Purple theme, the default theme of the app.
    CHECK(same_theme(parse_theme(builtin("purple")), Theme{}));
    CHECK(parse_theme(builtin("light")).light);
}
