#include "twinlead/models.hpp"

namespace twinlead {

std::vector<std::pair<double, double>> Episode::commercial_breaks() const
{
    std::vector<std::pair<double, double>> breaks;
    for (size_t i = 0; i + 1 < commercials.size(); i += 2) {
        breaks.emplace_back(commercials[i], commercials[i + 1]);
    }
    return breaks;
}

}  // namespace twinlead
