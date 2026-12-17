#include "ui/image_cache.hpp"

#include <algorithm>
#include <borealis/extern/nanovg/stb_image.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <vector>

#include "twinlead/http.hpp"
#include "ui/disk_cache.hpp"

// stb_image_write writes the PNG files of the disk cache. The Borealis submodule has a copy in
// GLFW. STB_IMAGE_WRITE_STATIC keeps its functions in this file.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../../library/borealis/library/lib/extern/glfw/deps/stb_image_write.h"
#pragma GCC diagnostic pop

namespace twinlead {
namespace {

// In applet mode, Borealis asks for only 2 network sessions. One worker leaves one for the player.
constexpr int kWorkersApplication = 3;
constexpr int kWorkersApplet = 1;
// The most textures to keep. A guide logo at 120x90 uses about 43 KB of GPU memory.
constexpr size_t kMaxTextures = 400;
// A texture that no view used for this time can go.
constexpr brls::Time kKeepUnusedUs = 3 * 1000 * 1000;
// The most downloads that wait. When the user scrolls fast, the oldest requests are no longer visible.
constexpr size_t kMaxQueue = 48;
// The size for an image without a size in its URL.
constexpr int kDefaultWidth = 1280;
constexpr int kDefaultHeight = 720;
// The most pixels to decode. A larger image fails, because its pixels need too much memory.
constexpr long kMaxSourcePixels = 16L * 1000 * 1000;
// The fragment that sized() adds to a URL. curl does not send the fragment.
constexpr const char* kFitMark = "#fit=";
// A Gracenote image never changes: a new image gets a new URL. An image from another server can
// change, so the disk cache keeps it for this time only.
constexpr int64_t kMaxAgeOtherSeconds = 7 * 24 * 60 * 60;

bool isGracenote(const std::string& url) { return url.find("tmsimg.fancybits.co/") != std::string::npos; }

void appendBytes(void* context, void* data, int size)
{
    static_cast<std::string*>(context)->append(static_cast<const char*>(data), (size_t)size);
}

// The image as a PNG file.
std::string encodePng(const ImagePixels& image)
{
    std::string result;
    if (!stbi_write_png_to_func(appendBytes, &result, image.width, image.height, 4, image.rgba.data(),
                                image.width * 4)) {
        result.clear();
    }
    return result;
}

// Removes the size fragment from the URL. Gives the size in width and height, or the default size.
std::string readFit(const std::string& url, int& width, int& height)
{
    width = kDefaultWidth;
    height = kDefaultHeight;
    size_t mark = url.rfind(kFitMark);
    if (mark == std::string::npos) {
        return url;
    }
    int w = 0;
    int h = 0;
    if (std::sscanf(url.c_str() + mark + std::strlen(kFitMark), "%dx%d", &w, &h) == 2 && w > 0 && h > 0) {
        width = w;
        height = h;
    }
    return url.substr(0, mark);
}

// Makes the image smaller, so that it covers width x height and is not larger than necessary.
// Each new pixel is the mean of the source pixels below it. The mean uses alpha as the weight, so
// the transparent pixels do not make dark edges.
void shrink(ImagePixels& image, int width, int height)
{
    float scale = std::max((float)width / (float)image.width, (float)height / (float)image.height);
    if (scale >= 1.0f) {
        return;
    }
    int newWidth = std::max(1, (int)((float)image.width * scale + 0.5f));
    int newHeight = std::max(1, (int)((float)image.height * scale + 0.5f));
    std::vector<unsigned char> result((size_t)newWidth * newHeight * 4);
    for (int y = 0; y < newHeight; y++) {
        int y0 = (int)((long)y * image.height / newHeight);
        int y1 = std::max(y0 + 1, (int)((long)(y + 1) * image.height / newHeight));
        for (int x = 0; x < newWidth; x++) {
            int x0 = (int)((long)x * image.width / newWidth);
            int x1 = std::max(x0 + 1, (int)((long)(x + 1) * image.width / newWidth));
            double red = 0, green = 0, blue = 0, alpha = 0;
            for (int sy = y0; sy < y1; sy++) {
                const unsigned char* p = &image.rgba[((size_t)sy * image.width + x0) * 4];
                for (int sx = x0; sx < x1; sx++, p += 4) {
                    red += p[0] * p[3];
                    green += p[1] * p[3];
                    blue += p[2] * p[3];
                    alpha += p[3];
                }
            }
            unsigned char* out = &result[((size_t)y * newWidth + x) * 4];
            int count = (x1 - x0) * (y1 - y0);
            if (alpha > 0) {
                out[0] = (unsigned char)(red / alpha + 0.5);
                out[1] = (unsigned char)(green / alpha + 0.5);
                out[2] = (unsigned char)(blue / alpha + 0.5);
            } else {
                out[0] = out[1] = out[2] = 0;
            }
            out[3] = (unsigned char)(alpha / count + 0.5);
        }
    }
    image.width = newWidth;
    image.height = newHeight;
    image.rgba = std::move(result);
}

// Decodes the image and makes it smaller. Gives an empty image when the data is not an image.
// shrunk becomes true when the image became smaller.
ImagePixels decode(const std::string& data, int width, int height, const std::string& url, bool& shrunk)
{
    shrunk = false;
    ImagePixels image;
    const auto* bytes = (const unsigned char*)data.data();
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(bytes, (int)data.size(), &w, &h, &channels)) {
        brls::Logger::warning("Image {}: not an image", url);
        return image;
    }
    if ((long)w * h > kMaxSourcePixels) {
        brls::Logger::warning("Image {}: {}x{} is too large", url, w, h);
        return image;
    }
    unsigned char* pixels = stbi_load_from_memory(bytes, (int)data.size(), &w, &h, &channels, 4);
    if (!pixels) {
        brls::Logger::warning("Image {}: {}", url, stbi_failure_reason());
        return image;
    }
    image.width = w;
    image.height = h;
    image.rgba.assign(pixels, pixels + (size_t)w * h * 4);
    stbi_image_free(pixels);
    shrink(image, width, height);
    shrunk = image.width != w || image.height != h;
    return image;
}

}  // namespace

ImageCache& ImageCache::instance()
{
    // The cache is never deleted. Its workers stop when the app exits.
    static ImageCache* cache = new ImageCache();
    return *cache;
}

ImageCache::ImageCache()
{
    // pthreads, as Borealis and Switchfin use on the Switch. The main thread did not come back from
    // std::thread on the Switch.
    int count = brls::Application::getPlatform()->isApplicationMode() ? kWorkersApplication : kWorkersApplet;
    for (int i = 0; i < count; i++) {
        pthread_t thread;
        if (pthread_create(&thread, nullptr, &ImageCache::workerEntry, this) == 0) {
            workers.push_back(thread);
        } else {
            brls::Logger::error("Cannot start an image worker");
        }
    }
    brls::Application::getExitEvent()->subscribe([this]() { shutdown(); });
}

void ImageCache::shutdown()
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
    }
    wake.notify_all();
    for (pthread_t thread : workers) {
        pthread_join(thread, nullptr);
    }
    workers.clear();
    brls::Logger::info("Image workers stopped");
}

std::string ImageCache::sized(const std::string& url, int width, int height)
{
    if (url.empty()) {
        return url;
    }
    std::string result = url;
    if (result.rfind("https://tmsimg.fancybits.co/", 0) == 0) {
        result.replace(0, 5, "http");
    }
    std::string fit = kFitMark + std::to_string(width) + "x" + std::to_string(height);
    if (result.find("tmsimg.fancybits.co/") == std::string::npos) {
        // Other servers send the image in its own size. The worker makes it smaller.
        return result + fit;
    }
    size_t query = result.find('?');
    if (query != std::string::npos) {
        result.erase(query);
    }
    return result + "?w=" + std::to_string(width) + "&h=" + std::to_string(height) + fit;
}

namespace {

// The rule of setServerHeaders().
std::mutex g_headerMutex;
std::string g_headerPrefix;
std::vector<std::string> g_serverHeaders;

std::vector<std::string> headersFor(const std::string& url)
{
    std::lock_guard<std::mutex> lock(g_headerMutex);
    if (!g_headerPrefix.empty() && url.rfind(g_headerPrefix, 0) == 0) {
        return g_serverHeaders;
    }
    return {};
}

}  // namespace

void ImageCache::setServerHeaders(const std::string& prefix, std::vector<std::string> headers)
{
    std::lock_guard<std::mutex> lock(g_headerMutex);
    g_headerPrefix = prefix;
    g_serverHeaders = std::move(headers);
}

void ImageCache::setPaused(bool value)
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (paused == value) {
            return;
        }
        paused = value;
    }
    if (!value) {
        wake.notify_all();
    }
}

int ImageCache::texture(const std::string& url)
{
    if (url.empty()) {
        return 0;
    }
    brls::Time now = brls::getCPUTimeUsec();
    auto it = entries.find(url);
    if (it != entries.end()) {
        it->second.lastUse = now;
        return it->second.state == State::Ready ? it->second.texture : 0;
    }

    entries[url].lastUse = now;
    {
        std::lock_guard<std::mutex> lock(mutex);
        queue.push_back(url);
        while (queue.size() > kMaxQueue) {
            // Forget the oldest request. The next texture() call for it starts it again.
            entries.erase(queue.front());
            queue.pop_front();
        }
    }
    wake.notify_one();
    return 0;
}

void* ImageCache::workerEntry(void* self)
{
    static_cast<ImageCache*>(self)->worker();
    return nullptr;
}

void ImageCache::worker()
{
    twinlead::CurlTransport transport;
    // An image is small. A slow download must not hold a network session for long.
    transport.connect_timeout_seconds = 5;
    transport.timeout_seconds = 15;
    transport.cancel = &stopping;
    // One worker removes old files from the disk cache before it starts.
    static std::atomic<bool> trimmed{false};
    if (!trimmed.exchange(true)) {
        DiskCache::instance().trim();
    }
    while (true) {
        std::string url;
        std::vector<std::string> headers;
        {
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock, [this]() { return stopping || (!queue.empty() && !paused); });
            if (stopping) {
                return;
            }
            // The newest request first: it is most probably on the screen.
            url = queue.back();
            queue.pop_back();
        }
        headers = headersFor(url);

        auto image = std::make_shared<ImagePixels>();
        int width = 0;
        int height = 0;
        std::string address = readFit(url, width, height);
        bool shrunk = false;

        // First the disk cache. A file that is too old is a fallback for a download that fails.
        std::string cached;
        bool stale = false;
        auto& disk = DiskCache::instance();
        if (disk.read(url, isGracenote(address) ? 0 : kMaxAgeOtherSeconds, cached, stale)) {
            *image = decode(cached, width, height, address, shrunk);
            if (image->rgba.empty()) {
                stale = true;
            }
        }

        if (image->rgba.empty() || stale) {
            try {
                auto response = headers.empty() ? transport.get(address)
                                                : transport.send_with_headers("GET", address, headers);
                if (response.status >= 200 && response.status < 300) {
                    ImagePixels downloaded = decode(response.body, width, height, address, shrunk);
                    if (!downloaded.rgba.empty()) {
                        // Keep the small image. A Gracenote image already has the size of the view.
                        // A file that is larger than its pixels has extra data, for example metadata
                        // of an image editor. The PNG of the pixels is smaller.
                        bool extraData = response.body.size() > downloaded.rgba.size();
                        disk.write(url, shrunk || extraData ? encodePng(downloaded) : response.body);
                        *image = std::move(downloaded);
                    }
                } else {
                    brls::Logger::warning("Image {}: HTTP status {}", address, response.status);
                }
            } catch (const std::exception& error) {
                if (stopping) {
                    return;
                }
                brls::Logger::warning("Image {}: {}", address, error.what());
            }
        }
        if (stopping) {
            return;
        }

        brls::sync([this, url, image]() {
            auto it = entries.find(url);
            if (it == entries.end()) {
                return;
            }
            int texture = 0;
            if (!image->rgba.empty()) {
                texture = nvgCreateImageRGBA(brls::Application::getNVGContext(), image->width, image->height, 0,
                                             image->rgba.data());
            }
            it->second.texture = texture;
            it->second.state = texture ? State::Ready : State::Failed;
            evict();
        });
    }
}

void ImageCache::evict()
{
    size_t ready = 0;
    for (const auto& [url, entry] : entries) {
        ready += entry.state == State::Ready ? 1 : 0;
    }
    if (ready <= kMaxTextures) {
        return;
    }

    // Delete the textures that were used least recently, but none that a view used just now.
    std::vector<std::pair<brls::Time, std::string>> candidates;
    brls::Time now = brls::getCPUTimeUsec();
    for (const auto& [url, entry] : entries) {
        if (entry.state == State::Ready && now - entry.lastUse > kKeepUnusedUs) {
            candidates.emplace_back(entry.lastUse, url);
        }
    }
    std::sort(candidates.begin(), candidates.end());
    auto* vg = brls::Application::getNVGContext();
    for (const auto& [lastUse, url] : candidates) {
        if (ready <= kMaxTextures) {
            break;
        }
        nvgDeleteImage(vg, entries[url].texture);
        entries.erase(url);
        ready--;
    }
}

RemoteImage::RemoteImage()
{
    this->setFocusable(false);
    this->registerStringXMLAttribute("fit", [this](std::string value) { this->setContain(value == "contain"); });
}

void RemoteImage::setUrl(const std::string& value) { url = value; }

void RemoteImage::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                       brls::FrameContext* ctx)
{
    int texture = ImageCache::instance().texture(url);
    if (texture && contain) {
        drawImageContain(vg, texture, x, y, width, height, getAlpha());
    } else if (texture) {
        drawImageCover(vg, texture, x, y, width, height, cornerRadius, getAlpha());
    }
    if (frameColor.a > 0 && frameWidth > 0) {
        nvgBeginPath(vg);
        nvgRect(vg, x + frameWidth / 2, y + frameWidth / 2, width - frameWidth, height - frameWidth);
        nvgStrokeColor(vg, nvgTransRGBAf(frameColor, frameColor.a * getAlpha()));
        nvgStrokeWidth(vg, frameWidth);
        nvgStroke(vg);
    }
    if (!badge.empty()) {
        nvgFontFaceId(vg, brls::Application::getFont(brls::FONT_REGULAR));
        nvgFontSize(vg, 24);
        float bounds[4];
        float textWidth = nvgTextBounds(vg, 0, 0, badge.c_str(), nullptr, bounds);
        float inset = frameWidth;
        float badgeWidth = std::max(40.0f, textWidth + 16);
        float badgeHeight = 31;
        nvgBeginPath(vg);
        nvgRect(vg, x + inset, y + height - inset - badgeHeight, badgeWidth, badgeHeight);
        nvgFillColor(vg, badgeBackground);
        nvgFill(vg);
        nvgFillColor(vg, badgeText);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgText(vg, x + inset + badgeWidth / 2, y + height - inset - badgeHeight / 2 - 0.5f, badge.c_str(), nullptr);
    }
}

void drawImageCover(NVGcontext* vg, int texture, float x, float y, float width, float height, float radius,
                    float alpha)
{
    int imageWidth = 0, imageHeight = 0;
    nvgImageSize(vg, texture, &imageWidth, &imageHeight);
    if (imageWidth <= 0 || imageHeight <= 0) {
        return;
    }
    float scale = std::max(width / imageWidth, height / imageHeight);
    float drawWidth = imageWidth * scale;
    float drawHeight = imageHeight * scale;
    float drawX = x + (width - drawWidth) / 2;
    float drawY = y + (height - drawHeight) / 2;
    NVGpaint paint = nvgImagePattern(vg, drawX, drawY, drawWidth, drawHeight, 0, texture, alpha);
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, width, height, radius);
    nvgFillPaint(vg, paint);
    nvgFill(vg);
}

void drawImageContain(NVGcontext* vg, int texture, float x, float y, float width, float height, float alpha)
{
    int imageWidth = 0, imageHeight = 0;
    nvgImageSize(vg, texture, &imageWidth, &imageHeight);
    if (imageWidth <= 0 || imageHeight <= 0) {
        return;
    }
    float scale = std::min(width / imageWidth, height / imageHeight);
    float drawWidth = imageWidth * scale;
    float drawHeight = imageHeight * scale;
    float drawX = x + (width - drawWidth) / 2;
    float drawY = y + (height - drawHeight) / 2;
    NVGpaint paint = nvgImagePattern(vg, drawX, drawY, drawWidth, drawHeight, 0, texture, alpha);
    nvgBeginPath(vg);
    nvgRect(vg, drawX, drawY, drawWidth, drawHeight);
    nvgFillPaint(vg, paint);
    nvgFill(vg);
}

}  // namespace twinlead
