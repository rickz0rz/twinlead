#include "view/about_view.hpp"

#include "app_config.hpp"
#include "ui/style.hpp"

using namespace brls::literals;

namespace twinlead {
namespace {

constexpr const char* kProjectUrl = "github.com/rickz0rz/twinlead";

brls::Label* addLabel(brls::Box* box, const std::string& text, float size, NVGcolor color, float marginTop)
{
    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(size);
    label->setTextColor(color);
    label->setMarginTop(marginTop);
    box->addView(label);
    return label;
}

}  // namespace

brls::View* AboutActivity::createContentView()
{
    auto* box = new brls::Box(brls::Axis::COLUMN);
    box->setPadding(40, 80, 30, 80);
    box->setGrow(1);
    // The frame needs a focusable view for its Back action.
    box->setFocusable(true);
    box->setHideHighlight(true);

    // The logo has a version for dark backgrounds and a version for light backgrounds. The files
    // come from the SVG files in branding/.
    auto* logo = new brls::Image();
    logo->setImageFromRes(style::palette().light ? "img/twinlead-logo-on-light.png" : "img/twinlead-logo-on-dark.png");
    logo->setScalingType(brls::ImageScalingType::FIT);
    logo->setImageAlign(brls::ImageAlignment::LEFT);
    logo->setSize(brls::Size(363, 64));
    box->addView(logo);
    addLabel(box, "main/about/tagline"_i18n, 24, style::text(), 16);
    addLabel(box, brls::getStr("main/about/version", APP_VERSION), 20, style::secondaryText(), 8);

    addLabel(box, "main/about/unofficial"_i18n, 20, style::text(), 32);
    addLabel(box, "main/about/unofficial_plex"_i18n, 20, style::text(), 12);
    addLabel(box, "main/about/unofficial_jellyfin"_i18n, 20, style::text(), 12);

    addLabel(box, "main/about/project"_i18n, 20, style::secondaryText(), 32);
    addLabel(box, kProjectUrl, 24, style::text(), 6);

    const auto& config = twinlead::config();
    std::string server = config.server_url.empty() ? "main/about/no_server"_i18n
                         : config.server_name.empty() ? config.server_url
                                                      : config.server_name + "   " + config.server_url;
    addLabel(box, "main/about/server"_i18n, 20, style::secondaryText(), 32);
    addLabel(box, server, 24, style::text(), 6);

    addLabel(box, "main/about/libraries"_i18n, 18, style::secondaryText(), 40);

    return style::screenFrame(box);
}

}  // namespace twinlead
