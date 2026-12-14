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
            layout.edge_arrows = read_bool(value, key);
        } else if (key == "progress_bars") {
            layout.progress_bars = read_bool(value, key);
        } else if (key == "header") {
            layout.header =
                read_choice<HeaderStyle>(value, key, {{"none", HeaderStyle::None}, {"tabs", HeaderStyle::Tabs}});
        } else if (key == "filter") {
            layout.filter = read_choice<FilterPosition>(
                value, key, {{"corner", FilterPosition::Corner}, {"side", FilterPosition::Side}});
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
