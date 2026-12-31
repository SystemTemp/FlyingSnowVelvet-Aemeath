#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

namespace Aemeath::Core::Platform {

inline std::wstring Utf8ToWide(std::string_view utf8) {
#ifdef _WIN32
    if (utf8.empty()) return {};
    const int len = static_cast<int>(utf8.size());
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), len, nullptr, 0);
    if (size <= 0) return std::wstring(utf8.begin(), utf8.end());
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), len, out.data(), size);
    return out;
#else
    return std::wstring(utf8.begin(), utf8.end());
#endif
}

inline std::string WideToUtf8(std::wstring_view wide) {
#ifdef _WIN32
    if (wide.empty()) return {};
    const int len = static_cast<int>(wide.size());
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), len, nullptr, 0, nullptr, nullptr);
    if (size <= 0) return std::string(wide.begin(), wide.end());
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), len, out.data(), size, nullptr, nullptr);
    return out;
#else
    return std::string(wide.begin(), wide.end());
#endif
}

// Safe UTF-8 -> std::filesystem::path conversion on Windows (avoids ANSI codepage mangling).
inline std::filesystem::path Utf8Path(std::string_view utf8) {
#ifdef _WIN32
    return std::filesystem::path(Utf8ToWide(utf8));
#else
    return std::filesystem::path(utf8);
#endif
}

inline std::string PathToUtf8(const std::filesystem::path& path) {
#ifdef _WIN32
    return WideToUtf8(path.wstring());
#else
    return path.string();
#endif
}

} // namespace Aemeath::Core::Platform
