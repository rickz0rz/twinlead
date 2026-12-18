#include "view/guide_header.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <iterator>

#include "ui/style.hpp"
#include "ui/touch.hpp"

using namespace brls::literals;

namespace twinlead {

namespace {

// Presses L or R count times, one press in each frame, so that each press goes to the screen
// that the last press opened.
void pressTimes(brls::ControllerButton button, int count)
{
    if (count <= 0) {
        return;
    }
    touch::press(brls::Application::getCurrentFocus(), button);
    brls::sync([button, count]() { pressTimes(button, count - 1); });
}

}  // namespace

GuideHeader::GuideHeader()
{
    this->setFocusable(false);
    touch::add(this)->onTap = [this](brls::Point point) { tapAt(point); };
}

brls::View* GuideHeader::hitTest(brls::Point point)
{
    // The header does not take the focus, but it takes taps.
    if (getVisibility() != brls::Visibility::VISIBLE || getAlpha() == 0.0f) {
        return nullptr;
    }
    return getFrame().pointInside(point) ? this : nullptr;
}

void GuideHeader::tapAt(brls::Point point)
{
    for (int i = 0; i < 4; i++) {
        if (point.x >= tabLeft[i] && point.x < tabRight[i]) {
            int from = (int)current;
            pressTimes(i > from ? brls::BUTTON_RB : brls::BUTTON_LB, std::abs(i - from));
            return;
        }
    }
}

GuideHeader::~GuideHeader()
{
    if (logo) {
        nvgDeleteImage(brls::Application::getNVGContext(), logo);
    }
}

void GuideHeader::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                       brls::FrameContext* ctx)
{
    style::AlphaScope fade(vg, getAlpha());
    float middle = y + height / 2;

    // The logo on the left. Load it at the first draw, when the NanoVG context exists.
    if (!logo) {
        std::string path = style::palette().light ? BRLS_ASSET("img/twinlead-logo-on-light.png")
                                                  : BRLS_ASSET("img/twinlead-logo-on-dark.png");
        logo = nvgCreateImage(vg, path.c_str(), 0);
        if (logo) {
            nvgImageSize(vg, logo, &logoWidth, &logoHeight);
        }
    }
    float logoRight = x;
    if (logo && logoHeight > 0) {
        float h = 34;
        float w = h * logoWidth / logoHeight;
        nvgBeginPath(vg);
        nvgRect(vg, x, middle - h / 2, w, h);
        nvgFillPaint(vg, nvgImagePattern(vg, x, middle - h / 2, w, h, 0, logo, 1.0f));
        nvgFill(vg);
        logoRight = x + w;
    }

    // The clock on the right.
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    nvgFontSize(vg, 30);
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    std::string clock = style::shortClockTime((int64_t)std::time(nullptr));
    style::TextLook clockLook{style::text()};
    clockLook.shadow = true;
    style::drawText(vg, x + width, middle, width, clock, clockLook);
    float clockBounds[4];
    float clockLeft = x + width - nvgTextBounds(vg, 0, 0, clock.c_str(), nullptr, clockBounds);

    // The names of the screens, after the logo. The current screen is larger.
    struct Tab {
        std::string text;
        bool current;
        float size = 0;
        float width = 0;
    };
    Tab tabs[] = {
        {"main/header/on_now"_i18n, current == GuideHeader::Tab::OnNow},
        {"main/header/guide"_i18n, current == GuideHeader::Tab::Guide},
        {"main/header/recordings"_i18n, current == GuideHeader::Tab::Recordings},
        {"main/header/settings"_i18n, current == GuideHeader::Tab::Settings},
    };
    // Thin: large lowercase names on one baseline. Caps: capital letters on one baseline, the
    // current one larger and bold, the others semibold, centered between the logo and the clock,
    // as in the Xbox and Windows app. Standard: small names, centered on the height.
    namespace th = twinlead::theme;
    th::TabStyle tabStyle = style::layout().tab_style;
    float gap = tabStyle == th::TabStyle::Thin ? 48 : tabStyle == th::TabStyle::Caps ? 59 : 36;
    float total = 0;
    for (auto& tab : tabs) {
        if (tabStyle == th::TabStyle::Caps) {
            for (auto& c : tab.text) {
                if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            }
            tab.size = tab.current ? 37 : 23;
        } else if (tabStyle == th::TabStyle::Thin) {
            tab.size = tab.current ? 40 : 28;
        } else {
            tab.size = 21;
        }
        nvgFontSize(vg, tab.size);
        float bounds[4];
        tab.width = nvgTextBounds(vg, 0, 0, tab.text.c_str(), nullptr, bounds);
        total += tab.width;
    }
    total += gap * (std::size(tabs) - 1);

    float tabX = std::max(logoRight + 120, x + width * 0.3f);
    if (tabStyle == th::TabStyle::Caps) {
        tabX = std::max(logoRight + 40, logoRight + (clockLeft - logoRight - total) / 2);
    }
    float baseline = middle + 12;
    nvgTextAlign(vg, NVG_ALIGN_LEFT | (tabStyle == th::TabStyle::Standard ? NVG_ALIGN_MIDDLE : NVG_ALIGN_BASELINE));
    for (size_t i = 0; i < std::size(tabs); i++) {
        const auto& tab = tabs[i];
        // Half of the gap on each side of a tab also takes its taps.
        tabLeft[i] = tabX - gap / 2;
        tabRight[i] = tabX + tab.width + gap / 2;
        nvgFontSize(vg, tab.size);
        style::TextLook look{tab.current ? style::text() : style::secondaryText()};
        look.shadow = true;
        if (tabStyle == th::TabStyle::Caps) {
            // Bold for the current tab and semibold for the others. The value is in screen pixels,
            // so it grows with the scale of the window.
            look.bold = true;
            look.boldness = (tab.current ? 2.0f : 0.8f) * brls::Application::windowScale;
        } else {
            look.bold = tabStyle == th::TabStyle::Standard;
        }
        style::drawText(vg, tabX, tabStyle == th::TabStyle::Standard ? middle : baseline, tab.width + 10, tab.text,
                        look);
        tabX += tab.width + gap;
    }
}

}  // namespace twinlead
