#include "twinlead/theme.hpp"

#include <cctype>
#include <cstdio>
#include <initializer_list>
#include <utility>
#include <nlohmann/json.hpp>

namespace twinlead::theme {
namespace {

int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)std::tolower((unsigned char)c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

struct ColorField {
    const char* key;
    Color Colors::*member;
};

const ColorField kColorFields[] = {
    {"background", &Colors::background},
    {"channel_cell", &Colors::channel_cell},
    {"channel_cell_focused", &Colors::channel_cell_focused},
    {"program_now", &Colors::program_now},
    {"program_later", &Colors::program_later},
    {"program_focused", &Colors::program_focused},
    {"accent", &Colors::accent},
    {"recording", &Colors::recording},
    {"text", &Colors::text},
    {"text_later", &Colors::text_later},
    {"text_on_focused", &Colors::text_on_focused},
    {"secondary_text", &Colors::secondary_text},
    {"secondary_text_on_focused", &Colors::secondary_text_on_focused},
    {"time_text", &Colors::time_text},
    {"text_on_accent", &Colors::text_on_accent},
    {"chip", &Colors::chip},
    {"chip_new", &Colors::chip_new},
    {"chip_rating", &Colors::chip_rating},
    {"separator", &Colors::separator},
    {"primary_button", &Colors::primary_button},
    {"primary_button_text", &Colors::primary_button_text},
    {"cell_border", &Colors::cell_border},
    {"focus_border", &Colors::focus_border},
    {"channel_number_text", &Colors::channel_number_text},
    {"channel_name_text", &Colors::channel_name_text},
    {"details_text", &Colors::details_text},
    {"logo_background", &Colors::logo_background},
    {"menu_focus", &Colors::menu_focus},
    {"menu_focus_text", &Colors::menu_focus_text},
    {"channel_cell_end", &Colors::channel_cell_end},
    {"program_now_end", &Colors::program_now_end},
    {"program_later_end", &Colors::program_later_end},
    {"program_focused_end", &Colors::program_focused_end},
    {"cell_highlight", &Colors::cell_highlight},
    {"focus_rim", &Colors::focus_rim},
    {"focus_inner_edge", &Colors::focus_inner_edge},
    {"edge_point_tint", &Colors::edge_point_tint},
    {"text_shadow", &Colors::text_shadow},
    {"hd_badge", &Colors::hd_badge},
    {"hd_badge_text", &Colors::hd_badge_text},
    {"details_frame", &Colors::details_frame},
};

// A size key, and the range of values that the guide can show.
struct SizeField {
    const char* key;
    float GuideSizes::*member;
    float min;
    float max;
};

const SizeField kSizeFields[] = {
    {"row_height", &GuideSizes::row_height, 30, 200},
    {"row_gap", &GuideSizes::row_gap, 0, 40},
    {"cell_gap", &GuideSizes::cell_gap, 0, 40},
    {"channel_width", &GuideSizes::channel_width, 100, 600},
    {"corner_radius", &GuideSizes::corner_radius, 0, 40},
    {"border_width", &GuideSizes::border_width, 0, 10},
    {"title_size", &GuideSizes::title_size, 10, 60},
    {"channel_number_size", &GuideSizes::channel_number_size, 10, 60},
    {"time_size", &GuideSizes::time_size, 10, 60},
    {"focus_radius", &GuideSizes::focus_radius, 0, 40},
    {"text_shadow_blur", &GuideSizes::text_shadow_blur, 0, 20},
    {"text_shadow_offset", &GuideSizes::text_shadow_offset, -10, 10},
};

std::string format_number(float value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%g", value);
    return text;
}

Color read_color(const nlohmann::json& value, const std::string& key);

void read_colors(const nlohmann::json& json, Colors& colors)
{
    if (!json.is_object()) {
        throw ThemeError("\"colors\" must be an object");
    }
    for (const auto& [key, value] : json.items()) {
        Color* color = color_by_key(colors, key);
        if (color == nullptr) {
            throw ThemeError("unknown color \"" + key + "\"");
        }
        *color = read_color(value, key);
    }
}

void read_sizes(const nlohmann::json& json, GuideSizes& sizes)
{
    if (!json.is_object()) {
        throw ThemeError("\"guide\" must be an object");
    }
    for (const auto& [key, value] : json.items()) {
        const SizeField* field = nullptr;
        for (const auto& candidate : kSizeFields) {
            if (key == candidate.key) {
                field = &candidate;
                break;
            }
        }
        if (field == nullptr) {
            throw ThemeError("unknown guide size \"" + key + "\"");
        }
        if (!value.is_number()) {
            throw ThemeError("guide size \"" + key + "\" must be a number");
        }
        float number = value.get<float>();
        if (number < field->min || number > field->max) {
            throw ThemeError("guide size \"" + key + "\" must be from " + format_number(field->min) + " to " +
                             format_number(field->max));
        }
        sizes.*(field->member) = number;
    }
}

Color read_color(const nlohmann::json& value, const std::string& key)
{
    std::optional<Color> parsed = value.is_string() ? parse_color(value.get<std::string>()) : std::nullopt;
    if (!parsed) {
        throw ThemeError("color \"" + key + "\" must be \"#RRGGBB\" or \"#RRGGBBAA\"");
    }
    return *parsed;
}

float read_fraction(const nlohmann::json& value, const std::string& key, float max)
{
    if (!value.is_number() || value.get<float>() < 0 || value.get<float>() > max) {
        throw ThemeError("backdrop \"" + key + "\" must be a number from 0 to " + format_number(max));
    }
    return value.get<float>();
}

const nlohmann::json& require_object(const nlohmann::json& value, const std::string& name)
{
    if (!value.is_object()) {
        throw ThemeError(name + " must be an object");
    }
    return value;
}

float read_number(const nlohmann::json& value, const std::string& name, float min, float max)
{
    if (!value.is_number() || value.get<float>() < min || value.get<float>() > max) {
        throw ThemeError(name + " must be a number from " + format_number(min) + " to " + format_number(max));
    }
    return value.get<float>();
}

// [x, y], each from min to max.
Point read_point(const nlohmann::json& value, const std::string& name, float min, float max)
{
    if (!value.is_array() || value.size() != 2) {
        throw ThemeError(name + " must be [x, y]");
    }
    return Point{read_number(value[0], name, min, max), read_number(value[1], name, min, max)};
}

std::vector<GradientStop> read_stops(const nlohmann::json& value)
{
    const std::string name = "backdrop \"gradient\" \"stops\"";
    if (!value.is_array() || value.size() < 2) {
        throw ThemeError(name + " must be a list of two or more stops");
    }
    std::vector<GradientStop> stops;
    for (const auto& item : value) {
        require_object(item, "a gradient stop");
        GradientStop stop;
        bool hasColor = false;
        for (const auto& [key, field] : item.items()) {
            if (key == "at") {
                stop.at = read_number(field, "gradient stop \"at\"", 0, 1);
            } else if (key == "color") {
                stop.color = read_color(field, "gradient stop");
                hasColor = true;
            } else {
                throw ThemeError("unknown gradient stop key \"" + key + "\"");
            }
        }
        if (!hasColor) {
            throw ThemeError("a gradient stop needs a \"color\"");
        }
        if (!stops.empty() && stop.at < stops.back().at) {
            throw ThemeError(name + " must go up in \"at\"");
        }
        stops.push_back(stop);
    }
    return stops;
}

void read_gradient(const nlohmann::json& json, Backdrop& backdrop)
{
    require_object(json, "backdrop \"gradient\"");
    for (const auto& [key, value] : json.items()) {
        if (key == "from") {
            backdrop.gradient_from = read_point(value, "gradient \"from\"", -1, 2);
        } else if (key == "to") {
            backdrop.gradient_to = read_point(value, "gradient \"to\"", -1, 2);
        } else if (key == "stops") {
            backdrop.gradient = read_stops(value);
        } else {
            throw ThemeError("unknown gradient key \"" + key + "\"");
        }
    }
    if (backdrop.gradient.empty()) {
        throw ThemeError("backdrop \"gradient\" needs \"stops\"");
    }
}

Glow read_glow(const nlohmann::json& json)
{
    require_object(json, "a glow");
    Glow glow;
    bool hasColor = false;
    bool hasSize = false;
    for (const auto& [key, value] : json.items()) {
        if (key == "color") {
            glow.color = read_color(value, "glow");
            hasColor = true;
        } else if (key == "center") {
            glow.center = read_point(value, "glow \"center\"", -1, 2);
        } else if (key == "size") {
            glow.size = read_point(value, "glow \"size\"", 0, 3);
            hasSize = true;
        } else if (key == "drift") {
            require_object(value, "glow \"drift\"");
            for (const auto& [driftKey, driftValue] : value.items()) {
                if (driftKey == "to") {
                    glow.drift_to = read_point(driftValue, "drift \"to\"", -1, 2);
                } else if (driftKey == "seconds") {
                    glow.drift_seconds = read_number(driftValue, "drift \"seconds\"", 1, 3600);
                } else {
                    throw ThemeError("unknown drift key \"" + driftKey + "\"");
                }
            }
            if (!glow.drift_to || glow.drift_seconds <= 0) {
                throw ThemeError("glow \"drift\" needs \"to\" and \"seconds\"");
            }
        } else {
            throw ThemeError("unknown glow key \"" + key + "\"");
        }
    }
    if (!hasColor || !hasSize) {
        throw ThemeError("a glow needs a \"color\" and a \"size\"");
    }
    return glow;
}

Vignette read_vignette(const nlohmann::json& json)
{
    require_object(json, "backdrop \"vignette\"");
    Vignette vignette;
    bool hasColor = false;
    for (const auto& [key, value] : json.items()) {
        if (key == "center") {
            vignette.center = read_point(value, "vignette \"center\"", -1, 2);
        } else if (key == "radius") {
            vignette.radius = read_point(value, "vignette \"radius\"", 0.01f, 3);
        } else if (key == "start") {
            vignette.start = read_number(value, "vignette \"start\"", 0, 0.99f);
        } else if (key == "color") {
            vignette.color = read_color(value, "vignette");
            hasColor = true;
        } else {
            throw ThemeError("unknown vignette key \"" + key + "\"");
        }
    }
    if (!hasColor) {
        throw ThemeError("backdrop \"vignette\" needs a \"color\"");
    }
    return vignette;
}

Watermark read_watermark(const nlohmann::json& json)
{
    require_object(json, "backdrop \"watermark\"");
    Watermark watermark;
    bool hasColor = false;
    for (const auto& [key, value] : json.items()) {
        if (key == "text") {
            if (!value.is_string()) {
                throw ThemeError("watermark \"text\" must be text");
            }
            watermark.text = value.get<std::string>();
        } else if (key == "size") {
            watermark.size = read_number(value, "watermark \"size\"", 10, 400);
        } else if (key == "color") {
            watermark.color = read_color(value, "watermark");
            hasColor = true;
        } else if (key == "offset") {
            Point offset = read_point(value, "watermark \"offset\"", -400, 1280);
            watermark.offset_x = offset.x;
            watermark.offset_y = offset.y;
        } else {
            throw ThemeError("unknown watermark key \"" + key + "\"");
        }
    }
    if (watermark.text.empty() || !hasColor) {
        throw ThemeError("backdrop \"watermark\" needs \"text\" and a \"color\"");
    }
    return watermark;
}

// A backdrop starts from the background color, so that a file can give only a glow.
Backdrop read_backdrop(const nlohmann::json& json, const std::optional<Backdrop>& base, const Color& background)
{
    if (!json.is_object()) {
        throw ThemeError("\"backdrop\" must be an object");
    }
    Backdrop backdrop = base.value_or(Backdrop{background, background});
    for (const auto& [key, value] : json.items()) {
        if (key == "top") {
            backdrop.top = read_color(value, key);
        } else if (key == "bottom") {
            backdrop.bottom = read_color(value, key);
        } else if (key == "glow") {
            backdrop.glow = read_color(value, key);
        } else if (key == "glow_x") {
            backdrop.glow_x = read_fraction(value, key, 1);
        } else if (key == "glow_y") {
            backdrop.glow_y = read_fraction(value, key, 1);
        } else if (key == "glow_radius") {
            backdrop.glow_radius = read_fraction(value, key, 2);
        } else if (key == "glow_height") {
            backdrop.glow_height = read_fraction(value, key, 2);
        } else if (key == "gradient") {
            read_gradient(value, backdrop);
        } else if (key == "glows") {
            if (!value.is_array()) {
                throw ThemeError("backdrop \"glows\" must be a list");
            }
            backdrop.glows.clear();
            for (const auto& item : value) {
                backdrop.glows.push_back(read_glow(item));
            }
        } else if (key == "vignette") {
            backdrop.vignette = read_vignette(value);
        } else if (key == "watermark") {
            backdrop.watermark = read_watermark(value);
        } else {
            throw ThemeError("unknown backdrop key \"" + key + "\"");
        }
    }
    return backdrop;
}

// Reads a text value that must be one of the choices.
template <typename T>
T read_choice(const nlohmann::json& value, const std::string& key,
              std::initializer_list<std::pair<const char*, T>> choices)
{
    std::string names;
    for (const auto& [name, choice] : choices) {
        if (value.is_string() && value.get<std::string>() == name) {
            return choice;
        }
        names += std::string(names.empty() ? "" : " or ") + "\"" + name + "\"";
    }
    throw ThemeError("layout \"" + key + "\" must be " + names);
}

bool read_bool(const nlohmann::json& value, const std::string& key)
{
    if (!value.is_boolean()) {
        throw ThemeError("layout \"" + key + "\" must be true or false");
    }
    return value.get<bool>();
}

void read_layout(const nlohmann::json& json, Layout& layout)
{
    if (!json.is_object()) {
        throw ThemeError("\"layout\" must be an object");
    }
    for (const auto& [key, value] : json.items()) {
        if (key == "details") {
            layout.details = read_choice<DetailsPosition>(
                value, key, {{"top", DetailsPosition::Top}, {"bottom", DetailsPosition::Bottom}});
        } else if (key == "details_image") {
            layout.details_image = read_bool(value, key);
        } else if (key == "channel_cell") {
            layout.channel_cell = read_choice<ChannelCellStyle>(
                value, key, {{"logo", ChannelCellStyle::Logo}, {"number_name", ChannelCellStyle::NumberName}});
        } else if (key == "focus") {
            layout.focus =
                read_choice<FocusStyle>(value, key, {{"fill", FocusStyle::Fill}, {"glossy", FocusStyle::Glossy}});
        } else if (key == "edge_arrows") {
            // The first name of edge_marks.
            layout.edge_marks = read_bool(value, key) ? EdgeMarks::Glyphs : EdgeMarks::None;
        } else if (key == "edge_marks") {
            layout.edge_marks = read_choice<EdgeMarks>(
                value, key, {{"none", EdgeMarks::None}, {"glyphs", EdgeMarks::Glyphs}, {"points", EdgeMarks::Points}});
        } else if (key == "title_align") {
            layout.title_align =
                read_choice<TitleAlign>(value, key, {{"left", TitleAlign::Left}, {"center", TitleAlign::Center}});
        } else if (key == "strong_titles") {
            layout.strong_titles = read_bool(value, key);
        } else if (key == "fade_titles") {
            layout.fade_titles = read_bool(value, key);
        } else if (key == "hd_badges") {
            layout.hd_badges = read_bool(value, key);
        } else if (key == "channel_name_column") {
            layout.channel_name_column = read_bool(value, key);
        } else if (key == "channel_cell_border") {
            layout.channel_cell_border = read_bool(value, key);
        } else if (key == "corner_date") {
            layout.corner_date = read_bool(value, key);
        } else if (key == "tab_style") {
            layout.tab_style = read_choice<TabStyle>(
                value, key, {{"standard", TabStyle::Standard}, {"thin", TabStyle::Thin}, {"caps", TabStyle::Caps}});
        } else if (key == "details_style") {
            layout.details_style = read_choice<DetailsStyle>(
                value, key, {{"standard", DetailsStyle::Standard}, {"classic", DetailsStyle::Classic}});
        } else if (key == "progress_bars") {
            layout.progress_bars = read_bool(value, key);
        } else if (key == "header") {
            layout.header =
                read_choice<HeaderStyle>(value, key, {{"none", HeaderStyle::None}, {"tabs", HeaderStyle::Tabs}});
        } else if (key == "filter") {
            layout.filter = read_choice<FilterPosition>(
                value, key, {{"corner", FilterPosition::Corner}, {"side", FilterPosition::Side}});
        } else if (key == "preview") {
            layout.preview = read_choice<PreviewPosition>(
                value, key, {{"none", PreviewPosition::None}, {"corner", PreviewPosition::Corner}});
        } else {
            throw ThemeError("unknown layout key \"" + key + "\"");
        }
    }
}

}  // namespace

std::optional<Color> parse_color(const std::string& text)
{
    if ((text.size() != 7 && text.size() != 9) || text[0] != '#') {
        return std::nullopt;
    }
    uint8_t channels[4] = {0, 0, 0, 255};
    for (size_t i = 0; i < (text.size() - 1) / 2; i++) {
        int high = hex_value(text[1 + i * 2]);
        int low = hex_value(text[2 + i * 2]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        channels[i] = (uint8_t)(high * 16 + low);
    }
    return Color{channels[0], channels[1], channels[2], channels[3]};
}

std::string format_color(const Color& color)
{
    char text[10];
    if (color.a == 255) {
        std::snprintf(text, sizeof(text), "#%02X%02X%02X", color.r, color.g, color.b);
    } else {
        std::snprintf(text, sizeof(text), "#%02X%02X%02X%02X", color.r, color.g, color.b, color.a);
    }
    return text;
}

const std::vector<std::string>& color_keys()
{
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> result;
        for (const auto& field : kColorFields) {
            result.push_back(field.key);
        }
        return result;
    }();
    return keys;
}

Color* color_by_key(Colors& colors, const std::string& key)
{
    for (const auto& field : kColorFields) {
        if (key == field.key) {
            return &(colors.*(field.member));
        }
    }
    return nullptr;
}

Theme parse_theme(const std::string& text, const ThemeLookup& lookup)
{
    nlohmann::json json;
    try {
        json = nlohmann::json::parse(text);
    } catch (const nlohmann::json::exception& error) {
        throw ThemeError(std::string("bad JSON: ") + error.what());
    }
    if (!json.is_object()) {
        throw ThemeError("a theme must be a JSON object");
    }

    Theme theme;
    if (auto it = json.find("extends"); it != json.end()) {
        if (!it->is_string()) {
            throw ThemeError("\"extends\" must be a theme id");
        }
        std::string id = it->get<std::string>();
        // Version 0.6 and earlier used longer IDs for these themes.
        if (id == "mediacenter7") id = "mc7";
        if (id == "mediacenterxp") id = "mcxp";
        std::optional<Theme> base = lookup ? lookup(id) : std::nullopt;
        if (!base) {
            throw ThemeError("no theme \"" + id + "\" to extend");
        }
        theme = *base;
        // A theme that extends another does not use its name.
        theme.name.clear();
    }

    for (const auto& [key, value] : json.items()) {
        if (key == "extends" || key == "comment") {
            continue;
        } else if (key == "xbox") {
            // Settings for the Xbox app. This app does not use them.
            if (!value.is_object()) {
                throw ThemeError("\"xbox\" must be an object");
            }
        } else if (key == "name") {
            if (!value.is_string()) {
                throw ThemeError("\"name\" must be text");
            }
            theme.name = value.get<std::string>();
        } else if (key == "light") {
            if (!value.is_boolean()) {
                throw ThemeError("\"light\" must be true or false");
            }
            theme.light = value.get<bool>();
        } else if (key == "colors") {
            read_colors(value, theme.colors);
        } else if (key == "guide") {
            read_sizes(value, theme.guide);
        } else if (key == "layout") {
            read_layout(value, theme.layout);
        } else if (key == "backdrop") {
            // Read after the colors, because the backdrop starts from the background color.
        } else {
            throw ThemeError("unknown key \"" + key + "\"");
        }
    }
    if (auto it = json.find("backdrop"); it != json.end()) {
        theme.backdrop = read_backdrop(*it, theme.backdrop, theme.colors.background);
    }
    return theme;
}

}  // namespace twinlead::theme
