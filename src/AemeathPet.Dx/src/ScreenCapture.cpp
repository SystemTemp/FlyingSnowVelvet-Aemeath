#include "Aemeath/Dx/ScreenCapture.h"

#include "Aemeath/Dx/ImageCodec.h"

#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstring>
#include <filesystem>
#include <fstream>

using Microsoft::WRL::ComPtr;

namespace Aemeath::Dx {
namespace {

const char kB64Chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

} // namespace

std::string Base64Encode(const std::uint8_t* data, std::size_t size) {
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    for (std::size_t i = 0; i < size; i += 3) {
        const std::uint32_t b0 = data[i];
        const std::uint32_t b1 = i + 1 < size ? data[i + 1] : 0;
        const std::uint32_t b2 = i + 2 < size ? data[i + 2] : 0;
        const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kB64Chars[(triple >> 18) & 0x3F]);
        out.push_back(kB64Chars[(triple >> 12) & 0x3F]);
        out.push_back(i + 1 < size ? kB64Chars[(triple >> 6) & 0x3F] : '=');
        out.push_back(i + 2 < size ? kB64Chars[triple & 0x3F] : '=');
    }
    return out;
}

std::vector<std::uint8_t> Base64Decode(const std::string& text) {
    int lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = -1;
    for (int i = 0; i < 64; ++i) lut[static_cast<unsigned char>(kB64Chars[i])] = i;
    std::vector<std::uint8_t> out;
    int val = 0, bits = -8;
    for (unsigned char c : text) {
        if (c == '=' || c == '\r' || c == '\n') {
            if (c == '=') break;
            continue;
        }
        if (lut[c] < 0) continue;
        val = (val << 6) | lut[c];
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<std::uint8_t>((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return out;
}

bool CaptureScreenRgba(int x, int y, int w, int h, int* outW, int* outH, std::vector<std::uint8_t>* rgba) {
    if (w <= 0 || h <= 0) {
        x = GetSystemMetrics(SM_XVIRTUALSCREEN);
        y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    }
    if (w <= 0 || h <= 0) return false;

    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    BITMAPINFO bmi {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(memDc, bmp);
    const BOOL ok = BitBlt(memDc, 0, 0, w, h, screenDc, x, y, SRCCOPY | CAPTUREBLT);
    rgba->resize(static_cast<std::size_t>(w) * h * 4);
    if (ok) {
        std::memcpy(rgba->data(), bits, rgba->size());
        for (int row = 0; row < h; ++row) {
            for (int col = 0; col < w; ++col) {
                auto* p = &(*rgba)[(static_cast<std::size_t>(row) * w + col) * 4];
                const auto r = p[0];
                p[0] = p[2]; p[2] = r;
                p[3] = 255;
            }
        }
    }
    SelectObject(memDc, old);
    DeleteObject(bmp);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);
    if (outW) *outW = w;
    if (outH) *outH = h;
    return ok != FALSE;
}

bool CaptureScreenPngBase64(int x, int y, int w, int h, std::string* pngBase64, std::string* error) {
    int cw = 0, ch = 0;
    std::vector<std::uint8_t> rgba;
    if (!CaptureScreenRgba(x, y, w, h, &cw, &ch, &rgba)) {
        if (error) *error = "屏幕捕获失败";
        return false;
    }
    wchar_t tmpPath[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpPath);
    const std::filesystem::path tmpFile =
        std::filesystem::path(tmpPath) / ("aemeath_cap_" + std::to_string(GetCurrentProcessId()) + ".png");
    if (!EncodePngFile(tmpFile, cw, ch, rgba.data())) {
        if (error) *error = "PNG 编码失败";
        return false;
    }
    std::ifstream in(tmpFile, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const auto size = in.tellg();
    in.seekg(0);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char*>(bytes.data()), size);
    in.close();
    std::error_code ec;
    std::filesystem::remove(tmpFile, ec);
    *pngBase64 = Base64Encode(bytes.data(), bytes.size());
    return true;
}

} // namespace Aemeath::Dx
