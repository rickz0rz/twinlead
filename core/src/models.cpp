#include "twinlead/models.hpp"

#include <algorithm>

namespace twinlead {

std::vector<std::pair<double, double>> Episode::commercial_breaks() const
{
    std::vector<std::pair<double, double>> breaks;
    for (size_t i = 0; i + 1 < commercials.size(); i += 2) {
        breaks.emplace_back(commercials[i], commercials[i + 1]);
    }
    return breaks;
}

size_t append_airings(std::vector<Airing>& airings, std::vector<Airing> more)
{
    std::sort(more.begin(), more.end(), [](const Airing& a, const Airing& b) { return a.time < b.time; });
    int64_t lastEnd = airings_end(airings);
    size_t added = 0;
    for (auto& airing : more) {
        if (airing.time >= lastEnd) {
            lastEnd = airing.ends_at();
            airings.push_back(std::move(airing));
            added++;
        }
    }
    return added;
}

int64_t airings_end(const std::vector<Airing>& airings)
{
    int64_t end = 0;
    for (const auto& airing : airings) {
        end = std::max(end, airing.ends_at());
    }
    return end;
}

}  // namespace twinlead
