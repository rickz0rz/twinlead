#include "ui/style.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <optional>
#include <sstream>

#include "app_config.hpp"

namespace twinlead::style {

namespace {

namespace th = twinlead::theme;

const char* const kBuiltIn[] = {"dark", "light", "purple", "mediacenter7"};
constexpr const char* kSystem = "system";

Palette g_palette;
th::GuideSizes g_sizes;
th::Layout g_layout;
std::optional<th::Backdrop> g_backdrop;

// The theme variant of the system, as Borealis read it at start. applyTheme() changes the
// variant, so keep the first value.
brls::ThemeVariant systemVariant()
{
    static brls::ThemeVariant variant = brls::Application::getPlatform()->getThemeVariant();
    return variant;
}

bool isBuiltIn(const std::string& id)
{
    for (const char* name : kBuiltIn) {
        if (id == name) return true;
    }
    return false;
}

std::optional<std::string> readFile(const std::string& path)
{
    std::ifstream file(path);
    if (!file) {
        return std::nullopt;
    }
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

std::string builtInPath(const std::string& id) { return std::string(BRLS_ASSET("themes/")) + id + ".json"; }

std::string userPath(const std::string& id) { return userThemeFolder() + "/" + id + ".json"; }

// A user theme can extend a built-in theme.
std::optional<th::Theme> loadBuiltIn(const std::string& id)
{
    if (!isBuiltIn(id)) {
        return std::nullopt;
    }
    auto text = readFile(builtInPath(id));
    if (!text) {
        return std::nullopt;
    }
    try {
        return th::parse_theme(*text);
    } catch (const th::ThemeError& error) {
        brls::Logger::error("Theme {}: {}", id, error.what());
        return std::nullopt;
    }
}

// Reads the theme with the id. Throws ThemeError when the app cannot use it.
th::Theme loadTheme(const std::string& id)
{
    if (isBuiltIn(id)) {
        if (auto theme = loadBuiltIn(id)) {
            return *theme;
        }
        throw th::ThemeError("cannot read " + builtInPath(id));
    }
    auto text = readFile(userPath(id));
    if (!text) {
        throw th::ThemeError("cannot read " + userPath(id));
    }
    th::Theme theme = th::parse_theme(*text, loadBuiltIn);
    if (theme.name.empty()) {
        theme.name = id;
    }
    return theme;
}

// The ids of the theme files of the user, in the order of the file names.
std::vector<std::string> userThemeIds()
{
    std::vector<std::string> ids;
    DIR* dir = opendir(userThemeFolder().c_str());
    if (dir == nullptr) {
        return ids;
    }
    const std::string extension = ".json";
    while (dirent* entry = readdir(dir)) {
        std::string name = entry->d_name;
        if (name.size() <= extension.size() || name[0] == '.' ||
            name.compare(name.size() - extension.size(), extension.size(), extension) != 0) {
            continue;
        }
        std::string id = name.substr(0, name.size() - extension.size());
        // The built-in ids and System keep their meaning.
        if (isBuiltIn(id) || id == kSystem) {
            brls::Logger::warning("Theme file {}: the name is the name of a built-in theme", name);
            continue;
        }
        ids.push_back(id);
    }
    closedir(dir);
    std::sort(ids.begin(), ids.end());
    return ids;
}

NVGcolor toNvg(const th::Color& c) { return nvgRGBA(c.r, c.g, c.b, c.a); }

Palette toPalette(const th::Theme& theme)
{
    const th::Colors& c = theme.colors;
    Palette p;
    p.background = toNvg(c.background);
    p.channelCell = toNvg(c.channel_cell);
    p.channelCellFocused = toNvg(c.channel_cell_focused);
    p.programNow = toNvg(c.program_now);
    p.programLater = toNvg(c.program_later);
    p.programFocused = toNvg(c.program_focused);
    p.accent = toNvg(c.accent);
    p.recording = toNvg(c.recording);
    p.text = toNvg(c.text);
    p.textLater = toNvg(c.text_later);
    p.textOnFocused = toNvg(c.text_on_focused);
    p.secondaryText = toNvg(c.secondary_text);
    p.secondaryTextOnFocused = toNvg(c.secondary_text_on_focused);
    p.timeText = toNvg(c.time_text);
    p.textOnAccent = toNvg(c.text_on_accent);
    p.chip = toNvg(c.chip);
    p.chipNew = toNvg(c.chip_new);
    p.chipRating = toNvg(c.chip_rating);
    p.separator = toNvg(c.separator);
    p.primaryButton = toNvg(c.primary_button);
    p.primaryButtonText = toNvg(c.primary_button_text);
    p.cellBorder = toNvg(c.cell_border);
    p.focusBorder = toNvg(c.focus_border);
    p.channelNumberText = toNvg(c.channel_number_text);
    p.channelNameText = toNvg(c.channel_name_text);
    p.detailsText = toNvg(c.details_text);
    p.logoBackground = toNvg(c.logo_background);
    p.menuFocus = toNvg(c.menu_focus);
    p.menuFocusText = toNvg(c.menu_focus_text);
    p.light = theme.light;
    return p;
}

// The palette before applyTheme() is Purple, the defaults of the theme files.
const bool g_initialized = [] {
    g_palette = toPalette(th::Theme{});
    return true;
}();

}  // namespace

const Palette& palette() { return g_palette; }

const th::GuideSizes& guideSizes() { return g_sizes; }

const th::Layout& layout() { return g_layout; }

void drawBackdrop(NVGcontext* vg, float x, float y, float width, float height)
{
    if (!g_backdrop) {
        return;
    }
    const th::Backdrop& b = *g_backdrop;
    nvgBeginPath(vg);
    nvgRect(vg, x, y, width, height);
    nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x, y + height, toNvg(b.top), toNvg(b.bottom)));
    nvgFill(vg);
    if (b.glow.a > 0) {
        float cx = x + width * b.glow_x;
        float cy = y + height * b.glow_y;
        float radius = width * b.glow_radius;
        // With glow_height, scale the circle to an oval.
        float scaleY = b.glow_height > 0 && radius > 0 ? height * b.glow_height / radius : 1;
        th::Color clear = b.glow;
        clear.a = 0;
        nvgSave(vg);
        nvgTranslate(vg, cx, cy);
        nvgScale(vg, 1, scaleY);
        nvgBeginPath(vg);
        nvgRect(vg, x - cx, (y - cy) / scaleY, width, height / scaleY);
        nvgFillPaint(vg, nvgRadialGradient(vg, 0, 0, 0, radius, toNvg(b.glow), toNvg(clear)));
        nvgFill(vg);
        nvgRestore(vg);
    }
}

ScreenFrame::ScreenFrame(brls::View* content)
{
    if (content) {
        setContentView(content);
    }
}

void ScreenFrame::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                       brls::FrameContext* ctx)
{
    drawBackdrop(vg, x, y, width, height);
    brls::AppletFrame::draw(vg, x, y, width, height, style, ctx);
}

std::string userThemeFolder()
{
    const std::string& config = twinlead::config().config_path;
    size_t slash = config.find_last_of('/');
    return (slash == std::string::npos ? std::string(".") : config.substr(0, slash)) + "/themes";
}

std::vector<ThemeInfo> themes()
{
    std::vector<ThemeInfo> result;
    for (const char* id : kBuiltIn) {
        result.push_back({id, themeLabel(id), ""});
    }
    for (const auto& id : userThemeIds()) {
        try {
            result.push_back({id, loadTheme(id).name, ""});
        } catch (const th::ThemeError& error) {
            result.push_back({id, id, error.what()});
        }
    }
    result.push_back({kSystem, themeLabel(kSystem), ""});
    return result;
}

std::string themeLabel(const std::string& id)
{
    if (isBuiltIn(id) || id == kSystem) {
        return brls::getStr("main/theme/" + id);
    }
    if (!id.empty()) {
        try {
            return loadTheme(id).name;
        } catch (const th::ThemeError&) {
            return id;
        }
    }
    return brls::getStr("main/theme/dark");
}

std::string applyTheme(const std::string& id)
{
    std::string name = id.empty() ? "dark" : id;
    if (name == kSystem) {
        name = systemVariant() == brls::ThemeVariant::LIGHT ? "light" : "dark";
    }
    th::Theme theme;
    std::string problem;
    try {
        theme = loadTheme(name);
    } catch (const th::ThemeError& error) {
        problem = error.what();
        brls::Logger::error("Theme {}: {}. The app uses Dark.", name, problem);
        theme = loadBuiltIn("dark").value_or(th::Theme{});
    }
    g_palette = toPalette(theme);
    g_sizes = theme.guide;
    g_layout = theme.layout;
    g_backdrop = theme.backdrop;

    const Palette& p = g_palette;
    auto variant = p.light ? brls::ThemeVariant::LIGHT : brls::ThemeVariant::DARK;
    auto& borealis = p.light ? brls::Theme::getLightTheme() : brls::Theme::getDarkTheme();
    borealis.addColor("brls/background", p.background);
    borealis.addColor("brls/clear", p.background);
    borealis.addColor("brls/accent", p.accent);
    borealis.addColor("brls/highlight/color1", p.accent);
    borealis.addColor("brls/highlight/color2", p.programFocused);
    borealis.addColor("brls/click_pulse", nvgTransRGBA(p.accent, 38));
    borealis.addColor("brls/button/primary_enabled_background", p.primaryButton);
    borealis.addColor("brls/button/primary_enabled_text", p.primaryButtonText);
    // A theme can set the focused row of menus. Otherwise set the Borealis colors again, because an
    // earlier theme can have changed them.
    NVGcolor focusText = p.light ? p.accent : p.channelCellFocused;
    if (p.menuFocusText.a > 0) {
        focusText = p.menuFocusText;
    }
    borealis.addColor("brls/highlight/background",
                      p.menuFocus.a > 0 ? p.menuFocus : p.light ? nvgRGB(252, 255, 248) : nvgRGB(31, 34, 39));
    borealis.addColor("brls/button/highlight_enabled_text", focusText);
    borealis.addColor("brls/applet_frame/separator", p.separator);
    // Borealis draws the selected item of a menu in the value color. With a menu_focus color, use
    // the text color of the focused row, so that the selected item shows on the focus color.
    borealis.addColor("brls/list/listItem_value_color",
                      p.menuFocusText.a > 0 ? p.menuFocusText : p.light ? p.accent : p.channelCellFocused);
    borealis.addColor("twinlead/secondary_text", p.secondaryText);
    borealis.addColor("twinlead/recording", p.recording);
    borealis.addColor("twinlead/channel_cell", p.channelCell);
    borealis.addColor("twinlead/logo_background", p.logoBackground);
    borealis.addColor("twinlead/details_text", p.detailsText);
    // The player panels are dark in each theme.
    borealis.addColor("twinlead/osd_text", osdText());
    borealis.addColor("twinlead/osd_secondary_text", nvgRGB(200, 200, 210));
    brls::Application::getPlatform()->setThemeVariant(variant);
    return problem;
}

static std::string formatLocal(int64_t unixSeconds, const char* format)
{
    std::time_t t = (std::time_t)unixSeconds;
    std::tm local{};
    localtime_r(&t, &local);
    char text[32];
    std::strftime(text, sizeof(text), format, &local);
    std::string result = text;
    // strftime has no portable flag for an hour without a leading zero.
    if (result.size() > 1 && result[0] == '0') {
        result.erase(0, 1);
    }
    return result;
}

std::string clockTime(int64_t unixSeconds) { return formatLocal(unixSeconds, "%I:%M %p"); }

std::string shortClockTime(int64_t unixSeconds) { return formatLocal(unixSeconds, "%I:%M"); }

std::string shortDate(int64_t unixSeconds)
{
    std::time_t t = (std::time_t)unixSeconds;
    std::tm local{};
    localtime_r(&t, &local);
    char text[32];
    std::strftime(text, sizeof(text), "%a, %B ", &local);
    // strftime has no portable flag for a day without a leading zero or space.
    return std::string(text) + std::to_string(local.tm_mday);
}

std::string seasonEpisode(const twinlead::Airing& airing)
{
    if (airing.season_number && airing.episode_number) {
        return "Season " + std::to_string(*airing.season_number) + ", Episode " +
               std::to_string(*airing.episode_number);
    }
    if (airing.episode_number) {
        return "Episode " + std::to_string(*airing.episode_number);
    }
    return "";
}

std::string longDate(const std::string& isoDate)
{
    static const char* months[] = {"January", "February", "March",     "April",   "May",      "June",
                                   "July",    "August",   "September", "October", "November", "December"};
    int year = 0, month = 0, day = 0;
    if (std::sscanf(isoDate.c_str(), "%d-%d-%d", &year, &month, &day) != 3 || month < 1 || month > 12) {
        return isoDate;
    }
    return std::string(months[month - 1]) + " " + std::to_string(day) + ", " + std::to_string(year);
}

std::string displayTitle(const twinlead::Airing& airing)
{
    if (!airing.title.empty()) {
        return airing.title;
    }
    return airing.event_title;
}

void drawFittedText(NVGcontext* vg, float x, float y, float maxWidth, const std::string& text)
{
    if (text.empty() || maxWidth <= 0) {
        return;
    }
    float bounds[4];
    if (nvgTextBounds(vg, 0, 0, text.c_str(), nullptr, bounds) <= maxWidth) {
        nvgText(vg, x, y, text.c_str(), nullptr);
        return;
    }

    const std::string ellipsis = "...";
    float ellipsisWidth = nvgTextBounds(vg, 0, 0, ellipsis.c_str(), nullptr, bounds);
    float room = maxWidth - ellipsisWidth;
    if (room <= 0) {
        return;
    }

    // Find the last glyph that fits. The glyph positions keep UTF-8 sequences whole.
    static NVGglyphPosition glyphs[256];
    int count = nvgTextGlyphPositions(vg, 0, 0, text.c_str(), nullptr, glyphs, 256);
    size_t cut = 0;
    for (int i = 0; i < count; i++) {
        if (glyphs[i].maxx > room) {
            break;
        }
        cut = (size_t)(glyphs[i].str - text.c_str()) + 1;
        // Include the rest of a multi-byte character.
        while (cut < text.size() && ((unsigned char)text[cut] & 0xC0) == 0x80) {
            cut++;
        }
    }
    std::string shown = text.substr(0, cut);
    while (!shown.empty() && shown.back() == ' ') {
        shown.pop_back();
    }
    shown += ellipsis;
    nvgText(vg, x, y, shown.c_str(), nullptr);
}

brls::AppletFrame* screenFrame(brls::View* content)
{
    auto* frame = new ScreenFrame(content);
    frame->setHeaderVisibility(brls::Visibility::GONE);
    frame->setBackgroundColor(background());
    frame->registerAction(brls::getStr("hints/back"), brls::BUTTON_B, [](brls::View*) {
        popScreen();
        return true;
    });
    return frame;
}

namespace {

// Fades in the content of the frame of the activity. The background of the frame does not fade.
void fadeInContent(brls::Activity* activity)
{
    auto* frame = dynamic_cast<brls::AppletFrame*>(activity->getContentView());
    brls::View* content = frame ? frame->getContentView() : nullptr;
    if (!content) {
        return;
    }
    content->hide([]() {}, false, 0);
    content->show([]() {}, true, content->getShowAnimationDuration(brls::TransitionAnimation::FADE));
}

}  // namespace

void pushScreen(brls::Activity* activity)
{
    brls::Application::pushActivity(activity, brls::TransitionAnimation::NONE);
    fadeInContent(activity);
}

void popScreen()
{
    brls::Application::popActivity(brls::TransitionAnimation::NONE, []() {
        auto stack = brls::Application::getActivitiesStack();
        if (!stack.empty()) {
            fadeInContent(stack.back());
        }
    });
}

void setOptionalText(brls::Label* label, const std::string& text)
{
    label->setText(text);
    label->setVisibility(text.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
}

void addChip(brls::Box* box, const std::string& text, NVGcolor background, NVGcolor textColor)
{
    auto* chip = new brls::Box(brls::Axis::ROW);
    chip->setBackgroundColor(background);
    chip->setCornerRadius(4);
    chip->setPadding(3, 10, 3, 10);
    chip->setMarginRight(10);
    auto* label = new brls::Label();
    label->setFontSize(16);
    label->setTextColor(textColor);
    label->setText(text);
    label->setSingleLine(true);
    chip->addView(label);
    box->addView(chip);
}

}  // namespace twinlead::style
