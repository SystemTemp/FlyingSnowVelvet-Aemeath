#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Aemeath::Dx {

// Captures a screen rectangle (or virtual screen when w/h == 0) into RGBA.
bool CaptureScreenRgba(int x, int y, int w, int h, int* outW, int* outH, std::vector<std::uint8_t>* rgba);
bool CaptureScreenPngBase64(int x, int y, int w, int h, std::string* pngBase64, std::string* error = nullptr);

std::string Base64Encode(const std::uint8_t* data, std::size_t size);
std::vector<std::uint8_t> Base64Decode(const std::string& text);

} // namespace Aemeath::Dx
