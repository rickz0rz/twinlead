#include "view/guide_header.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <iterator>

#include "app_config.hpp"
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

void GuideHeader::willAppear(bool resetState)
{
    brls::View::willAppear(resetState);
    if (getVisibility() != brls::Visibility::VISIBLE) {
        return;
    }
    brls::View* root = this;
    while (root->getParent()) {
        root = root->getParent();
    }
    // The battery and the network icons stay.
    if (brls::View* time = root->getView("brls/hints/time")) {
        time->setVisibility(brls::Visibility::GONE);
    }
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
    for (int i = 0; i < 5; i++) {
        if (point.x >= tabLeft[i] && point.x < tabRight[i]) {
            int from = (int)current;
            pressTimes(i > from ? brls::BUTTON_RB : brls::BUTTON_LB, std::abs(i - from));
            return;
        }
    }
}

void GuideHeader::enableFocus(brls::View* backView, std::function<void()> exit)
{
    back = backView;
    this->setFocusable(true);
    this->setHideHighlight(true);
    this->registerAction("", brls::BUTTON_NAV_LEFT, [this](brls::View*) {
        if (selected > 0) {
            selected--;
        }
        return true;
    }, true, true);
    this->registerAction("", brls::BUTTON_NAV_RIGHT, [this](brls::View*) {
        if (selected < 4) {
            selected++;
        }
        return true;
    }, true, true);
    this->registerAction("", brls::BUTTON_NAV_DOWN, [this](brls::View*) {
        brls::Application::giveFocus(back);
        return true;
    }, true);
    this->registerAction("main/guide/details"_i18n, brls::BUTTON_A, [this](brls::View*) {
        go(selected);
        return true;
    }, false, false, brls::SOUND_CLICK);
    // B on the tabs asks to close the app. The hint is hidden, as on the guide.
    this->registerAction("hints/exit"_i18n, brls::BUTTON_B, [exit](brls::View*) {
        exit();
        return true;
    }, true);
}

void GuideHeader::focus()
{
    selected = (int)current;
    brls::Application::giveFocus(this);
}

void GuideHeader::onFocusGained()
{
    brls::View::onFocusGained();
    focused = true;
}

void GuideHeader::onFocusLost()
{
    brls::View::onFocusLost();
    focused = false;
}

// Goes to the screen of a tab, with the button that goes there from the guide. The focus goes back
// to the guide first, so that the guide has it again when the screen closes.
void GuideHeader::go(int tab)
{
    brls::Application::giveFocus(back);
    if (tab == (int)current) {
        return;
    }
    if (tab == (int)Tab::Search) {
        // The search opens above the library, so that L on it goes to the library.
        pressTimes(brls::BUTTON_RB, 2);
        return;
    }
    static const brls::ControllerButton kButtons[] = {brls::BUTTON_LB, brls::BUTTON_B, brls::BUTTON_RB,
                                                      brls::BUTTON_RB, brls::BUTTON_START};
    touch::press(back, kButtons[tab]);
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
        {"main/header/search"_i18n, current == GuideHeader::Tab::Search},
        {"main/header/settings"_i18n, current == GuideHeader::Tab::Settings},
    };
    // Thin: large lowercase names on one baseline. Caps: capital letters on one baseline, the
    // current one larger and bold, the others semibold, as in the Xbox and Windows app. Standard:
    // small names, centered on the height.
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

    // The tabs are centered between the logo and the clock.
    float tabX = std::max(logoRight + 40, logoRight + (clockLeft - logoRight - total) / 2);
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
        // With the focus, a line under the selected tab shows the tab that A goes to.
        if (focused && (int)i == selected) {
            nvgBeginPath(vg);
            float lineY = (tabStyle == th::TabStyle::Standard ? middle + tab.size / 2 : baseline) + 8;
            nvgRoundedRect(vg, tabX, lineY, tab.width, 4, 2);
            nvgFillColor(vg, brls::Application::getTheme()["brls/highlight/color1"]);
            nvgFill(vg);
        }
        tabX += tab.width + gap;
    }
}

ServerLostStrip::ServerLostStrip()
{
    this->setAxis(brls::Axis::ROW);
    this->setAlignItems(brls::AlignItems::CENTER);
    this->setPadding(6, 16, 6, 16);
    this->setMarginBottom(8);
    this->setCornerRadius(6);
    this->setBackgroundColor(style::recording());
    label = new brls::Label();
    label->setFontSize(18);
    label->setTextColor(style::osdText());
    label->setSingleLine(true);
    this->addView(label);
    subscription = server_lost_changed()->subscribe([this]() { update(); });
    update();
}

ServerLostStrip::~ServerLostStrip() { server_lost_changed()->unsubscribe(subscription); }

void ServerLostStrip::update()
{
    const auto& settings = config();
    bool lost = server_lost() && !settings.server_url.empty();
    if (lost) {
        label->setText(brls::getStr("main/server/lost",
                                    settings.server_name.empty() ? settings.server_url : settings.server_name));
    }
    this->setVisibility(lost ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
}

void addServerLostStrip(brls::View* view)
{
    auto* parent = dynamic_cast<brls::Box*>(view ? view->getParent() : nullptr);
    if (!parent) {
        return;
    }
    const auto& children = parent->getChildren();
    auto position = std::find(children.begin(), children.end(), view);
    parent->addView(new ServerLostStrip(), (size_t)(position - children.begin()) + 1);
}

}  // namespace twinlead
