#include "Aemeath/Dx/DxEngine.h"

#include <windows.h>

#include <algorithm>

namespace Aemeath::Dx {
namespace {

std::string PathToUtf8(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::shared_ptr<DecodedImage> LoadDecodedCached(
    const std::filesystem::path& path,
    std::map<std::string, std::shared_ptr<DecodedImage>>& cache) {
    const std::string key = PathToUtf8(path.lexically_normal());
    const auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    auto image = std::make_shared<DecodedImage>();
    if (!DecodeImageFile(path, image.get())) return nullptr;
    cache[key] = image;
    return image;
}

} // namespace

DxWindow::~DxWindow() {
    if (handle_ != 0 && runtime_ != 0) {
        fsdx_destroy_window(runtime_, handle_);
    }
}

bool DxWindow::Show(bool visible) {
    if (fsdx_show_window(runtime_, handle_, visible ? 1u : 0u) != FSDX_STATUS_OK) return false;
    visible_ = visible;
    return true;
}

void DxWindow::SetGeometry(int x, int y, int width, int height) {
    const int w = width > 0 ? width : width_;
    const int h = height > 0 ? height : height_;
    if (fsdx_set_window_geometry(runtime_, handle_, x, y, static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)) == FSDX_STATUS_OK) {
        width_ = w;
        height_ = h;
    }
}

std::pair<int, int> DxWindow::Position() const {
    fsdx_window_state state {};
    if (fsdx_get_window_state(runtime_, handle_, &state) == FSDX_STATUS_OK) {
        return { state.x, state.y };
    }
    return { 0, 0 };
}

bool DxWindow::SetClickThrough(bool enabled) {
    if (fsdx_set_window_clickthrough(runtime_, handle_, enabled ? 1u : 0u) != FSDX_STATUS_OK) return false;
    clickThrough_ = enabled;
    return true;
}

bool DxWindow::SetTopMost(bool topMost) {
    HWND hwnd = reinterpret_cast<HWND>(hwnd_);
    if (!hwnd) return false;
    const BOOL ok = SetWindowPos(
        hwnd, topMost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (ok) topMost_ = topMost;
    return ok != FALSE;
}

bool DxWindow::Capture(bool capture) {
    return fsdx_set_window_capture(runtime_, handle_, capture ? 1u : 0u) == FSDX_STATUS_OK;
}

bool DxWindow::Activate() {
    return fsdx_activate_window(runtime_, handle_) == FSDX_STATUS_OK;
}

void DxWindow::SetImePosition(int x, int y) {
    fsdx_set_window_ime_position(runtime_, handle_, x, y);
}

void DxWindow::RequestRepaint() {
    fsdx_request_window_repaint(runtime_, handle_);
}

bool DxWindow::Render(const DrawCanvas& canvas) {
    return canvas.Submit(runtime_, handle_);
}

DxEngine::~DxEngine() {
    Shutdown();
}

bool DxEngine::Initialize(int defaultWidth, int defaultHeight, bool warp) {
    if (runtime_ != 0) return true;
    fsdx_runtime_desc desc {};
    desc.abi_version = FSDX_ABI_VERSION;
    desc.struct_size = sizeof(desc);
    desc.width = static_cast<std::uint32_t>(defaultWidth);
    desc.height = static_cast<std::uint32_t>(defaultHeight);
    desc.flags = warp ? FSDX_RUNTIME_FLAG_WARP : 0u;
    if (fsdx_create_runtime(&desc, &runtime_) != FSDX_STATUS_OK) {
        runtime_ = 0;
        return false;
    }
    return true;
}

void DxEngine::Shutdown() {
    windows_.clear();
    resourceCache_.clear();
    decodedCache_.clear();
    if (runtime_ != 0) {
        fsdx_destroy_runtime(runtime_);
        runtime_ = 0;
    }
}

void DxEngine::TouchSequence(DxWindow* window) {
    window->seq_ = nextSeq_++;
}

std::shared_ptr<DxWindow> DxEngine::CreateDxWindow(const DxWindowDesc& desc) {
    if (runtime_ == 0 || desc.width <= 0 || desc.height <= 0) return nullptr;
    fsdx_window_desc nativeDesc {};
    nativeDesc.abi_version = FSDX_ABI_VERSION;
    nativeDesc.struct_size = sizeof(nativeDesc);
    nativeDesc.x = desc.x;
    nativeDesc.y = desc.y;
    nativeDesc.width = static_cast<std::uint32_t>(desc.width);
    nativeDesc.height = static_cast<std::uint32_t>(desc.height);
    if (desc.topMost) nativeDesc.flags |= FSDX_WINDOW_FLAG_TOPMOST;
    if (desc.toolWindow) nativeDesc.flags |= FSDX_WINDOW_FLAG_TOOL;
    if (desc.noActivate) nativeDesc.flags |= FSDX_WINDOW_FLAG_NO_ACTIVATE;
    if (desc.clickThrough) nativeDesc.flags |= FSDX_WINDOW_FLAG_CLICKTHROUGH;

    fsdx_handle handle = 0;
    if (fsdx_create_window(runtime_, &nativeDesc, &handle) != FSDX_STATUS_OK) {
        return nullptr;
    }
    auto window = std::shared_ptr<DxWindow>(new DxWindow());
    window->runtime_ = runtime_;
    window->handle_ = handle;
    window->name_ = desc.name;
    window->width_ = desc.width;
    window->height_ = desc.height;
    window->layer_ = desc.layer;
    window->z_ = desc.z;
    window->clickThrough_ = desc.clickThrough;
    window->topMost_ = desc.topMost;
    window->noActivate_ = desc.noActivate;
    TouchSequence(window.get());

    fsdx_window_state state {};
    if (fsdx_get_window_state(runtime_, handle, &state) == FSDX_STATUS_OK) {
        window->hwnd_ = static_cast<std::uintptr_t>(state.native_handle);
    }
    fsdx_show_window(runtime_, handle, 1u);
    window->visible_ = true;
    windows_.push_back(window);
    EnforceZOrder();
    return window;
}

void DxEngine::DestroyWindow(const std::shared_ptr<DxWindow>& window) {
    if (!window) return;
    windows_.erase(std::remove(windows_.begin(), windows_.end(), window), windows_.end());
    if (window->handle_ != 0) {
        fsdx_destroy_window(runtime_, window->handle_);
        window->handle_ = 0;
    }
}

void DxEngine::BringToFront(const std::shared_ptr<DxWindow>& window) {
    if (!window) return;
    TouchSequence(window.get());
    EnforceZOrder();
}

bool DxEngine::RegisterFont(const std::filesystem::path& path) {
    if (runtime_ == 0) return false;
    const std::string utf8 = PathToUtf8(path);
    return fsdx_register_font_file(
               runtime_, reinterpret_cast<const std::uint8_t*>(utf8.data()),
               static_cast<std::uint64_t>(utf8.size()))
        == FSDX_STATUS_OK;
}

std::optional<fsdx_handle> DxEngine::ResourceFromRgba(int width, int height, const std::uint8_t* rgba) {
    if (runtime_ == 0 || rgba == nullptr || width <= 0 || height <= 0) return std::nullopt;
    fsdx_resource_desc desc {};
    desc.abi_version = FSDX_ABI_VERSION;
    desc.struct_size = sizeof(desc);
    desc.width = static_cast<std::uint32_t>(width);
    desc.height = static_cast<std::uint32_t>(height);
    desc.rgba_pixels = rgba;
    desc.rgba_size = static_cast<std::uint64_t>(width) * height * 4;
    fsdx_handle out = 0;
    if (fsdx_register_resource(runtime_, &desc, &out) != FSDX_STATUS_OK) return std::nullopt;
    return out;
}

std::optional<fsdx_handle> DxEngine::ResourceFromImage(const DecodedImage& image, std::size_t frameIndex) {
    if (image.Empty()) return std::nullopt;
    const std::size_t index = frameIndex % image.frames.size();
    return ResourceFromRgba(image.frames[index].width, image.frames[index].height, image.frames[index].rgba.data());
}

std::optional<fsdx_handle> DxEngine::ResourceFromFile(const std::filesystem::path& path, std::size_t frameIndex) {
    const std::string key = PathToUtf8(path.lexically_normal());
    const auto keyPair = std::make_pair(key, frameIndex);
    const auto cached = resourceCache_.find(keyPair);
    if (cached != resourceCache_.end()) return cached->second;
    auto image = LoadDecodedCached(path, decodedCache_);
    if (!image || image->Empty()) {
        resourceCache_[keyPair] = std::nullopt;
        return std::nullopt;
    }
    const auto handle = ResourceFromImage(*image, frameIndex);
    resourceCache_[keyPair] = handle;
    return handle;
}

std::size_t DxEngine::DecodedFrameCount(const std::filesystem::path& path) {
    auto image = LoadDecodedCached(path, decodedCache_);
    return image ? image->frames.size() : 0;
}

std::pair<int, int> DxEngine::ImageSize(const std::filesystem::path& path) {
    auto image = LoadDecodedCached(path, decodedCache_);
    return image ? std::make_pair(image->width, image->height) : std::make_pair(0, 0);
}

int DxEngine::FrameDelayMs(const std::filesystem::path& path, std::size_t frameIndex) {
    auto image = LoadDecodedCached(path, decodedCache_);
    if (!image || image->frames.empty()) return 100;
    return image->frames[frameIndex % image->frames.size()].delayMs;
}

void DxEngine::PumpEvents(const std::function<void(const fsdx_event&)>& callback) {
    if (runtime_ == 0) return;
    fsdx_event events[128];
    std::uint32_t written = 0;
    std::uint32_t pending = 0;
    int guard = 0;
    do {
        written = 0;
        pending = 0;
        if (fsdx_poll_events(runtime_, events, 128, &written, &pending) != FSDX_STATUS_OK) break;
        for (std::uint32_t i = 0; i < written; ++i) {
            if (callback) callback(events[i]);
        }
    } while (pending > 0 && ++guard < 64);
}

void DxEngine::EnforceZOrder() {
    // Topmost band and normal band are stacked independently; within each band, order by (layer, z, seq).
    for (bool topBand : { false, true }) {
        std::vector<std::shared_ptr<DxWindow>> band;
        for (const auto& w : windows_) {
            if (w && w->handle_ != 0 && w->visible_ && w->topMost_ == topBand) band.push_back(w);
        }
        if (band.empty()) continue;
        std::sort(band.begin(), band.end(), [](const auto& a, const auto& b) {
            if (a->layer_ != b->layer_) return a->layer_ < b->layer_;
            if (a->z_ != b->z_) return a->z_ < b->z_;
            return a->seq_ < b->seq_;
        });
        // Place the top of this band at the band's front, then stack each lower window after it.
        // Iterating bottom-to-top with HWND_TOP puts highest priority at the very top of its band.
        for (auto it = band.rbegin(); it != band.rend(); ++it) {
            const auto target = topBand ? -1LL : static_cast<std::int64_t>(reinterpret_cast<std::intptr_t>(HWND_TOP));
            fsdx_stack_window(runtime_, (*it)->handle_, target);
        }
    }
}

std::string DxEngine::LastError() {
    const char* err = fsdx_get_last_error();
    return err ? std::string(err) : std::string{};
}

} // namespace Aemeath::Dx
