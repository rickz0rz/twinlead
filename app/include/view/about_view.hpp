// The About screen: the name and version of the app, the project page, and the server in use.

#pragma once

#include <borealis.hpp>

namespace twinlead {

class AboutActivity : public brls::Activity {
public:
    brls::View* createContentView() override;
};

}  // namespace twinlead
