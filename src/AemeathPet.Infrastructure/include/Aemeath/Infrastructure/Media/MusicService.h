#pragma once

#include "Aemeath/Services/IHttpClient.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include <thread>
#include <condition_variable>
#include <queue>

namespace Aemeath::Infrastructure::Media {

struct MusicTrack {
    std::string provider; // netease, qq, kugou, local
    std::string id;
    std::string mid;
    std::string title;
    std::string artist;
    std::string url;      // direct stream url or local path
    int durationSec { 0 };
    std::string coverUrl;
};

// Cryptographic helpers backed by Windows CNG (bcrypt).
std::string Md5Hex(const std::string& text);
std::vector<std::uint8_t> AesEcbEncryptPkcs7(const std::string& key16, const std::string& plain);
std::string EapiEncryptParams(const std::string& eapiPath, const std::string& jsonBody, std::string* outUrlSuffix = nullptr);

// Online music providers (QQ / Netease / Kugou) + MCI playback & queue manager.
class MusicService final {
public:
    explicit MusicService(std::shared_ptr<Aemeath::Services::IHttpClient> http);
    ~MusicService();

    void SetProvider(const std::string& provider); // qq / netease / kugou / local
    [[nodiscard]] std::string Provider() const;

    std::vector<MusicTrack> Search(const std::string& keyword, int limit = 20, std::string* error = nullptr);
    bool Play(const MusicTrack& track, std::string* error = nullptr);
    bool PlayUrl(const std::string& urlOrLocalPath, const std::string& title, std::string* error = nullptr);

    // Local file queue
    void SetLocalFolders(const std::vector<std::string>& folders);
    bool PlayRandomLocal(std::string* error = nullptr);

    void Enqueue(const MusicTrack& track);
    bool PlayNext();
    void TogglePause();
    void Stop();
    void NextTrack();
    void SetVolume(double percent);
    [[nodiscard]] double Volume() const;
    [[nodiscard]] bool IsPlaying() const;
    [[nodiscard]] std::string CurrentTitle() const;
    [[nodiscard]] std::string StatusLine() const;
    [[nodiscard]] std::vector<MusicTrack> Queue() const;

    // Called periodically from UI timer to auto-advance queue when track ends.
    void Tick();
    std::function<void(const std::string&)> onTrackChanged;

private:
    std::vector<MusicTrack> SearchNetease(const std::string& keyword, int limit, std::string* error);
    std::vector<MusicTrack> SearchQq(const std::string& keyword, int limit, std::string* error);
    std::vector<MusicTrack> SearchKugou(const std::string& keyword, int limit, std::string* error);
    std::string ResolvePlayableUrl(const MusicTrack& track, std::string* error);
    std::vector<std::filesystem::path> CollectLocalFiles() const;

    std::shared_ptr<Aemeath::Services::IHttpClient> http_;
    mutable std::mutex mutex_;
    std::string provider_ { "netease" };
    std::vector<MusicTrack> queue_;
    std::size_t queueIndex_ { 0 };
    std::vector<std::string> localFolders_;
    double volume_ { 70.0 };
    bool paused_ { false };
    bool active_ { false };
    std::string currentTitle_;
    std::string currentAlias_;

    // Dedicated STA playback thread owning MCI device context (avoids WinHTTP/MCI STA conflict).
    void EnsurePlayThread();
    void StopPlayThread();
    void RunOnPlayThread(std::function<void()> task, bool wait = true);
    int PlayFileOnPlayThread(const std::wstring& path, int volume10);

    std::thread playThread_;
    std::mutex playMutex_;
    std::condition_variable playCv_;
    std::queue<std::function<void()>> playTasks_;
    bool playThreadRunning_ { false };
};

} // namespace Aemeath::Infrastructure::Media
