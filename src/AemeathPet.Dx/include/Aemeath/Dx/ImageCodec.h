#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Aemeath::Dx {

struct ImageFrame {
    int width { 0 };
    int height { 0 };
    int delayMs { 100 };
    std::vector<std::uint8_t> rgba;
};

struct DecodedImage {
    int width { 0 };
    int height { 0 };
    std::vector<ImageFrame> frames;

    bool Empty() const noexcept { return frames.empty() || width <= 0 || height <= 0; }
};

// Decodes PNG / WebP / JPEG / BMP and multi-frame GIF into 32bpp RGBA frames.
// GIF frames are composited onto a logical-screen canvas (honouring disposal methods 2 and 3)
// so partial-update GIFs never leave ghost trails.
bool DecodeImageFile(const std::filesystem::path& path, DecodedImage* out, std::string* error = nullptr);
bool DecodeImageMemory(const std::uint8_t* data, std::size_t size, DecodedImage* out, std::string* error = nullptr);

// Compresses RGBA back to PNG file (used by vision capture and screenshot export).
bool EncodePngFile(
    const std::filesystem::path& path,
    int width,
    int height,
    const std::uint8_t* rgba,
    std::string* error = nullptr);

} // namespace Aemeath::Dx
