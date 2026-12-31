#pragma once

#include "Aemeath/Application/BubbleWindow.h"
#include "Aemeath/Application/ControlPanelWindow.h"
#include "Aemeath/Application/NativeTray.h"
#include "Aemeath/Application/ParticleSystem.h"
#include "Aemeath/Application/PetChatAgent.h"
#include "Aemeath/Application/PetStage.h"
#include "Aemeath/Application/SystemIntegration.h"
#include "Aemeath/Application/TetrisWindow.h"
#include "Aemeath/Application/WorldObjectManager.h"
#include "Aemeath/Infrastructure/Config/JsonSettingsStore.h"
#include "Aemeath/Core/Platform/UserPaths.h"
#include "Aemeath/Infrastructure/Forum/ForumApiClient.h"
#include "Aemeath/Infrastructure/Http/WinHttpClient.h"
#include "Aemeath/Infrastructure/Media/MusicService.h"
#include "Aemeath/Infrastructure/Media/SpeechAndSound.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Aemeath::Application {
class DesktopApp final {
public:
    int Run(HINSTANCE instance);

private:
    bool Initialize(HINSTANCE instance);
    void Shutdown();
    void MainLoop();
    void SaveSettings();

    void ShowContextMenuAtCursor();
    void OpenBubbleOrChat();
    void HandleChat(const std::string& prompt);
    void HandleHashCommand(const std::string& text);
    void HandleSlashCommand(const std::string& command);
    void HandleHashListAndSummary();
    void ExecuteToolCallBridge(const Aemeath::Core::Chat::ToolCall& call, std::string& outResult);
    void PlaySeAnimation(const std::filesystem::path& folderName, double seconds = 2.2);
    void HandleTrayCommand(int cmdId);
    void RefreshTrayMenu();

    void SpeakReply(const std::string& text);

    std::shared_ptr<DxEngine> engine_;
    HINSTANCE instance_ { nullptr };
    HANDLE mutex_ { nullptr };
    bool quitting_ { false };
    bool gameMode_ { false };
    bool introPlaying_ { true };

    std::filesystem::path assetsRoot_, rescRoot_;
    std::shared_ptr<Aemeath::Infrastructure::Config::JsonSettingsStore> store_;
    Aemeath::Core::Config::AppSettings settings_;

    std::shared_ptr<Aemeath::Infrastructure::Http::WinHttpClient> http_;
    std::shared_ptr<Aemeath::Infrastructure::Forum::ForumApiClient> forum_;
    std::shared_ptr<Aemeath::Infrastructure::Media::MusicService> music_;
    std::shared_ptr<Aemeath::Infrastructure::Media::SoundBank> sounds_;
    std::shared_ptr<Aemeath::Infrastructure::Media::SpeechService> speech_;

    std::shared_ptr<PetStage> stage_;
    std::shared_ptr<ParticleSystem> particles_;
    std::shared_ptr<WorldObjectManager> worldObjects_;
    std::shared_ptr<BubbleWindow> bubble_;
    std::shared_ptr<ControlPanelWindow> panel_;
    std::shared_ptr<TetrisWindow> tetris_;
    std::shared_ptr<PetChatAgent> chatAgent_;
    std::shared_ptr<NativeTray> tray_;

    std::string streamingReply_;
    std::string pendingChatPrompt_;
    std::atomic<bool> chatBusy_ { false };
    std::mutex bubbleMutex_;
    bool pendingBubbleUpdate_ { false };

    std::uint64_t lastTickMs_ { 0 };
    std::uint64_t lastLeopardHuntMs_ { 0 };
    std::uint64_t autoCompanionNextMs_ { 0 };
    std::uint64_t lastLeftClickMs_ { 0 };

    // For non-FSDX messages (tray icon callback arrives via Windows message pump inside fsdx_poll_events):
    std::vector<int> pendingTrayCommands_;
    std::mutex uiQueueMutex_;
    std::vector<std::function<void()>> uiQueue_;
    void PostUiTask(std::function<void()> task);
};

} // namespace Aemeath::Application
