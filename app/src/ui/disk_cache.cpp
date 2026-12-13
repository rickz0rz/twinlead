#include "ui/disk_cache.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <borealis/core/logger.hpp>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

namespace twinlead {
namespace {

// When the files use more than this, trim() deletes the oldest files until they use kTrimTo.
constexpr int64_t kMaxBytes = 100LL * 1024 * 1024;
constexpr int64_t kTrimTo = 80LL * 1024 * 1024;
constexpr const char* kExtension = ".img";

std::string cacheFolder()
{
#ifdef __SWITCH__
    return "sdmc:/switch/twinlead/cache/images";
#else
    const char* home = std::getenv("HOME");
    std::string base = home ? home : ".";
#ifdef __APPLE__
    return base + "/Library/Caches/twinlead/images";
#else
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg == '/') {
        return std::string(xdg) + "/twinlead/images";
    }
    return base + "/.cache/twinlead/images";
#endif
#endif
}

// Makes the folder and each folder above it. A folder that exists is not an error.
void makeFolders(const std::string& folder)
{
    size_t start = folder.find(":/") == std::string::npos ? 1 : folder.find(":/") + 2;
    size_t position = folder.find('/', start);
    while (position != std::string::npos) {
        mkdir(folder.substr(0, position).c_str(), 0755);
        position = folder.find('/', position + 1);
    }
    mkdir(folder.c_str(), 0755);
}

// FNV-1a, 64 bits. The hash only names files. It does not need to resist attacks.
std::string hashOf(const std::string& key)
{
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : key) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    char text[17];
    std::snprintf(text, sizeof(text), "%016llx", (unsigned long long)hash);
    return text;
}

struct CacheFile {
    std::string path;
    int64_t size = 0;
    time_t modified = 0;
};

// Gives each file in the subfolders of the cache folder.
std::vector<CacheFile> listFiles(const std::string& root)
{
    std::vector<CacheFile> files;
    DIR* top = opendir(root.c_str());
    if (!top) {
        return files;
    }
    while (dirent* sub = readdir(top)) {
        std::string name = sub->d_name;
        if (name == "." || name == "..") {
            continue;
        }
        std::string folder = root + "/" + name;
        DIR* inner = opendir(folder.c_str());
        if (!inner) {
            continue;
        }
        while (dirent* entry = readdir(inner)) {
            std::string file = entry->d_name;
            if (file == "." || file == "..") {
                continue;
            }
            CacheFile item;
            item.path = folder + "/" + file;
            struct stat info;
            if (stat(item.path.c_str(), &info) == 0) {
                item.size = (int64_t)info.st_size;
                item.modified = info.st_mtime;
            }
            files.push_back(std::move(item));
        }
        closedir(inner);
    }
    closedir(top);
    return files;
}

}  // namespace

DiskCache& DiskCache::instance()
{
    static DiskCache* cache = new DiskCache();
    return *cache;
}

DiskCache::DiskCache() : root(cacheFolder()) {}

std::string DiskCache::pathOf(const std::string& key) const
{
    // Subfolders keep each folder small. FAT32 on the SD card of the Switch is slow with many
    // files in one folder.
    std::string hash = hashOf(key);
    return root + "/" + hash.substr(0, 2) + "/" + hash + kExtension;
}

bool DiskCache::read(const std::string& key, int64_t maxAgeSeconds, std::string& data, bool& stale)
{
    std::string path = pathOf(key);
    struct stat info;
    if (stat(path.c_str(), &info) != 0) {
        return false;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (data.empty()) {
        return false;
    }
    stale = maxAgeSeconds > 0 && std::time(nullptr) - info.st_mtime > maxAgeSeconds;
    return true;
}

void DiskCache::write(const std::string& key, const std::string& data)
{
    static std::atomic<unsigned> counter{0};
    std::string path = pathOf(key);
    makeFolders(path.substr(0, path.find_last_of('/')));
    // Each write uses its own temporary file. A file that another thread reads is always complete.
    std::string temporary = path + "." + std::to_string(counter++) + ".new";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) {
            brls::Logger::warning("Image cache: cannot write {}", temporary);
            return;
        }
        file.write(data.data(), (std::streamsize)data.size());
        if (!file) {
            file.close();
            std::remove(temporary.c_str());
            brls::Logger::warning("Image cache: cannot write {}", temporary);
            return;
        }
    }
    // On the FAT file system of the Switch, rename does not replace a file.
    std::remove(path.c_str());
    if (std::rename(temporary.c_str(), path.c_str()) != 0) {
        std::remove(temporary.c_str());
    }
}

void DiskCache::trim()
{
    std::vector<CacheFile> files = listFiles(root);
    int64_t total = 0;
    for (const auto& file : files) {
        total += file.size;
    }
    if (total <= kMaxBytes) {
        brls::Logger::info("Image cache: {} files, {} KB", files.size(), total / 1024);
        return;
    }
    std::sort(files.begin(), files.end(),
              [](const CacheFile& a, const CacheFile& b) { return a.modified < b.modified; });
    size_t deleted = 0;
    for (const auto& file : files) {
        if (total <= kTrimTo) {
            break;
        }
        if (std::remove(file.path.c_str()) == 0) {
            total -= file.size;
            deleted++;
        }
    }
    brls::Logger::info("Image cache: deleted {} old files, {} KB remain", deleted, total / 1024);
}

int DiskCache::clear()
{
    int deleted = 0;
    for (const auto& file : listFiles(root)) {
        if (std::remove(file.path.c_str()) == 0) {
            deleted++;
        }
    }
    brls::Logger::info("Image cache: deleted {} files", deleted);
    return deleted;
}

}  // namespace twinlead
