#pragma once

#include "Aemeath/Services/IHttpClient.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace Aemeath::Application {
struct ScreenRect {
    int x { 0 };
    int y { 0 };
    int w { 1920 };
    int h { 1080 };
};

ScreenRect VirtualScreenRect();
ScreenRect PrimaryScreenRect();
ScreenRect WorkAreaForPoint(int x, int y);

// Startup shortcut / Run-key management compatible with FlyingSnowflake entry.
bool IsAutostartEnabled();
bool SetAutostartEnabled(bool enabled, std::string* error = nullptr);

// Crash dump handler (MiniDumpWriteDump).
void InstallCrashDumpHandler(const std::filesystem::path& dumpDir);
std::filesystem::path LastCrashDumpPath();

// GitHub release update checker & downloader (SHA-256 verified).
struct UpdateInfo {
    bool available { false };
    std::string latestTag;
    std::string currentVersion { "0.2.0" };
    std::string releaseUrl;
    std::string packageUrl;
    std::string sha256Url;
    std::string notes;
    std::string error;
};

class UpdateService final {
public:
    explicit UpdateService(std::shared_ptr<Aemeath::Services::IHttpClient> http, std::string currentVersion = "0.2.0");

    UpdateInfo Check(bool prereleaseChannel = false);
    bool DownloadAndVerify(const UpdateInfo& info, const std::filesystem::path& destZip, std::string* error);

    static int CompareVersions(const std::string& a, const std::string& b);
    static std::string Sha256HexFile(const std::filesystem::path& path);

private:
    std::shared_ptr<Aemeath::Services::IHttpClient> http_;
    std::string currentVersion_;
};

// Command executor for "/cmd" shell commands (cmd_center.py semantics, timeout-limited).
std::string RunShellCommand(const std::string& command, int timeoutSeconds = 20);

} // namespace Aemeath::Application
