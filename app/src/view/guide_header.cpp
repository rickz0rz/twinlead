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
    nvgFillColor(vg, style::text());
    std::string clock = style::shortClockTime((int64_t)std::time(nullptr));
    nvgText(vg, x + width, middle, clock.c_str(), nullptr);

    // The names of the screens, after the logo. The guide is the current screen, so it is larger.
    struct Tab {
        std::string text;
        bool current;
    };
    const Tab tabs[] = {
        {"main/header/guide"_i18n, true},
        {"main/header/recordings"_i18n, false},
        {"main/header/options"_i18n, false},
    };
    float tabX = std::max(logoRight + 120, x + width * 0.3f);
    float baseline = middle + 12;
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_BASELINE);
    for (const auto& tab : tabs) {
        nvgFontSize(vg, tab.current ? 40 : 28);
        nvgFillColor(vg, tab.current ? style::text() : style::secondaryText());
        float bounds[4];
        float advance = nvgTextBounds(vg, tabX, baseline, tab.text.c_str(), nullptr, bounds);
        nvgText(vg, tabX, baseline, tab.text.c_str(), nullptr);
        tabX += advance + 48;
    }
}

}  // namespace twinlead
