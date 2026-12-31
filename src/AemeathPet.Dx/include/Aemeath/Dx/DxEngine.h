#pragma once

#include "Aemeath/Dx/DrawCanvas.h"
#include "Aemeath/Dx/ImageCodec.h"
#include "flying_snow_dx.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Aemeath::Dx {

struct DxWindowDesc {
    std::string name;
    int x { 0 };
    int y { 0 };
    int width { 150 };
    int height { 150 };
    bool topMost { true };
    bool toolWindow { true };
    bool noActivate { true };
    bool clickThrough { false };
    int layer { LayerMainPet };
    int z { 0 };
};

class DxWindow final {
public:
    ~DxWindow();

    DxWindow(const DxWindow&) = delete;
    DxWindow& operator=(const DxWindow&) = delete;

    [[nodiscard]] fsdx_handle Handle() const noexcept { return handle_; }
    [[nodiscard]] std::uintptr_t Hwnd() const noexcept { return hwnd_; }
    [[nodiscard]] bool Visible() const noexcept { return visible_; }
    [[nodiscard]] bool ClickThrough() const noexcept { return clickThrough_; }
    [[nodiscard]] bool NoActivate() const noexcept { return noActivate_; }
    [[nodiscard]] bool TopMost() const noexcept { return topMost_; }
    [[nodiscard]] int Layer() const noexcept { return layer_; }
    int Z() const noexcept { return z_; }
    void SetLayerZ(int layer, int z) { layer_ = layer; z_ = z; }
    [[nodiscard]] std::uint64_t Seq() const noexcept { return seq_; }
    [[nodiscard]] std::string Name() const noexcept { return name_; }
    [[nodiscard]] int Width() const noexcept { return width_; }
    [[nodiscard]] int Height() const noexcept { return height_; }

    bool Show(bool visible = true);
    void SetGeometry(int x, int y, int width = -1, int height = -1);
    std::pair<int, int> Position() const;
    bool SetClickThrough(bool enabled);
    bool SetTopMost(bool topMost);
    bool Capture(bool capture);
    bool Activate();
    void SetImePosition(int x, int y);
    void RequestRepaint();
    bool Render(const DrawCanvas& canvas);

private:
    friend class DxEngine;
    DxWindow() = default;

    fsdx_handle runtime_ { 0 };
    fsdx_handle handle_ { 0 };
    std::uintptr_t hwnd_ { 0 };
    std::string name_;
    int width_ { 0 };
    int height_ { 0 };
    int layer_ { 0 };
    int z_ { 0 };
    std::uint64_t seq_ { 0 };
    bool visible_ { false };
    bool clickThrough_ { false };
    bool topMost_ { true };
    bool noActivate_ { true };
};

class DxEngine final {
public:
    DxEngine() = default;
    ~DxEngine();

    DxEngine(const DxEngine&) = delete;
    DxEngine& operator=(const DxEngine&) = delete;

    bool Initialize(int defaultWidth = 256, int defaultHeight = 256, bool warp = false);
    void Shutdown();

    [[nodiscard]] fsdx_handle Runtime() const noexcept { return runtime_; }
    [[nodiscard]] bool IsReady() const noexcept { return runtime_ != 0; }

    std::shared_ptr<DxWindow> CreateDxWindow(const DxWindowDesc& desc);
    void DestroyWindow(const std::shared_ptr<DxWindow>& window);
    void BringToFront(const std::shared_ptr<DxWindow>& window);

    bool RegisterFont(const std::filesystem::path& path);

    std::optional<fsdx_handle> ResourceFromFile(const std::filesystem::path& path, std::size_t frameIndex = 0);
    std::optional<fsdx_handle> ResourceFromImage(const DecodedImage& image, std::size_t frameIndex = 0);
    std::optional<fsdx_handle> ResourceFromRgba(int width, int height, const std::uint8_t* rgba);

    [[nodiscard]] std::size_t DecodedFrameCount(const std::filesystem::path& path);
    [[nodiscard]] std::pair<int, int> ImageSize(const std::filesystem::path& path);
    [[nodiscard]] int FrameDelayMs(const std::filesystem::path& path, std::size_t frameIndex);

    void PumpEvents(const std::function<void(const fsdx_event&)>& callback);
    void EnforceZOrder();

    [[nodiscard]] std::vector<std::shared_ptr<DxWindow>> Windows() const { return windows_; }
    [[nodiscard]] static std::string LastError();

private:
    void TouchSequence(DxWindow* window);

    fsdx_handle runtime_ { 0 };
    std::vector<std::shared_ptr<DxWindow>> windows_;
    std::uint64_t nextSeq_ { 1 };
    std::map<std::pair<std::string, std::size_t>, std::optional<fsdx_handle>> resourceCache_;
    std::map<std::string, std::shared_ptr<DecodedImage>> decodedCache_;
};

} // namespace Aemeath::Dx
