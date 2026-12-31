#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace Aemeath::Infrastructure::Media {

// Directory-random WAV player via PlaySound / mciSendString (non-blocking).
class SoundBank final {
public:
    void SetRoot(const std::filesystem::path& soundDir);
    void PlayDirectory(const std::string& relativeDir, double volumeGain = 1.0, bool interruptible = true);
    void PlayFile(const std::filesystem::path& file, bool interruptible = false);
    void Stop();

private:
    std::filesystem::path root_;
    std::map<std::string, std::vector<std::filesystem::path>> cache_;
    std::mutex mutex_;
};

// Windows SAPI 5 TTS + in-process SpeechRecognizer wrapper.
// Dedicated worker thread owns COM apartment so Speak() never blocks UI.
class SpeechService final {
public:
    SpeechService();
    ~SpeechService();

    void Speak(const std::string& text, int rate = 1, bool async = true);
    void Stop();
    bool IsSpeaking() const;

    bool StartListening();
    void StopListening();
    [[nodiscard]] bool IsListening() const noexcept { return listening_; }
    std::function<void(const std::string&)> onRecognized;

    static std::vector<std::string> InstalledVoiceNames();

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
    bool listening_ { false };
};

// Maps trigger names (ams_startup, speaker_create, etc.) to SOUND subdirectories.
std::string SoundTriggerFolder(const std::string& triggerName);

} // namespace Aemeath::Infrastructure::Media
