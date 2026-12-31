#pragma once

#include "flying_snow_dx.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Aemeath::Dx {

struct Color {
    std::uint8_t r { 255 };
    std::uint8_t g { 255 };
    std::uint8_t b { 255 };
    std::uint8_t a { 255 };

    static constexpr Color Rgba(int r, int g, int b, int alpha = 255) noexcept {
        return Color {
            static_cast<std::uint8_t>(r < 0 ? 0 : (r > 255 ? 255 : r)),
            static_cast<std::uint8_t>(g < 0 ? 0 : (g > 255 ? 255 : g)),
            static_cast<std::uint8_t>(b < 0 ? 0 : (b > 255 ? 255 : b)),
            static_cast<std::uint8_t>(alpha < 0 ? 0 : (alpha > 255 ? 255 : alpha)),
        };
    }

    std::uint32_t Packed() const noexcept {
        return (static_cast<std::uint32_t>(r) << 24u)
            | (static_cast<std::uint32_t>(g) << 16u)
            | (static_cast<std::uint32_t>(b) << 8u)
            | static_cast<std::uint32_t>(a);
    }

    Color WithAlpha(int a) const noexcept { Color c = *this; c.a = static_cast<std::uint8_t>(a); return c; }
};

// Layer values aligned with config/config_layer.py and lib/core/render/layers/spec.py
enum LayerValue : int {
    LayerBackground = 0,
    LayerWorldObject = 100,
    LayerPetEffectBelow = 250,
    LayerPanel = 600,
    LayerPetUi = 640,
    LayerParticle = 650,
    LayerEffect = 660,
    LayerDialog = 700,
    LayerTooltip = 800,
    LayerMainPet = 850,
    LayerSystemModal = 900,
};

class DrawCanvas final {
public:
    DrawCanvas(int width, int height);

    void Clear() noexcept;

    void Sprite(
        fsdx_handle resource,
        float x,
        float y,
        float w,
        float h,
        float alpha = 1.0f,
        bool flipped = false,
        int layer = LayerMainPet,
        int z = 0);

    void SpriteRotated(
        fsdx_handle resource,
        float cx,
        float cy,
        float w,
        float h,
        float degrees,
        float alpha = 1.0f,
        int layer = LayerParticle);

    void Rect(
        float x,
        float y,
        float w,
        float h,
        Color fill,
        Color stroke = {},
        float strokeWidth = 0.0f,
        float radius = 0.0f,
        int layer = LayerPetUi);

    void GradientRect(
        float x,
        float y,
        float w,
        float h,
        Color from,
        Color to,
        float endX,
        float endY,
        float radius = 0.0f,
        int layer = LayerPetUi);

    void Ellipse(
        float x,
        float y,
        float w,
        float h,
        Color fill,
        Color stroke = {},
        float strokeWidth = 0.0f,
        int layer = LayerParticle);

    void Line(
        float x0,
        float y0,
        float x1,
        float y1,
        Color stroke,
        float width = 1.0f,
        int layer = LayerParticle);

    // alignFlags uses FSDX bit flags: 0x2=right, 0x4=center, 0x80=v-center, 0x1000=wrap.
    void Text(
        const std::string& utf8,
        float x,
        float y,
        float w,
        float h,
        float fontSize,
        Color color,
        std::uint32_t alignFlags = 0x1000,
        bool bold = false,
        const std::string& family = {},
        int layer = LayerPetUi);

    void ClipPush(float x, float y, float w, float h, float radius = 0.0f, int layer = LayerPetUi);
    void ClipPop(int layer = LayerPetUi);
    void PushTransform(float m11, float m12, float m21, float m22, float dx, float dy, int layer = LayerPetUi);
    void PopTransform(int layer = LayerPetUi);

    [[nodiscard]] std::size_t CommandCount() const noexcept { return commands_.size(); }
    [[nodiscard]] bool Empty() const noexcept { return commands_.empty(); }
    [[nodiscard]] int Width() const noexcept { return width_; }
    [[nodiscard]] int Height() const noexcept { return height_; }

    bool Submit(fsdx_handle runtime, fsdx_handle window) const;

private:
    fsdx_draw_command MakeCommand(std::uint32_t type, int layer);
    void AddPayloadCommand(fsdx_draw_command cmd, const void* bytes, std::size_t size);
    std::uint32_t AppendBytes(const void* bytes, std::size_t size);
    std::uint32_t AppendText(const std::string& text, const std::string& family);

    int width_ { 0 };
    int height_ { 0 };
    int nextOrder_ { 0 };
    std::vector<fsdx_draw_command> commands_;
    std::vector<std::uint8_t> payload_;
};

} // namespace Aemeath::Dx
