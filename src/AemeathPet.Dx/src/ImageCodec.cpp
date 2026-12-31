#include "Aemeath/Dx/ImageCodec.h"

#include <wincodec.h>
#include <cstdio>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace Aemeath::Dx {
namespace {

thread_local ComPtr<IWICImagingFactory> g_factory;

ComPtr<IWICImagingFactory> Factory() {
    if (!g_factory) {
        HRESULT hr = CoCreateInstance(
            CLSID_WICImagingFactory2, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(g_factory.GetAddressOf()));
        if (FAILED(hr)) {
            hr = CoCreateInstance(
                CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(g_factory.GetAddressOf()));
        }
    }
    return g_factory;
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

bool ReadFrameRgba(IWICBitmapFrameDecode* frame, UINT width, UINT height, std::vector<std::uint8_t>* out) {
    ComPtr<IWICBitmapSource> source;
    HRESULT hr = WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame, &source);
    if (FAILED(hr)) return false;
    out->assign(static_cast<std::size_t>(width) * height * 4, 0);
    hr = source->CopyPixels(nullptr, width * 4, static_cast<UINT>(out->size()), out->data());
    return SUCCEEDED(hr);
}

void CompositeOver(
    const std::vector<std::uint8_t>& src, int sw, int sh, int ox, int oy,
    std::vector<std::uint8_t>* dst, int dw, int dh) {
    for (int y = 0; y < sh; ++y) {
        const int dy = y + oy;
        if (dy < 0 || dy >= dh) continue;
        for (int x = 0; x < sw; ++x) {
            const int dx = x + ox;
            if (dx < 0 || dx >= dw) continue;
            const auto* s = &src[(static_cast<std::size_t>(y) * sw + x) * 4];
            auto* d = &(*dst)[(static_cast<std::size_t>(dy) * dw + dx) * 4];
            const unsigned sa = s[3];
            if (sa == 255) {
                d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = 255;
            } else if (sa > 0) {
                const unsigned da = d[3];
                const unsigned oa = sa + (da * (255 - sa) + 127) / 255;
                if (oa == 0) { d[0] = d[1] = d[2] = d[3] = 0; continue; }
                d[0] = static_cast<std::uint8_t>((s[0] * sa + d[0] * da * (255 - sa) / 255) / oa);
                d[1] = static_cast<std::uint8_t>((s[1] * sa + d[1] * da * (255 - sa) / 255) / oa);
                d[2] = static_cast<std::uint8_t>((s[2] * sa + d[2] * da * (255 - sa) / 255) / oa);
                d[3] = static_cast<std::uint8_t>(oa);
            }
        }
    }
}

bool DecodeDecoder(IWICBitmapDecoder* decoder, DecodedImage* out, std::string* error) {
    UINT count = 0;
    if (FAILED(decoder->GetFrameCount(&count)) || count == 0) {
        if (error) *error = "WIC decoder reports zero frames";
        return false;
    }
    UINT logicalW = 0, logicalH = 0;
    // IWICBitmapDecoder does not expose GetSize directly; query frame 0.
    {
        ComPtr<IWICBitmapFrameDecode> f0;
        if (SUCCEEDED(decoder->GetFrame(0, &f0)) && f0) {
            f0->GetSize(&logicalW, &logicalH);
        }
    }
    if (logicalW == 0 || logicalH == 0) {
        if (error) *error = "Unable to read image dimensions";
        return false;
    }

    // Guard against pathological memory use (max 8192x8192, max 600 frames).
    if (logicalW > 8192 || logicalH > 8192 || count > 600) {
        if (error) *error = "Image dimensions or frame count exceeds safety limit";
        return false;
    }

    out->width = static_cast<int>(logicalW);
    out->height = static_cast<int>(logicalH);
    out->frames.clear();
    out->frames.reserve(count);

    std::vector<std::uint8_t> canvas(static_cast<std::size_t>(logicalW) * logicalH * 4, 0);
    std::vector<std::uint8_t> restoreBuffer;
    int prevLeft = 0, prevTop = 0, prevRight = 0, prevBottom = 0;
    std::uint8_t prevDisposal = 0;

    for (UINT i = 0; i < count; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(i, &frame))) continue;

        // Apply disposal of the previous frame before drawing this one.
        if (i > 0 && prevDisposal == 2) {
            for (int y = prevTop; y < prevBottom; ++y) {
                if (y < 0 || y >= static_cast<int>(logicalH)) continue;
                for (int x = prevLeft; x < prevRight; ++x) {
                    if (x < 0 || x >= static_cast<int>(logicalW)) continue;
                    auto* p = &canvas[(static_cast<std::size_t>(y) * logicalW + x) * 4];
                    p[0] = p[1] = p[2] = p[3] = 0;
                }
            }
        } else if (i > 0 && prevDisposal == 3 && !restoreBuffer.empty()) {
            canvas = restoreBuffer;
        }

        UINT fw = 0, fh = 0;
        if (FAILED(frame->GetSize(&fw, &fh)) || fw == 0 || fh == 0) continue;
        int ox = 0, oy = 0;
        UINT delay = 100;
        std::uint8_t disposal = 0;

        // Metadata: frame delay, position, disposal (gif-only metadata blocks).
        ComPtr<IWICMetadataQueryReader> reader;
        if (SUCCEEDED(frame->GetMetadataQueryReader(&reader)) && reader) {
            PROPVARIANT v;
            PropVariantInit(&v);
            if (SUCCEEDED(reader->GetMetadataByName(L"/grctlext/Delay", &v)) && v.vt == VT_UI2) {
                delay = static_cast<UINT>(v.uiVal) * 10;
            }
            PropVariantClear(&v);
            if (SUCCEEDED(reader->GetMetadataByName(L"/imgdesc/Left", &v)) && (v.vt == VT_UI2 || v.vt == VT_I2 || v.vt == VT_UI4)) {
                ox = static_cast<int>(v.vt == VT_UI4 ? v.ulVal : v.uiVal);
            }
            PropVariantClear(&v);
            if (SUCCEEDED(reader->GetMetadataByName(L"/imgdesc/Top", &v)) && (v.vt == VT_UI2 || v.vt == VT_I2 || v.vt == VT_UI4)) {
                oy = static_cast<int>(v.vt == VT_UI4 ? v.ulVal : v.uiVal);
            }
            PropVariantClear(&v);
            if (SUCCEEDED(reader->GetMetadataByName(L"/grctlext/Disposal", &v)) && (v.vt == VT_UI1 || v.vt == VT_UI4)) {
                disposal = static_cast<std::uint8_t>(v.bVal);
            }
            PropVariantClear(&v);
        }

        std::vector<std::uint8_t> raw;
        if (!ReadFrameRgba(frame.Get(), fw, fh, &raw)) continue;

        if (disposal == 3) restoreBuffer = canvas;
        CompositeOver(raw, static_cast<int>(fw), static_cast<int>(fh), ox, oy, &canvas, out->width, out->height);

        ImageFrame f;
        f.width = out->width;
        f.height = out->height;
        f.delayMs = delay > 0 ? static_cast<int>(delay) : 100;
        f.rgba = canvas;
        out->frames.push_back(std::move(f));

        prevLeft = ox;
        prevTop = oy;
        prevRight = ox + static_cast<int>(fw);
        prevBottom = oy + static_cast<int>(fh);
        prevDisposal = disposal;
    }
    return !out->frames.empty();
}

} // namespace

bool DecodeImageMemory(const std::uint8_t* data, std::size_t size, DecodedImage* out, std::string* error) {
    if (data == nullptr || size == 0 || out == nullptr) {
        if (error) *error = "Empty image data";
        return false;
    }
    auto factory = Factory();
    if (!factory) {
        if (error) *error = "WIC factory unavailable (CoInitializeEx missing?)";
        return false;
    }
    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return false;
    hr = stream->InitializeFromMemory(const_cast<WICInProcPointer>(data), static_cast<DWORD>(size));
    if (FAILED(hr)) {
        if (error) *error = "WIC stream initialization failed";
        return false;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) {
        if (error) *error = "Unsupported image format (WIC decoder not found)";
        return false;
    }
    return DecodeDecoder(decoder.Get(), out, error);
}

bool DecodeImageFile(const std::filesystem::path& path, DecodedImage* out, std::string* error) {
    auto factory = Factory();
    if (!factory) {
        if (error) *error = "WIC factory unavailable";
        return false;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    const HRESULT hr = factory->CreateDecoderFromFilename(
        path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) {
        if (error) {
            char buf[64];
            snprintf(buf, sizeof(buf), "0x%08lx", static_cast<unsigned long>(hr));
            *error = std::string("Cannot decode image file (") + buf + "): " + path.string();
        }
        return false;
    }
    return DecodeDecoder(decoder.Get(), out, error);
}

bool EncodePngFile(
    const std::filesystem::path& path,
    int width,
    int height,
    const std::uint8_t* rgba,
    std::string* error) {
    if (width <= 0 || height <= 0 || rgba == nullptr) return false;
    auto factory = Factory();
    if (!factory) return false;
    ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) {
        if (error) *error = "Cannot open PNG output file";
        return false;
    }
    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr))) return false;
    if (FAILED(frame->Initialize(nullptr))) return false;
    frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height));
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppRGBA;
    frame->SetPixelFormat(&fmt);
    const HRESULT hr = frame->WritePixels(
        static_cast<UINT>(height), static_cast<UINT>(width * 4),
        static_cast<UINT>(width * height * 4), const_cast<BYTE*>(rgba));
    frame->Commit();
    encoder->Commit();
    return SUCCEEDED(hr);
}

} // namespace Aemeath::Dx
