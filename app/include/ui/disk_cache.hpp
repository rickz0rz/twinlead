// Keeps downloaded images on the disk, so the next start of the app does not download them again.
//
// The key of a file is the URL of the image. A file has a hash of the key as its name. The
// functions are safe to call from more than one thread.

#pragma once

#include <cstdint>
#include <string>

namespace twinlead {

class DiskCache {
public:
    static DiskCache& instance();

    // Reads the file of the key into data. Returns false when there is no file. stale is true when
    // the file is older than maxAgeSeconds. A value of 0 means no age limit.
    bool read(const std::string& key, int64_t maxAgeSeconds, std::string& data, bool& stale);

    // Writes data as the file of the key. An error only writes to the log.
    void write(const std::string& key, const std::string& data);

    // Deletes the oldest files when all the files use more than the limit.
    void trim();

    // Deletes all the files. Returns the number of deleted files.
    int clear();

    const std::string& folder() const { return root; }

private:
    DiskCache();
    std::string pathOf(const std::string& key) const;

    std::string root;
};

}  // namespace twinlead
