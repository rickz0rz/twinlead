// Theme files: the colors and the sizes of the guide, in JSON. The app reads the built-in themes
// from its resources and the themes of the user from the "themes" folder of the configuration.
// See docs/design/themes.md for the format.

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace twinlead::theme {

// One color, 0 to 255 in each channel.
struct Color {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 255;

    bool operator==(const Color& other) const
    {
        return r == other.r && g == other.g && b == other.b && a == other.a;
    }
    bool operator!=(const Color& other) const { return !(*this == other); }
};

// Reads "#RRGGBB" or "#RRGGBBAA". Returns nothing for other text.
std::optional<Color> parse_color(const std::string& text);

// "#RRGGBB", or "#RRGGBBAA" when the color is not opaque.
std::string format_color(const Color& color);

// The colors of a theme. The default values are the colors of the Purple theme.
struct Colors {
    Color background{24, 17, 36};
    Color channel_cell{118, 94, 166};
    Color channel_cell_focused{222, 208, 250};
    Color program_now{68, 39, 116};
    Color program_later{44, 30, 72};
    Color program_focused{222, 208, 250};
    Color accent{160, 100, 255};          // Progress bars, badges and the focus highlight.
    Color recording{232, 64, 76};         // The mark of an airing that the server records.
    Color text{255, 255, 255};
    Color text_later{255, 255, 255};      // Titles of the airings that are not on now.
    Color text_on_focused{32, 20, 50};    // Text on a focused cell.
    Color secondary_text{185, 170, 212};
    Color secondary_text_on_focused{90, 70, 130};
    Color time_text{185, 170, 212};       // The times above the grid.
    Color text_on_accent{255, 255, 255};  // Text on the accent and recording colors.
    Color chip{76, 48, 128};
    Color chip_new{128, 128, 30};
    Color chip_rating{255, 255, 255};
    Color separator{70, 55, 100};
    Color primary_button{118, 94, 166};
    Color primary_button_text{255, 255, 255};
    Color cell_border{0, 0, 0, 0};        // The edge of the guide cells, when border_width > 0.
    Color focus_border{0, 0, 0, 0};       // The edge of the focused cell, with the glossy focus.
    Color channel_number_text{255, 255, 255};  // The channel numbers in the guide.
    Color channel_name_text{255, 255, 255};    // The channel names in the guide.
    Color details_text{255, 255, 255};         // The description in the program details of the guide.
    Color logo_background{118, 94, 166};  // The box behind a channel logo, outside the guide.
    Color menu_focus{0, 0, 0, 0};         // The focused row of menus and lists. Clear: the Borealis color.
    Color menu_focus_text{0, 0, 0, 0};    // The text of the focused row. Clear: the color that the app picks.

    // The effects below are off when their color is clear.
    // The second color of a gradient. The channel cells change from the left to the right, and the
    // airings from the top to the bottom.
    Color channel_cell_end{0, 0, 0, 0};
    Color program_now_end{0, 0, 0, 0};
    Color program_later_end{0, 0, 0, 0};
    Color program_focused_end{0, 0, 0, 0};
    Color cell_highlight{0, 0, 0, 0};    // A line of light at the top of the airings that are not focused.
    Color focus_rim{0, 0, 0, 0};         // A 2-unit edge on the focused airing.
    Color focus_inner_edge{0, 0, 0, 0};  // A 3-unit edge in the focus rim.
    Color edge_point_tint{0, 0, 0, 0};   // The area next to the point of an airing, with the "points" edge marks.
    Color text_shadow{0, 0, 0, 0};       // A shadow under the light text of the guide.
    Color hd_badge{190, 210, 235, 150};  // The HD badge, with the hd_badges layout.
    Color hd_badge_text{10, 30, 70};
    Color details_frame{0, 0, 0, 0};     // A 5-unit frame on the picture, with the classic details.
};

// A color at a position of a gradient, from 0 to 1.
struct GradientStop {
    float at = 0;
    Color color;
};

// A point or a size as fractions of the width and the height of the screen.
struct Point {
    float x = 0;
    float y = 0;
};

// A soft oval of light. It can move from its center to "drift_to" and back.
struct Glow {
    Color color;
    Point center;
    Point size;
    std::optional<Point> drift_to;
    float drift_seconds = 0;
};

// A radial shadow at the edges of the screen.
struct Vignette {
    Point center{0.5f, 0.5f};
    Point radius{0.75f, 0.75f};
    float start = 0.5f;  // Clear inside this fraction of the radius.
    Color color;
};

// Large, faint text on the backdrop.
struct Watermark {
    std::string text;
    float size = 120;  // Borealis units.
    Color color;
    float offset_x = 0;  // From the top left corner of the screen, in Borealis units.
    float offset_y = 0;
};

// The background of the screens. Without a backdrop, the screens use the background color.
struct Backdrop {
    Color top;               // A gradient from the top to the bottom of the screen.
    Color bottom;
    Color glow{0, 0, 0, 0};  // A radial glow on the gradient. Clear means no glow.
    float glow_x = 0.5f;     // The center of the glow, as a fraction of the width and the height.
    float glow_y = 0.0f;
    float glow_radius = 0.6f;  // As a fraction of the width.
    float glow_height = 0;     // The vertical radius, as a fraction of the height. 0: a circle.
    // A gradient with more colors, between two points. When it has stops, it replaces top and bottom.
    Point gradient_from{0, 0};
    Point gradient_to{0, 1};
    std::vector<GradientStop> gradient;
    std::vector<Glow> glows;
    std::optional<Vignette> vignette;
    std::optional<Watermark> watermark;
};

enum class DetailsPosition { Top, Bottom };
enum class ChannelCellStyle { Logo, NumberName };
enum class FocusStyle { Fill, Glossy };
enum class HeaderStyle { None, Tabs };
enum class FilterPosition { Corner, Side };
enum class EdgeMarks { None, Glyphs, Points };
enum class TitleAlign { Left, Center };
enum class TabStyle { Standard, Thin, Caps };
enum class DetailsStyle { Standard, Classic };
enum class PreviewPosition { None, Corner };

// The arrangement of the guide screen.
struct Layout {
    DetailsPosition details = DetailsPosition::Top;  // The program details, above or below the grid.
    bool details_image = true;                       // Show the program image in the details.
    ChannelCellStyle channel_cell = ChannelCellStyle::Logo;
    FocusStyle focus = FocusStyle::Fill;
    // The marks on airings that continue past the edge of the grid: small arrows, or a point.
    EdgeMarks edge_marks = EdgeMarks::Glyphs;
    TitleAlign title_align = TitleAlign::Left;  // The titles of the airings.
    bool strong_titles = false;  // Bold titles of the airings. A focused title is always bold.
    bool fade_titles = false;    // A long title fades out at the end, without "...".
    bool hd_badges = false;      // An "HD" badge on the airings with the HD tag.
    bool channel_name_column = false;  // With number_name: the name in a column after the number.
    bool channel_cell_border = true;   // The cell_border also on the channel cells.
    bool corner_date = false;          // The date above the channels, when no filter is on.
    TabStyle tab_style = TabStyle::Standard;  // The tabs of the header.
    // Classic: a 4:3 picture with a frame and the channel number below the grid, then the title,
    // the description and the time line.
    DetailsStyle details_style = DetailsStyle::Standard;
    bool progress_bars = true;  // A line at the bottom of an airing that is on now, for the time that passed.
    // Tabs: a header with the logo, the names of the screens and a clock, above the guide.
    HeaderStyle header = HeaderStyle::None;
    // Corner: the filter name above the channels. Side: the filter name in a vertical tab on the
    // left of the grid, and the date above the channels.
    FilterPosition filter = FilterPosition::Corner;
    // Corner: live TV continues next to the program details after the player closes.
    PreviewPosition preview = PreviewPosition::None;
};

// The sizes of the guide grid, in Borealis units (1280 x 720 screen).
struct GuideSizes {
    float row_height = 62;
    float row_gap = 6;
    float cell_gap = 6;
    float channel_width = 200;
    float corner_radius = 4;
    float border_width = 0;
    float title_size = 21;           // Program titles.
    float channel_number_size = 22;
    float time_size = 20;            // The times above the grid.
    float focus_radius = -1;         // The corners of the focused airing. Less than 0: corner_radius.
    float text_shadow_blur = 4;
    float text_shadow_offset = 0.67f;  // Down.
};

struct Theme {
    std::string name;     // The name in the theme menu.
    bool light = false;   // Use the light Borealis theme for dialogs and menus.
    Colors colors;
    GuideSizes guide;
    std::optional<Backdrop> backdrop;
    Layout layout;
};

// The names of the color keys in a theme file, in the order of Colors.
const std::vector<std::string>& color_keys();

// Gets the color with the key from color_keys(). Returns nullptr for an unknown key.
Color* color_by_key(Colors& colors, const std::string& key);

// The text of a theme file that the app cannot use.
class ThemeError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Gives the theme with the id, or nothing when no theme has the id.
using ThemeLookup = std::function<std::optional<Theme>(const std::string& id)>;

// Reads a theme file. The values start from the theme that "extends" names, from lookup.
// Without "extends", they start from Theme{}. The values in the file replace them.
// Throws ThemeError for bad JSON, an unknown key, a bad value, or an "extends" with no theme.
Theme parse_theme(const std::string& text, const ThemeLookup& lookup = {});

}  // namespace twinlead::theme
