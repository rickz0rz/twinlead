// Text for the keyboard in desktop tests. The "text:VALUE" item of TWINLEAD_TEST_INPUT sets it.
// The next screen that asks for text then gets it, and the keyboard does not open.

#pragma once

#include <optional>
#include <string>

namespace twinlead::test_text {

inline std::optional<std::string>& pending()
{
    static std::optional<std::string> value;
    return value;
}

// Gives the test text one time, or nothing when no test set it.
inline std::optional<std::string> take()
{
    auto value = pending();
    pending().reset();
    return value;
}

}  // namespace twinlead::test_text
