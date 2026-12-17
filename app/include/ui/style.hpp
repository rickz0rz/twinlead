// Colors, sizes and text helpers that the guide and the player share.

#pragma once

#include <borealis.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "twinlead/models.hpp"
#include "twinlead/theme.hpp"

namespace twinlead::style {

// The colors of one theme.
struct Palette {
    NVGcolor background;
    NVGcolor channelCell;
    NVGcolor channelCellFocused;
    NVGcolor programNow;
    NVGcolor programLater;
    NVGcolor programFocused;
    NVGcolor accent;          // Progress bars, badges and the focus highlight.
    NVGcolor recording;       // The mark of an airing that the server records.
    NVGcolor text;
    NVGcolor textLater;       // Titles of the airings that are not on now.
    NVGcolor textOnFocused;   // Text on a focused cell.
    NVGcolor secondaryText;
    NVGcolor secondaryTextOnFocused;
    NVGcolor timeText;        // The times above the grid.
    NVGcolor textOnAccent;    // Text on the accent and recording colors.
    NVGcolor chip;
    NVGcolor chipNew;
    NVGcolor chipRating;
    NVGcolor separator;
    NVGcolor primaryButton;
    NVGcolor primaryButtonText;
    NVGcolor cellBorder;      // The edge of the guide cells.
    NVGcolor focusBorder;     // The edge of the focused cell, with the glossy focus.
    NVGcolor channelNumberText;
    NVGcolor channelNameText;
    NVGcolor detailsText;     // The description in the program details of the guide.
    NVGcolor logoBackground;  // The box behind a channel logo, outside the guide.
    NVGcolor menuFocus;       // The focused row of menus. Clear: the Borealis color.
    NVGcolor menuFocusText;   // The text of the focused row. Clear: the color that the app picks.
    bool light;               // Borealis uses its light theme for dialogs and menus.
};

// The palette in use.
const Palette& palette();

// The sizes of the guide grid in the theme in use.
const twinlead::theme::GuideSizes& guideSizes();

// The arrangement of the guide screen in the theme in use.
const twinlead::theme::Layout& layout();

// Draws the backdrop of the theme in the rectangle. Does nothing when the theme has no backdrop.
void drawBackdrop(NVGcontext* vg, float x, float y, float width, float height);

// The frame of a full screen. It draws the backdrop of the theme behind its content.
class ScreenFrame : public brls::AppletFrame {
public:
    explicit ScreenFrame(brls::View* content = nullptr);
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;
    static brls::View* create() { return new ScreenFrame(); }
};

inline NVGcolor background() { return palette().background; }
inline NVGcolor channelCell() { return palette().channelCell; }
inline NVGcolor channelCellFocused() { return palette().channelCellFocused; }
inline NVGcolor programNow() { return palette().programNow; }
inline NVGcolor programLater() { return palette().programLater; }
inline NVGcolor programFocused() { return palette().programFocused; }
inline NVGcolor progress() { return palette().accent; }
inline NVGcolor recording() { return palette().recording; }
inline NVGcolor text() { return palette().text; }
inline NVGcolor textOnFocused() { return palette().textOnFocused; }
inline NVGcolor secondaryText() { return palette().secondaryText; }
inline NVGcolor secondaryTextOnFocused() { return palette().secondaryTextOnFocused; }
inline NVGcolor textOnAccent() { return palette().textOnAccent; }
inline NVGcolor chip() { return palette().chip; }
inline NVGcolor chipNew() { return palette().chipNew; }
inline NVGcolor chipRating() { return palette().chipRating; }
// The player draws on the video, so its colors do not change with the theme.
inline NVGcolor osdText() { return nvgRGB(255, 255, 255); }

// A theme in the theme menu.
struct ThemeInfo {
    std::string id;     // "purple", "dark", "light", "system", or the file name of a user theme.
    std::string label;  // The text for the menu, for example "Purple".
    std::string error;  // Why the app cannot use the theme file. Empty when it can.
};

// The built-in themes, then the themes in the "themes" folder of the configuration, then System.
// The app reads the folder again at each call.
std::vector<ThemeInfo> themes();

// The folder for the theme files of the user.
std::string userThemeFolder();

// The text for the menu, for example "Purple". An unknown id gives the label of Purple.
std::string themeLabel(const std::string& id);

// Reads the theme file again, uses its palette and sizes, and sets the Borealis theme to match.
// System uses Dark or Light from the system setting that Borealis read at start. When the app
// cannot use the theme, it uses Purple and returns the error. Otherwise it returns "".
std::string applyTheme(const std::string& id);

// "8:30 PM". Local time.
std::string clockTime(int64_t unixSeconds);
// "8:30". Local time, without AM or PM.
std::string shortClockTime(int64_t unixSeconds);
// "Mon, December 14". Local time.
std::string shortDate(int64_t unixSeconds);
// "Season 5, Episode 1", "Episode 4" or "".
std::string seasonEpisode(const twinlead::Airing& airing);
// "May 13, 2024" from "2024-05-13". Returns the text unchanged when it has another format.
std::string longDate(const std::string& isoDate);
// The title, or the event title for sports when the title is empty.
std::string displayTitle(const twinlead::Airing& airing);

// The text of an i18n key with the words of the server type. The function first tries the key
// with "@" and the server type, for example "main/program/add_pass@plex". Without that key, it
// uses the key itself, which has the words of Channels DVR.
std::string serverText(const std::string& key);

template <typename... Args>
std::string serverText(const std::string& key, Args&&... args)
{
    return fmt::format(fmt::runtime(serverText(key)), std::forward<Args>(args)...);
}

// Selects the form of a text for a count. For a count of 1, the key is "<key>_one".
// For other counts, the key is unchanged. Give the result to brls::getStr with the count.
inline std::string countKey(const std::string& key, size_t count) { return count == 1 ? key + "_one" : key; }

// Makes the frame of a full screen: no header, and the background of the theme. B closes the
// screen with popScreen. Without backHint, the hints do not show B, for a screen that shows
// another button that also goes back.
brls::AppletFrame* screenFrame(brls::View* content, bool backHint = true);

// Opens a full screen that screenFrame made. The new screen replaces the old screen at once, and
// then its content fades in. The fade of Borealis shows the old screen below the new screen until
// the fade ends, so the text of the two screens shows at the same time.
void pushScreen(brls::Activity* activity);

// Closes the top screen at once. Then the content of the screen below fades in.
void popScreen();
// Closes the given number of screens at once, for example to go from the settings to the guide.
void popScreens(size_t count);

// Applies the alpha of a view to all drawing in a custom draw function, until the end of the scope.
// Borealis colors apply the alpha with View::a(). Direct NanoVG colors do not, so without this a
// custom view does not fade with its screen.
class AlphaScope {
public:
    AlphaScope(NVGcontext* vg, float alpha) : vg(vg)
    {
        nvgSave(vg);
        nvgGlobalAlpha(vg, alpha);
    }
    ~AlphaScope() { nvgRestore(vg); }
    AlphaScope(const AlphaScope&) = delete;
    AlphaScope& operator=(const AlphaScope&) = delete;

private:
    NVGcontext* vg;
};

// Sets the text of a label that can be empty. An empty label is removed from the layout:
// Borealis gives an empty label all the free height, and the views above it then overlap.
void setOptionalText(brls::Label* label, const std::string& text);

// Adds a small rounded label ("chip") with the text to the box.
void addChip(brls::Box* box, const std::string& text, NVGcolor background, NVGcolor textColor);

// Draws text in one line, and cuts it with "..." when it is wider than maxWidth.
// Set the font, the size and the alignment before the call.
void drawFittedText(NVGcontext* vg, float x, float y, float maxWidth, const std::string& text);

// The colors of the theme, also the effects that the palette does not have.
const twinlead::theme::Colors& themeColors();
NVGcolor toNvg(const twinlead::theme::Color& color);

// How drawText draws a text.
struct TextLook {
    NVGcolor color;
    bool shadow = false;  // The text shadow of the theme, when the text is light.
    bool bold = false;
    // How much a bold text grows, in screen pixels. Large text needs more to look bold.
    float boldness = 0.6f;
    bool fade = false;    // A text that is too long fades out at the end, without "...".
};

// Draws one line of text from (x, y) with the current font, size and alignment, cut to maxWidth.
void drawText(NVGcontext* vg, float x, float y, float maxWidth, const std::string& text, const TextLook& look);

}  // namespace twinlead::style
