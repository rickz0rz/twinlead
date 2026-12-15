// Downloads images on worker threads and keeps them as NanoVG textures.
//
// Call all functions on the UI thread. A view asks for its texture in each frame. The cache deletes
// the textures that no view used for some time, so a texture stays valid while a view draws it.

#pragma once

#include <pthread.h>

#include <atomic>
#include <borealis.hpp>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace twinlead {

// The decoded pixels of an image, 4 bytes (RGBA) for each pixel.
struct ImagePixels {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

class ImageCache {
public:
    static ImageCache& instance();

    // The texture for the URL. Returns 0 while the image loads, or when it did not load.
    // The first call starts the download.
    int texture(const std::string& url);

    // The URL with plain HTTP and the given size. The guide images come from a server that accepts
    // "w" and "h" values. Plain HTTP removes the need for TLS certificates on the Switch. The size
    // also goes in a "#fit=WxH" fragment. The cache makes a larger image smaller, for example a
    // custom channel logo from another server.
    static std::string sized(const std::string& url, int width, int height);

    // Stops new downloads while true. The player pauses them while a stream opens: on the Switch,
    // the network has few sessions, and a download can make the stream wait.
    void setPaused(bool paused);

    // Header lines for the images of one server, for example the token of a Plex server. A URL
    // that starts with prefix gets the lines. The URLs and the disk cache do not contain them. An
    // empty prefix removes the lines. It is safe to call before the cache exists.
    static void setServerHeaders(const std::string& prefix, std::vector<std::string> headers);

private:
    ImageCache();
    static void* workerEntry(void* self);
    void worker();
    void evict();
    // Stops the workers and waits for them. On the Switch, the app runs in the process of the
    // homebrew loader. A thread that is still alive after the app exits damages the next app.
    void shutdown();

    std::vector<pthread_t> workers;
    std::atomic<bool> stopping{false};

    enum class State { Loading, Ready, Failed };
    struct Entry {
        State state = State::Loading;
        int texture = 0;
        brls::Time lastUse = 0;
    };

    std::unordered_map<std::string, Entry> entries;

    // Shared with the workers.
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::string> queue;
    bool paused = false;
};

// A view that shows an image from a URL. It fills its frame and cuts the edges that do not fit.
class RemoteImage : public brls::View {
public:
    RemoteImage();
    void setUrl(const std::string& url);
    void setCornerRadius(float radius) { cornerRadius = radius; }
    // With contain, the image shows in full inside the view, for example a channel logo. Without
    // it, the image fills the view. In XML: fit="contain" or fit="cover".
    void setContain(bool value) { contain = value; }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;
    static brls::View* create() { return new RemoteImage(); }

private:
    std::string url;
    float cornerRadius = 6;
    bool contain = false;
};

// Draws a texture that fills the rectangle and keeps its aspect ratio ("cover").
void drawImageCover(NVGcontext* vg, int texture, float x, float y, float width, float height, float radius,
                    float alpha = 1.0f);
// Draws a texture inside the rectangle and keeps its aspect ratio ("contain").
void drawImageContain(NVGcontext* vg, int texture, float x, float y, float width, float height, float alpha = 1.0f);

}  // namespace twinlead
