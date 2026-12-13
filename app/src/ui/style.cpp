#include "ui/style.hpp"

#include <cstdio>
#include <ctime>

namespace twinlead::style {

namespace {

const Palette kPurple = {
    nvgRGB(24, 17, 36),    nvgRGB(118, 94, 166), nvgRGB(222, 208, 250), nvgRGB(68, 39, 116),
    nvgRGB(44, 30, 72),    nvgRGB(222, 208, 250), nvgRGB(160, 100, 255), nvgRGB(232, 64, 76),
    nvgRGB(255, 255, 255), nvgRGB(32, 20, 50),   nvgRGB(185, 170, 212), nvgRGB(90, 70, 130),
    nvgRGB(255, 255, 255), nvgRGB(76, 48, 128),  nvgRGB(128, 128, 30),  nvgRGB(255, 255, 255),
    nvgRGB(70, 55, 100),   nvgRGB(118, 94, 166), nvgRGB(255, 255, 255), false,
};

const Palette kDark = {
    nvgRGB(28, 28, 31),    nvgRGB(72, 72, 80),   nvgRGB(228, 228, 234), nvgRGB(60, 60, 68),
    nvgRGB(44, 44, 50),    nvgRGB(228, 228, 234), nvgRGB(0, 170, 220),   nvgRGB(232, 64, 76),
    nvgRGB(255, 255, 255), nvgRGB(24, 24, 28),   nvgRGB(170, 170, 180), nvgRGB(80, 80, 92),
    nvgRGB(255, 255, 255), nvgRGB(76, 76, 88),   nvgRGB(128, 128, 30),  nvgRGB(255, 255, 255),
    nvgRGB(64, 64, 72),    nvgRGB(72, 72, 80),   nvgRGB(255, 255, 255), false,
};

const Palette kLight = {
    nvgRGB(235, 235, 240), nvgRGB(204, 206, 216), nvgRGB(50, 90, 200),   nvgRGB(214, 220, 236),
    nvgRGB(250, 250, 252), nvgRGB(50, 90, 200),  nvgRGB(50, 90, 200),   nvgRGB(208, 36, 48),
    nvgRGB(28, 28, 34),    nvgRGB(255, 255, 255), nvgRGB(96, 96, 108),  nvgRGB(214, 224, 250),
    nvgRGB(255, 255, 255), nvgRGB(206, 212, 230), nvgRGB(226, 214, 120), nvgRGB(60, 60, 70),
    nvgRGB(200, 200, 210), nvgRGB(50, 90, 200),  nvgRGB(255, 255, 255), true,
};

const Palette* g_palette = &kPurple;

// The theme variant of the system, as Borealis read it at start. applyTheme() changes the
// variant, so keep the first value.
brls::ThemeVariant systemVariant()
{
    static brls::ThemeVariant variant = brls::Application::getPlatform()->getThemeVariant();
    return variant;
}

}  // namespace

const Palette& palette() { return *g_palette; }

ThemeChoice themeFromName(const std::string& name)
{
    if (name == "dark") return ThemeChoice::Dark;
    if (name == "light") return ThemeChoice::Light;
    if (name == "system") return ThemeChoice::System;
    return ThemeChoice::Purple;
}

std::string themeName(ThemeChoice choice)
{
    switch (choice) {
        case ThemeChoice::Dark: return "dark";
        case ThemeChoice::Light: return "light";
        case ThemeChoice::System: return "system";
        default: return "purple";
    }
}

std::string themeLabel(ThemeChoice choice) { return brls::getStr("main/theme/" + themeName(choice)); }

void applyTheme(ThemeChoice choice)
{
    brls::ThemeVariant system = systemVariant();
    switch (choice) {
        case ThemeChoice::Dark: g_palette = &kDark; break;
        case ThemeChoice::Light: g_palette = &kLight; break;
        case ThemeChoice::System: g_palette = system == brls::ThemeVariant::LIGHT ? &kLight : &kDark; break;
        default: g_palette = &kPurple; break;
    }
    const Palette& p = *g_palette;
    auto variant = p.light ? brls::ThemeVariant::LIGHT : brls::ThemeVariant::DARK;
    auto& theme = p.light ? brls::Theme::getLightTheme() : brls::Theme::getDarkTheme();
    theme.addColor("brls/background", p.background);
    theme.addColor("brls/clear", p.background);
    theme.addColor("brls/accent", p.accent);
    theme.addColor("brls/highlight/color1", p.accent);
    theme.addColor("brls/highlight/color2", p.programFocused);
    theme.addColor("brls/click_pulse", nvgTransRGBA(p.accent, 38));
    theme.addColor("brls/button/primary_enabled_background", p.primaryButton);
    theme.addColor("brls/button/primary_enabled_text", p.primaryButtonText);
    theme.addColor("brls/button/highlight_enabled_text", p.light ? p.accent : p.channelCellFocused);
    theme.addColor("brls/applet_frame/separator", p.separator);
    theme.addColor("brls/list/listItem_value_color", p.light ? p.accent : p.channelCellFocused);
    theme.addColor("twinlead/secondary_text", p.secondaryText);
    theme.addColor("twinlead/recording", p.recording);
    theme.addColor("twinlead/channel_cell", p.channelCell);
    // The player panels are dark in each theme.
    theme.addColor("twinlead/osd_text", osdText());
    theme.addColor("twinlead/osd_secondary_text", nvgRGB(200, 200, 210));
    brls::Application::getPlatform()->setThemeVariant(variant);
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

std::string seasonEpisode(const channels::Airing& airing)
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

std::string displayTitle(const channels::Airing& airing)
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
    auto* frame = new brls::AppletFrame(content);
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
