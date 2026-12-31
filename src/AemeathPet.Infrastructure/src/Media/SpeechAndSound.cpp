#include "Aemeath/Infrastructure/Media/SpeechAndSound.h"

#include "Aemeath/Core/Logging/Logger.h"
#include "Aemeath/Core/Platform/Utf8.h"

#include <windows.h>
#include <sapi.h>
#include <mmsystem.h>

#include <condition_variable>
#include <deque>
#include <random>
#include <thread>

namespace Aemeath::Infrastructure::Media {

void SoundBank::SetRoot(const std::filesystem::path& soundDir) {
    std::lock_guard<std::mutex> lock(mutex_);
    root_ = soundDir;
    cache_.clear();
}

void SoundBank::PlayDirectory(const std::string& relativeDir, double volumeGain, bool interruptible) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (root_.empty()) return;
    auto it = cache_.find(relativeDir);
    if (it == cache_.end()) {
        std::vector<std::filesystem::path> files;
        const auto dir = root_ / Aemeath::Core::Platform::Utf8Path(relativeDir);
        std::error_code ec;
        if (std::filesystem::exists(dir, ec)) {
            for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
                if (e.path().extension() == ".wav") files.push_back(e.path());
            }
        }
        it = cache_.emplace(relativeDir, std::move(files)).first;
    }
    if (it->second.empty()) return;
    static std::mt19937 rng(GetTickCount());
    const auto& pick = it->second[rng() % it->second.size()];
    (void)volumeGain;
    PlaySoundW(pick.c_str(), nullptr, SND_FILENAME | SND_ASYNC | (interruptible ? SND_NODEFAULT : SND_NOSTOP));
}

void SoundBank::PlayFile(const std::filesystem::path& file, bool interruptible) {
    if (!std::filesystem::exists(file)) return;
    PlaySoundW(file.c_str(), nullptr, SND_FILENAME | SND_ASYNC | (interruptible ? SND_NODEFAULT : SND_NOSTOP));
}

void SoundBank::Stop() {
    PlaySoundW(nullptr, nullptr, 0);
}

std::string SoundTriggerFolder(const std::string& triggerName) {
    static const std::map<std::string, std::string> mapping = {
        { "ams_startup", "ams/启动时" },
        { "speaker_create", "ams/音响时" },
        { "clickthrough_reminder", "ams/鼠标穿透提醒" },
        { "bug", "ams/bug时" },
        { "enh", "ams/enh" },
        { "open_lahai_tetris", "ams/打开拉海洛方块" },
        { "lahai_score_1000", "ams/分数达到1000时" },
        { "lahai_score_5000", "ams/分数达到5000时" },
        { "lahai_score_10000", "ams/分数达到10000时" },
        { "lahai_level_up", "ams/拉海洛方块等级提升时" },
        { "lahai_combo_over_five", "ams/拉海洛方块连击超过五时" },
        { "lahai_break_ams_record", "ams/拉海洛方块破爱弥斯记录915800时" },
        { "lahai_game_over", "ams/拉海洛方块游戏结束时" },
        { "lahai_idle_chat", "ams/拉海洛方块闲聊" },
        { "score_1000", "ams/分数达到1000时" },
        { "score_5000", "ams/分数达到5000时" },
        { "score_10000", "ams/分数达到10000时" },
        { "level_up", "ams/拉海洛方块等级提升时" },
        { "combo_over_five", "ams/拉海洛方块连击超过五时" },
        { "break_record", "ams/拉海洛方块破爱弥斯记录915800时" },
        { "game_over", "ams/拉海洛方块游戏结束时" },
        { "idle_chat", "ams/拉海洛方块闲聊" },
        { "snow", "snow" },
        { "snowball", "snowball" },
        { "sofa", "sofa" },
        { "chrack", "chrack" },
        { "ring", "ring" },
        { "gear", "gear" },
    };
    const auto it = mapping.find(triggerName);
    return it != mapping.end() ? it->second : std::string{};
}

struct SpeechService::Impl {
    std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    bool stop { false };
    int rate { 1 };
    std::deque<std::string> queue;
    std::atomic<bool> speaking { false };
    ISpVoice* voice { nullptr };

    void Run() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ISpVoice* sp = nullptr;
        if (FAILED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, reinterpret_cast<void**>(&sp))) || sp == nullptr) {
            Aemeath::Core::Logging::Logger::Instance().Warn("voice", "SAPI SpVoice 初始化失败");
            CoUninitialize();
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            voice = sp;
        }
        while (true) {
            std::string text;
            {
                std::unique_lock<std::mutex> lock(mutex);
                cv.wait(lock, [this] { return stop || !queue.empty(); });
                if (stop) break;
                text = std::move(queue.front());
                queue.clear(); // only speak latest utterance
            }
            speaking = true;
            std::wstring w = Aemeath::Core::Platform::Utf8ToWide(text);
            sp->Speak(w.c_str(), SPF_IS_NOT_XML | SPF_PURGEBEFORESPEAK, nullptr);
            speaking = false;
        }
        sp->Release();
        {
            std::lock_guard<std::mutex> lock(mutex);
            voice = nullptr;
        }
        CoUninitialize();
    }
};

SpeechService::SpeechService() : impl_(std::make_shared<Impl>()) {
    impl_->worker = std::thread([impl = impl_]() { impl->Run(); });
}

SpeechService::~SpeechService() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stop = true;
        impl_->cv.notify_all();
    }
    if (impl_->worker.joinable()) impl_->worker.join();
}

void SpeechService::Speak(const std::string& text, int rate, bool async) {
    if (text.empty()) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->rate = rate;
        impl_->queue.push_back(text);
    }
    impl_->cv.notify_one();
    if (!async) {
        while (impl_->speaking) Sleep(30);
    }
}

void SpeechService::Stop() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->queue.clear();
    if (impl_->voice) impl_->voice->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr);
}

bool SpeechService::IsSpeaking() const {
    return impl_->speaking.load();
}

bool SpeechService::StartListening() {
    // SAPI dictation requires an audio input device and a user-initialized grammar session;
    // expose availability flag while keeping activation opt-in.
    return false;
}

void SpeechService::StopListening() { listening_ = false; }

std::vector<std::string> SpeechService::InstalledVoiceNames() {
    std::vector<std::string> names;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ISpObjectTokenCategory* category = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_ISpObjectTokenCategory, reinterpret_cast<void**>(&category))) && category) {
        category->SetId(SPCAT_VOICES, FALSE);
        IEnumSpObjectTokens* enumTokens = nullptr;
        if (SUCCEEDED(category->EnumTokens(nullptr, nullptr, &enumTokens)) && enumTokens) {
            ISpObjectToken* token = nullptr;
            ULONG fetched = 0;
            while (enumTokens->Next(1, &token, &fetched) == S_OK && fetched == 1) {
                LPWSTR id = nullptr;
                if (SUCCEEDED(token->GetId(&id)) && id) {
                    // Friendly name from default value under token key
                    HKEY hKey = nullptr;
                    std::wstring sub = L"SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens\\";
                    sub += id;
                    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, sub.c_str(), 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
                        wchar_t name[128]{};
                        DWORD cb = sizeof(name);
                        if (RegQueryValueExW(hKey, nullptr, nullptr, nullptr, reinterpret_cast<LPBYTE>(name), &cb) == ERROR_SUCCESS) {
                            names.push_back(Aemeath::Core::Platform::WideToUtf8(name));
                        }
                        RegCloseKey(hKey);
                    }
                    CoTaskMemFree(id);
                }
                token->Release();
            }
            enumTokens->Release();
        }
        category->Release();
    }
    CoUninitialize();
    return names;
}

} // namespace Aemeath::Infrastructure::Media
