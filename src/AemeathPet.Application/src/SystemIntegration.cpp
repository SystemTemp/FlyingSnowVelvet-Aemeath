#include "Aemeath/Application/SystemIntegration.h"

#include "Aemeath/Core/Logging/Logger.h"
#include "Aemeath/Core/Platform/Utf8.h"
#include "Aemeath/Infrastructure/Json/SimpleJson.h"

#include <windows.h>
#include <bcrypt.h>
#include <dbghelp.h>
#include <shlobj.h>

#include <fstream>
#include <sstream>
#include <vector>

namespace Aemeath::Application {
namespace J = Aemeath::Infrastructure::Json;
using Aemeath::Core::Network::HttpMethod;
using Aemeath::Core::Network::HttpRequest;

namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"FlyingSnowVelvetCpp";
constexpr wchar_t kLegacyRunValue[] = L"FlyingSnowflake";

std::filesystem::path StartupShortcutPath() {
    PWSTR path = nullptr;
    if (SHGetKnownFolderPath(FOLDERID_Startup, KF_FLAG_DEFAULT, nullptr, &path) == S_OK && path) {
        std::filesystem::path p(path);
        CoTaskMemFree(path);
        return p / L"AemeathPetCpp.lnk";
    }
    return {};
}

LONG ReadRunValue(const wchar_t* name, std::wstring* out) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return ERROR_FILE_NOT_FOUND;
    wchar_t buf[MAX_PATH * 2]{};
    DWORD cb = sizeof(buf);
    DWORD type = 0;
    const LONG r = RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &cb);
    if (r == ERROR_SUCCESS && out) *out = buf;
    RegCloseKey(hKey);
    return r;
}

LONG WriteRunValue(const wchar_t* name, const std::wstring& value) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return ERROR_ACCESS_DENIED;
    }
    LONG r = ERROR_SUCCESS;
    if (!value.empty()) {
        r = RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                           static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    } else {
        r = RegDeleteValueW(hKey, name);
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return r;
}

std::filesystem::path g_dumpDir;

LONG WINAPI UnhandledExceptionFilterTop(EXCEPTION_POINTERS* info) {
    if (!g_dumpDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(g_dumpDir, ec);
        const auto dump = g_dumpDir / ("crash_" + std::to_string(GetTickCount64()) + ".dmp");
        HANDLE hFile = CreateFileW(dump.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile != INVALID_HANDLE_VALUE) {
            MINIDUMP_EXCEPTION_INFORMATION mei { GetCurrentThreadId(), info, FALSE };
            MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hFile, MiniDumpNormal, &mei, nullptr, nullptr);
            CloseHandle(hFile);
        }
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

std::vector<int> VersionParts(std::string s) {
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s = s.substr(1);
    std::vector<int> parts;
    std::istringstream in(s);
    std::string seg;
    while (std::getline(in, seg, '.')) {
        int n = 0;
        for (char c : seg) { if (c >= '0' && c <= '9') n = n * 10 + (c - '0'); }
        parts.push_back(n);
    }
    while (parts.size() < 4) parts.push_back(0);
    return parts;
}

} // namespace

ScreenRect VirtualScreenRect() {
    return { GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
             GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN) };
}

ScreenRect PrimaryScreenRect() {
    return { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
}

ScreenRect WorkAreaForPoint(int x, int y) {
    POINT pt { x, y };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info {};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(mon, &info)) {
        return { info.rcWork.left, info.rcWork.top, info.rcWork.right - info.rcWork.left, info.rcWork.bottom - info.rcWork.top };
    }
    return PrimaryScreenRect();
}

bool IsAutostartEnabled() {
    std::wstring v;
    if (ReadRunValue(kRunValue, &v) == ERROR_SUCCESS && !v.empty()) return true;
    if (ReadRunValue(kLegacyRunValue, &v) == ERROR_SUCCESS && !v.empty()) return true;
    const auto lnk = StartupShortcutPath();
    return !lnk.empty() && std::filesystem::exists(lnk);
}

bool SetAutostartEnabled(bool enabled, std::string* error) {
    if (enabled) {
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const std::wstring val = L"\"" + std::wstring(exe) + L"\" --autostart";
        if (WriteRunValue(kRunValue, val) != ERROR_SUCCESS) {
            if (error) *error = "写入开机启动项失败";
            return false;
        }
        // Remove legacy value to avoid duplicate startup.
        WriteRunValue(kLegacyRunValue, L"");
        return true;
    }
    const bool a = WriteRunValue(kRunValue, L"") == ERROR_SUCCESS;
    const bool b = WriteRunValue(kLegacyRunValue, L"") == ERROR_SUCCESS;
    const auto lnk = StartupShortcutPath();
    std::error_code ec;
    std::filesystem::remove(lnk, ec);
    return a || b;
}

void InstallCrashDumpHandler(const std::filesystem::path& dumpDir) {
    g_dumpDir = dumpDir;
    SetUnhandledExceptionFilter(UnhandledExceptionFilterTop);
}

std::filesystem::path LastCrashDumpPath() { return g_dumpDir; }

UpdateService::UpdateService(std::shared_ptr<Aemeath::Services::IHttpClient> http, std::string currentVersion)
    : http_(std::move(http)), currentVersion_(std::move(currentVersion)) {}

int UpdateService::CompareVersions(const std::string& a, const std::string& b) {
    const auto pa = VersionParts(a);
    const auto pb = VersionParts(b);
    for (std::size_t i = 0; i < pa.size(); ++i) {
        if (pa[i] != pb[i]) return pa[i] < pb[i] ? -1 : 1;
    }
    return 0;
}

std::string UpdateService::Sha256HexFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
    BCRYPT_HASH_HANDLE hHash = nullptr;
    std::string out;
    if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) >= 0) {
        char buf[65536];
        while (in) {
            in.read(buf, sizeof(buf));
            const auto n = in.gcount();
            if (n > 0) BCryptHashData(hHash, reinterpret_cast<PUCHAR>(buf), static_cast<ULONG>(n), 0);
        }
        UCHAR hash[32]{};
        BCryptFinishHash(hHash, hash, 32, 0);
        BCryptDestroyHash(hHash);
        static const char hex[] = "0123456789abcdef";
        for (UCHAR b : hash) { out.push_back(hex[b >> 4]); out.push_back(hex[b & 0xF]); }
    }
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return out;
}

UpdateInfo UpdateService::Check(bool prereleaseChannel) {
    UpdateInfo info;
    info.currentVersion = currentVersion_;
    if (!http_) {
        info.error = "无网络客户端";
        return info;
    }
    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = prereleaseChannel
        ? "https://api.github.com/repos/MARK42IRPC/FlyingSnowVelvet-Aemeath/releases?per_page=5"
        : "https://api.github.com/repos/MARK42IRPC/FlyingSnowVelvet-Aemeath/releases/latest";
    req.timeoutSeconds = 12;
    req.headers["User-Agent"] = "FlyingSnowVelvet-Cpp-Updater";
    req.headers["Accept"] = "application/vnd.github+json";
    const auto resp = http_->SendAsync(req).get();
    if (!resp.IsSuccess()) {
        info.error = "检查更新失败：HTTP " + std::to_string(resp.statusCode) + (resp.error.empty() ? "" : (" " + resp.error));
        return info;
    }
    try {
        J::Value rel;
        if (prereleaseChannel) {
            const auto arr = J::Parse(resp.BodyText());
            if (arr.IsArray() && !arr.AsArray().empty()) rel = arr.AsArray().front();
        } else {
            rel = J::Parse(resp.BodyText());
        }
        info.latestTag = J::String(rel, "tag_name");
        info.releaseUrl = J::String(rel, "html_url");
        info.notes = J::String(rel, "body");
        if (info.latestTag.empty()) {
            info.error = "未找到发行版本信息";
            return info;
        }
        if (const auto* assets = rel.Find("assets"); assets && assets->IsArray()) {
            for (const auto& a : assets->AsArray()) {
                const auto name = J::String(a, "name");
                const auto url = J::String(a, "browser_download_url");
                if (name.ends_with(".zip") && info.packageUrl.empty()) info.packageUrl = url;
                if (name.find("sha256") != std::string::npos || name.ends_with(".sha256")) info.sha256Url = url;
            }
        }
        info.available = CompareVersions(info.latestTag, currentVersion_) > 0;
    } catch (const std::exception& ex) {
        info.error = std::string("解析发行版信息失败：") + ex.what();
    }
    return info;
}

bool UpdateService::DownloadAndVerify(const UpdateInfo& info, const std::filesystem::path& destZip, std::string* error) {
    if (!info.available || info.packageUrl.empty()) {
        if (error) *error = "没有可下载的更新包";
        return false;
    }
    HttpRequest req;
    req.method = HttpMethod::Get;
    req.url = info.packageUrl;
    req.timeoutSeconds = 120;
    req.headers["User-Agent"] = "FlyingSnowVelvet-Cpp-Updater";
    const auto resp = http_->SendAsync(req).get();
    if (!resp.IsSuccess()) {
        if (error) *error = "下载更新包失败：HTTP " + std::to_string(resp.statusCode);
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(destZip.parent_path(), ec);
    {
        std::ofstream out(destZip, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(resp.body.data()), static_cast<std::streamsize>(resp.body.size()));
    }
    if (!info.sha256Url.empty()) {
        HttpRequest sreq = req;
        sreq.url = info.sha256Url;
        const auto sr = http_->SendAsync(sreq).get();
        if (sr.IsSuccess()) {
            std::string expected = sr.BodyText();
            const auto first = expected.find_first_of("0123456789abcdefABCDEF");
            if (first != std::string::npos) expected = expected.substr(first, 64);
            const auto actual = Sha256HexFile(destZip);
            if (expected.size() == 64 && actual != expected) {
                std::filesystem::remove(destZip, ec);
                if (error) *error = "SHA-256 校验不通过，已删除更新包";
                return false;
            }
        }
    }
    return true;
}

std::string RunShellCommand(const std::string& command, int timeoutSeconds) {
    if (command.empty()) return "命令执行完成";
    SECURITY_ATTRIBUTES sa { sizeof(sa), nullptr, TRUE };
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return "错误: 无法创建管道";
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.wShowWindow = SW_HIDE;

    const std::wstring cmdline = L"cmd.exe /c " + Aemeath::Core::Platform::Utf8ToWide(command);
    std::vector<wchar_t> mutableCmd(cmdline.begin(), cmdline.end());
    mutableCmd.push_back(L'\0');
    PROCESS_INFORMATION pi {};

    std::string result;
    if (CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(writePipe);
        writePipe = nullptr;
        const DWORD wait = WaitForSingleObject(pi.hProcess, static_cast<DWORD>(std::max(1, timeoutSeconds)) * 1000);
        if (wait == WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess, 1);
            result = "命令超时（" + std::to_string(timeoutSeconds) + "s）";
        } else {
            char buf[2048];
            DWORD read = 0;
            while (ReadFile(readPipe, buf, sizeof(buf), &read, nullptr) && read > 0) {
                result.append(buf, read);
                if (result.size() > 65536) break;
            }
            if (result.empty()) result = "命令执行完成";
        }
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    } else {
        result = "错误: 无法启动命令";
    }
    if (readPipe) CloseHandle(readPipe);
    if (writePipe) CloseHandle(writePipe);
    // Decode OEM/GBK output if not valid UTF-8.
    int n = MultiByteToWideChar(CP_ACP, 0, result.data(), static_cast<int>(result.size()), nullptr, 0);
    if (n <= 0) return result;
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_ACP, 0, result.data(), static_cast<int>(result.size()), w.data(), n);
    return Aemeath::Core::Platform::WideToUtf8(w);
}

} // namespace Aemeath::Application
