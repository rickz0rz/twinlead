#include "twinlead/backend.hpp"

#include <stdexcept>

namespace twinlead {

void Recordings::delete_recording(const std::string& episode_id) const
{
    (void)episode_id;
    throw std::logic_error("the server type cannot delete recordings");
}

}  // namespace twinlead
