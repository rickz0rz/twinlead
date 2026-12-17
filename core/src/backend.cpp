#include "twinlead/backend.hpp"

#include <stdexcept>

namespace twinlead {

void Recordings::delete_recording(const std::string& episode_id) const
{
    (void)episode_id;
    throw std::logic_error("the server type cannot delete recordings");
}

RecordingJob Backend::record_airing(const Airing& airing, const GuideChannelInfo& channel) const
{
    (void)airing;
    (void)channel;
    throw std::logic_error("the server type cannot record");
}

void Backend::cancel_recording(const RecordingJob& job) const
{
    (void)job;
    throw std::logic_error("the server type cannot record");
}

}  // namespace twinlead
