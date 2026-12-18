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

RecordingRule Backend::record_series(const Airing& airing, const GuideChannelInfo& channel, bool new_only) const
{
    (void)airing;
    (void)channel;
    (void)new_only;
    throw std::logic_error("the server type cannot record a series");
}

void Backend::cancel_series(const RecordingRule& rule) const
{
    (void)rule;
    throw std::logic_error("the server type cannot record a series");
}

RecordingJob Backend::set_skipped(const RecordingJob& job, bool skip) const
{
    (void)job;
    (void)skip;
    throw std::logic_error("the server type cannot skip an airing");
}

bool Backend::set_favorite(const GuideChannelInfo&, bool) const
{
    throw std::logic_error("the server type cannot change the favorite channels");
}

}  // namespace twinlead
