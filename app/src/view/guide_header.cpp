#include "view/guide_header.hpp"

#include <ctime>

#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {

GuideHeader::GuideHeader() { this->setFocusable(false); }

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

    // The names of the screens, after the logo. The current screen is larger.
    struct Tab {
        std::string text;
        bool current;
    };
    const Tab tabs[] = {
        {"main/header/on_now"_i18n, current == GuideHeader::Tab::OnNow},
        {"main/header/guide"_i18n, current == GuideHeader::Tab::Guide},
        {"main/header/recordings"_i18n, current == GuideHeader::Tab::Recordings},
        {"main/header/settings"_i18n, current == GuideHeader::Tab::Settings},
    };
    // Thin: large lowercase names on one baseline. Caps: capital letters on one baseline, the
    // current one bold. Standard: small names, centered on the height.
    namespace th = twinlead::theme;
    th::TabStyle tabStyle = style::layout().tab_style;
    float tabX = std::max(logoRight + 120, x + width * 0.3f);
    float baseline = middle + 12;
    nvgTextAlign(vg, NVG_ALIGN_LEFT | (tabStyle == th::TabStyle::Standard ? NVG_ALIGN_MIDDLE : NVG_ALIGN_BASELINE));
    for (const auto& tab : tabs) {
        std::string text = tab.text;
        float size = 0;
        bool bold = false;
        if (tabStyle == th::TabStyle::Caps) {
            for (auto& c : text) {
                if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            }
            size = tab.current ? 37 : 23;
            bold = true;
        } else if (tabStyle == th::TabStyle::Thin) {
            size = tab.current ? 40 : 28;
        } else {
            size = 21;
            bold = true;
        }
        nvgFontSize(vg, size);
        style::TextLook look{tab.current ? style::text() : style::secondaryText()};
        look.shadow = true;
        look.bold = bold;
        float bounds[4];
        float advance = nvgTextBounds(vg, tabX, baseline, text.c_str(), nullptr, bounds);
        style::drawText(vg, tabX, tabStyle == th::TabStyle::Standard ? middle : baseline, advance + 10, text, look);
        tabX += advance + (tabStyle == th::TabStyle::Thin ? 48 : 36);
    }
}

}  // namespace twinlead
