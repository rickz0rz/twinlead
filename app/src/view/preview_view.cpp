#include "view/preview_view.hpp"

#include <cmath>
#include <string>

#include "player/playback_session.hpp"
#include "ui/keys.hpp"
#include "ui/style.hpp"
#include "ui/touch.hpp"

using namespace brls::literals;

namespace twinlead {

PreviewView::PreviewView()
{
    this->setFocusable(false);
    touch::add(this)->onTap = [this](brls::Point) {
        if (onTap) onTap();
    };
}

brls::View* PreviewView::hitTest(brls::Point point)
{
    if (getVisibility() != brls::Visibility::VISIBLE || getAlpha() == 0.0f) {
        return nullptr;
    }
    return getFrame().pointInside(point) ? this : nullptr;
}

void PreviewView::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style,
                       brls::FrameContext*)
{
    auto& session = PlaybackSession::instance();
    if (!session.inPreview()) {
        return;
    }
    auto& player = MpvPlayer::instance();
    style::AlphaScope fade(vg, getAlpha());

    nvgBeginPath(vg);
    nvgRect(vg, x, y, width, height);
    nvgFillColor(vg, nvgRGB(0, 0, 0));
    nvgFill(vg);

    // The picture has the size of the view in pixels of the window.
    float scale = brls::Application::windowScale;
    int image = player.renderImage(vg, (int)std::lround(width * scale), (int)std::lround(height * scale));
    if (image && !session.opening()) {
        nvgBeginPath(vg);
        nvgRect(vg, x, y, width, height);
        nvgFillPaint(vg, nvgImagePattern(vg, x, y, width, height, 0, image, 1.0f));
        nvgFill(vg);
    }

    std::string status;
    if (session.opening()) {
        status = "main/player/tuning"_i18n;
    } else if (player.buffering()) {
        status = "main/player/buffering"_i18n;
    } else if (player.paused()) {
        status = "main/player/paused"_i18n;
    }
    if (!status.empty()) {
        nvgBeginPath(vg);
        nvgRect(vg, x, y, width, height);
        nvgFillColor(vg, nvgRGBA(0, 0, 0, 120));
        nvgFill(vg);
        nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
        nvgFontSize(vg, 20);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, style::osdText());
        nvgText(vg, x + width / 2, y + height / 2, status.c_str(), nullptr);
    }

    // A label at the bottom shows the button that goes back to full size.
    const float labelHeight = 26;
    std::string label = keys::icon(brls::BUTTON_RSB) + "  " + "main/guide/full_screen"_i18n;
    nvgBeginPath(vg);
    nvgRect(vg, x, y + height - labelHeight, width, labelHeight);
    nvgFillColor(vg, nvgRGBA(0, 0, 0, 160));
    nvgFill(vg);
    nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
    nvgFontSize(vg, 16);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, style::osdText());
    nvgText(vg, x + width / 2, y + height - labelHeight / 2, label.c_str(), nullptr);

    nvgBeginPath(vg);
    nvgRect(vg, x - 1, y - 1, width + 2, height + 2);
    nvgStrokeColor(vg, style::palette().focusBorder);
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);
}

}  // namespace twinlead
