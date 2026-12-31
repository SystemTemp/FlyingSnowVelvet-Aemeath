#include "Aemeath/Application/DesktopApp.h"

#include "Aemeath/Core/Chat/RuleReply.h"
#include "Aemeath/Core/Logging/Logger.h"
#include "Aemeath/Core/Platform/Utf8.h"
#include "Aemeath/Dx/ImageCodec.h"
#include "Aemeath/Dx/ScreenCapture.h"

#include <windows.h>
#include <shellapi.h>
#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

namespace Aemeath::Application {
using Aemeath::Core::Logging::Logger;
using Aemeath::Core::Platform::Utf8Path;
using Aemeath::Core::Platform::Utf8ToWide;
using Aemeath::Core::Platform::WideToUtf8;
using Aemeath::Dx::Color;
using Aemeath::Dx::DrawCanvas;

namespace {

constexpr wchar_t kMutexName[] = L"Local\\AemeathPetCpp.SingleInstance";
constexpr wchar_t kWindowTitle[] = L"飞行雪绒";

enum MenuCmd {
    MC_Chat = 100,
    MC_Settings,
    MC_Actions,
    MC_ActIdle, MC_ActWave, MC_ActHappy, MC_ActJump, MC_ActBoring, MC_ActPlay, MC_ActSpin, MC_ActSing,
    MC_ControlPanel,
    MC_Forum,
    MC_MusicMenu,
    MC_MusicPause, MC_MusicNext, MC_MusicStop, MC_MusicRandom,
    MC_Game,
    MC_GameMode,
    MC_ToggleClickThrough,
    MC_ToggleTopMost,
    MC_ToggleAutostart,
    MC_SpawnLeopard,
    MC_SpawnSnowball,
    MC_SpawnSofa,
    MC_SpawnSpeaker,
    MC_Cleanup,
    MC_ReloadAssets,
    MC_CheckUpdate,
    MC_OpenDataDir,
    MC_Quit,
};

std::string ReadText(const std::filesystem::path& path, std::size_t maxBytes = 65536) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::string s(maxBytes, '\0');
    in.read(s.data(), static_cast<std::streamsize>(maxBytes));
    s.resize(static_cast<std::size_t>(in.gcount()));
    if (s.rfind("\xEF\xBB\xBF", 0) == 0) s = s.substr(3);
    return s;
}

std::string TrimSpaces(std::string s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) s.erase(s.begin());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
    return s;
}

std::vector<std::string> SplitTokens(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string t;
    while (in >> t) out.push_back(t);
    return out;
}

std::filesystem::path LocateAssetsRoot(HINSTANCE instance) {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(instance, exePath, MAX_PATH);
    const auto exeDir = std::filesystem::path(exePath).parent_path();
    const std::vector<std::filesystem::path> candidates = {
        exeDir / L"assets",
        exeDir.parent_path() / L"assets",
        exeDir / L"..\\..\\assets",
        exeDir / L"..\\..\\..\\assets",
        std::filesystem::current_path() / L"assets",
    };
    for (const auto& c : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(c / L"resc\\GIF\\MainAemeath\\idle.gif", ec)) {
            return std::filesystem::weakly_canonical(c, ec);
        }
    }
    return exeDir / L"assets";
}

std::vector<std::filesystem::path> ScanImageFiles(const std::filesystem::path& dir, int maxFiles = 400) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return files;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        const auto ext = e.path().extension().string();
        if (ext == ".png" || ext == ".webp") files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    if (files.size() > static_cast<std::size_t>(maxFiles)) files.resize(maxFiles);
    return files;
}

} // namespace

int DesktopApp::Run(HINSTANCE instance) {
    instance_ = instance;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HRESULT comInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    if (!Initialize(instance)) {
        MessageBoxW(nullptr, L"飞行雪绒初始化失败。若刚启动过，请检查是否已有实例在运行或查看日志。", kWindowTitle, MB_OK | MB_ICONERROR);
        if (SUCCEEDED(comInit)) CoUninitialize();
        return 1;
    }

    MainLoop();
    Shutdown();
    if (SUCCEEDED(comInit)) CoUninitialize();
    return 0;
}

bool DesktopApp::Initialize(HINSTANCE instance) {
    auto& paths = Aemeath::Core::Platform::UserPaths::Instance();
    paths.ReloadFromEnvironment();
    paths.EnsureCreated();
    Logger::Instance().SetLogFile(paths.LogFile());
    Logger::Instance().Info("app", "==== 飞行雪绒 C++ 完整重构版启动 ====");

    InstallCrashDumpHandler(paths.Logs() / L"dumps");

    mutex_ = CreateMutexW(nullptr, TRUE, kMutexName);
    if (mutex_ && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"飞行雪绒已经在运行了（托盘图标处可打开菜单）。", kWindowTitle, MB_ICONINFORMATION | MB_OK);
        return false;
    }

    store_ = std::make_shared<Aemeath::Infrastructure::Config::JsonSettingsStore>(paths.SettingsFile());
    try { settings_ = store_->Load(); } catch (...) {}
    // Sensible default provider for first run: quick-welfare (free, no key needed).
    if (settings_.chat.provider == "mock") settings_.chat.provider = "quick-welfare";

    http_ = std::make_shared<Aemeath::Infrastructure::Http::WinHttpClient>();
    forum_ = std::make_shared<Aemeath::Infrastructure::Forum::ForumApiClient>(http_, settings_.forum.baseUrl);
    music_ = std::make_shared<Aemeath::Infrastructure::Media::MusicService>(http_);
    music_->SetProvider(settings_.music.onlineProvider == "none" ? "netease" : settings_.music.onlineProvider);
    music_->SetVolume(settings_.music.volume * 100.0);
    music_->SetLocalFolders(settings_.music.localFolders);

    sounds_ = std::make_shared<Aemeath::Infrastructure::Media::SoundBank>();
    speech_ = std::make_shared<Aemeath::Infrastructure::Media::SpeechService>();

    assetsRoot_ = LocateAssetsRoot(instance);
    rescRoot_ = assetsRoot_ / "resc";
    sounds_->SetRoot(rescRoot_ / "SOUND");

    engine_ = std::make_shared<DxEngine>();
    if (!engine_->Initialize(256, 256, false)) {
        Logger::Instance().Error("app", "DX 引擎初始化失败：" + DxEngine::LastError());
        return false;
    }
    // Register bundled fonts so HarmonyOS Sans SC and WuWa fonts render crisply.
    engine_->RegisterFont(rescRoot_ / "FRONTS" / "HarmonyOS_Sans_SC_Bold.ttf");
    engine_->RegisterFont(rescRoot_ / "FRONTS" / "WuWaJitingHandwriting-Regular.ttf");
    engine_->RegisterFont(rescRoot_ / "FRONTS" / "WuWa Lahai-Roi Regular.ttf");
    engine_->RegisterFont(rescRoot_ / "FRONTS" / "WuWaSolarisDigitalTube-Regular.ttf");

    // Tray icon
    tray_ = std::make_shared<NativeTray>();
    if (!tray_->Initialize(instance, L"飞行雪绒 (C++ 重构版)")) {
        Logger::Instance().Warn("tray", "托盘图标创建失败");
    }
    RefreshTrayMenu();
    tray_->onCommand = [this](int id) { HandleTrayCommand(id); };
    tray_->onDoubleClick = [this]() { OpenBubbleOrChat(); };

    // Main pet stage
    stage_ = std::make_shared<PetStage>();
    const int screenW = GetSystemMetrics(SM_CXSCREEN), screenH = GetSystemMetrics(SM_CYSCREEN);
    float px = settings_.pet.x > 0 ? static_cast<float>(settings_.pet.x) : static_cast<float>(screenW * 0.72);
    float py = settings_.pet.y > 0 ? static_cast<float>(settings_.pet.y) : static_cast<float>(screenH * 0.68);
    if (!stage_->Initialize(
            engine_, rescRoot_ / "GIF" / "MainAemeath", rescRoot_ / "GIF" / "SEanima",
            px, py, settings_.pet.scale, settings_.pet.topMost, settings_.pet.clickThrough, settings_.pet.opacity)) {
        Logger::Instance().Error("app", "桌宠窗口创建失败");
        return false;
    }
    stage_->onActionStarted = [this](const std::string&) {};
    stage_->onParticleHint = [this](const std::string& pid, float x, float y) {
        if (particles_) particles_->SpawnBurst(pid, x, y, 16);
    };

    particles_ = std::make_shared<ParticleSystem>();
    particles_->Initialize(engine_);

    worldObjects_ = std::make_shared<WorldObjectManager>();
    worldObjects_->Initialize(engine_, rescRoot_);
    worldObjects_->onEvent = [this](const std::string& trigger, const std::string& detail) {
        if (trigger == "sound") {
            if (sounds_) sounds_->PlayDirectory(detail, 0.8, true);
        } else if (trigger == "speaker_create") {
            sounds_->PlayDirectory("ams/音响时", 0.8, false);
            std::thread([this]() {
                std::string err;
                music_->Search("", 5, &err);
            }).detach();
            bubble_->ShowBubble("音响出现啦！想要点什么歌？点我输入歌名吧~", stage_->CenterX(), stage_->CenterY() - 30, 5000);
        } else if (trigger == "alarm") {
            sounds_->PlayDirectory("ring", 1.0, true);
            bubble_->ShowBubble(detail, stage_->CenterX(), stage_->CenterY() - 30, 6000);
            stage_->RequestAction("jumping", true);
        } else if (trigger == "motor_spawn") {
            bubble_->ShowBubble("摩托来啦！方向键 ← → 加速，↑ 跳跃！", stage_->CenterX(), stage_->CenterY() - 30, 4200);
        }
    };

    bubble_ = std::make_shared<BubbleWindow>();
    bubble_->Initialize(engine_);
    bubble_->onSubmitChat = [this](const std::string& text) { HandleChat(text); };
    bubble_->onSubmitHash = [this](const std::string& text) { HandleHashCommand(text); };
    bubble_->onSubmitCommand = [this](const std::string& text) { HandleSlashCommand(text); };

    chatAgent_ = std::make_shared<PetChatAgent>(http_, paths.State());
    std::string persona = ReadText(rescRoot_ / "persona.txt");
    if (persona.empty()) persona = "你是爱弥斯，艺名飞行雪绒，活泼俏皮、真诚温暖，每次回复控制在10~50字，不用emoji和括号动作。";
    std::string apiKey = TrimSpaces(ReadText(paths.Secrets() / "chat-api-key.txt", 4096));
    chatAgent_->Configure(settings_.chat, apiKey, persona);
    chatAgent_->SetCallbacks(AgentCallbacks {
        .onChunk = [this](const std::string& delta) {
            std::lock_guard<std::mutex> lock(bubbleMutex_);
            streamingReply_ += delta;
            pendingBubbleUpdate_ = true;
        },
        .captureScreenBase64 = []() {
            std::string b64;
            CaptureScreenPngBase64(0, 0, 0, 0, &b64, nullptr);
            return b64;
        },
    });
    chatAgent_->SetToolExecutor([this](const Aemeath::Core::Chat::ToolCall& call) -> std::string {
        // Note: tool execution may occur on chat worker thread; marshal world/UI actions by flags or safe APIs.
        std::string result;
        ExecuteToolCallBridge(call, result);
        return result;
    });

    PanelActions pActions;
    pActions.onSaveSettings = [this](const Aemeath::Core::Config::AppSettings& updated) {
        settings_ = updated;
        SaveSettings();
        stage_->SetTopMost(settings_.pet.topMost);
        stage_->SetClickThrough(settings_.pet.clickThrough);
        stage_->SetScale(settings_.pet.scale);
        std::string personaNow = ReadText(rescRoot_ / "persona.txt");
        std::string keyNow = TrimSpaces(ReadText(Aemeath::Core::Platform::UserPaths::Instance().Secrets() / "chat-api-key.txt", 4096));
        chatAgent_->Configure(settings_.chat, keyNow, personaNow);
        music_->SetProvider(settings_.music.onlineProvider);
    };
    pActions.onPlayAction = [this](const std::string& actionId) { stage_->RequestAction(actionId, true); };
    pActions.onHashCommand = [this](const std::string& cmd) { HandleHashCommand(cmd); };
    pActions.onClearMemory = []() {};
    pActions.onOpenDataDir = []() { ShellExecuteW(nullptr, L"open", Aemeath::Core::Platform::UserPaths::Instance().Root().c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
    pActions.onCheckUpdate = [this]() { HandleTrayCommand(MC_CheckUpdate); };
    panel_ = std::make_shared<ControlPanelWindow>();
    panel_->Initialize(engine_, forum_, music_, pActions);

    tetris_ = std::make_shared<TetrisWindow>();
    tetris_->Initialize(engine_, assetsRoot_ / "games" / "lahai_tetris" / "avatars", paths.State());
    tetris_->onVoice = [this](const std::string& trig) {
        if (!sounds_) return;
        const std::string folder = Aemeath::Infrastructure::Media::SoundTriggerFolder(trig);
        if (!folder.empty()) {
            sounds_->PlayDirectory(folder, 0.8, trig == "open_lahai_tetris");
        }
    };
    tetris_->onSoundDir = [this](const std::string& dir, bool interruptible) {
        if (sounds_) sounds_->PlayDirectory(dir, 0.9, interruptible);
    };
    tetris_->onRequestBgm = [this](const std::string& keyword, const std::string& artist) {
        auto musicWeak = std::weak_ptr<Aemeath::Infrastructure::Media::MusicService>(music_);
        std::thread([musicWeak, keyword, artist]() {
            auto music = musicWeak.lock();
            if (!music || music->IsPlaying()) return;
            std::string err;
            auto tracks = music->Search(keyword + " " + artist, 8, &err);
            const auto* best = tracks.empty() ? nullptr : &tracks.front();
            for (const auto& t : tracks) {
                if (t.title.find(keyword) != std::string::npos) { best = &t; break; }
            }
            if (!best && !tracks.empty()) best = &tracks.front();
            if (best && !music->IsPlaying()) music->Play(*best, &err);
        }).detach();
    };

    // Startup SEanima sequence animation (耶比_anima)
    PlaySeAnimation(L"耶比_anima", 1.8);
    if (sounds_) sounds_->PlayDirectory("ams/启动时", 0.5, false);
    bubble_->ShowBubble("哈，终于来找我啦~ 双击我聊天，输入 # 查看指令哦！", stage_->CenterX(), stage_->CenterY() - 40, 5200);
    lastTickMs_ = GetTickCount64();
    autoCompanionNextMs_ = lastTickMs_ + 180000ULL + static_cast<std::uint64_t>(GetTickCount() % 120000);
    introPlaying_ = false;
    return true;
}

void DesktopApp::MainLoop() {
    DWORD nextHotkeyMs = 0;
    while (!quitting_) {
        // Pump DX events and native Win32 messages.
        engine_->PumpEvents([this](const fsdx_event& ev) {
            if (ev.type == FSDX_EVENT_CLOSE) {
                if (panel_ && panel_->Window() && ev.window == panel_->Window()->Handle()) panel_->Close();
                else if (tetris_) tetris_->Close();
                return;
            }
            if (worldObjects_ && worldObjects_->HandleDxEvent(ev)) return;
            if (tetris_ && tetris_->HandleEvent(ev)) return;
            if (panel_ && panel_->HandleEvent(ev)) return;
            if (bubble_ && bubble_->HandleEvent(ev)) return;
            if (stage_) {
                bool doubleClick = false;
                const bool handled = stage_->HandleEvent(ev, doubleClick);
                if (handled && ev.type == FSDX_EVENT_POINTER_RELEASE && ev.button == 1) {
                    const auto now = GetTickCount64();
                    if (now - lastLeftClickMs_ < 360) {
                        lastLeftClickMs_ = 0;
                        OpenBubbleOrChat();
                    } else {
                        lastLeftClickMs_ = now;
                    }
                }
                if (doubleClick) OpenBubbleOrChat();
            }
            // Pet right-click: PetStage returns false for right press; catch it here.
            if (ev.type == FSDX_EVENT_POINTER_PRESS && ev.button == 2 && stage_ && stage_->Window() && ev.window == stage_->Window()->Handle()) {
                ShowContextMenuAtCursor();
            }
        });

        std::vector<std::function<void()>> tasks;
        {
            std::lock_guard<std::mutex> lock(uiQueueMutex_);
            tasks.swap(uiQueue_);
        }
        for (auto& task : tasks) task();

        const ULONGLONG now = GetTickCount64();
        const double dt = std::min(0.1, (now - lastTickMs_) / 1000.0);
        lastTickMs_ = now;

        stage_->Tick(dt);
        particles_->Tick(dt);
        worldObjects_->Tick(dt);
        music_->Tick();
        bubble_->Tick();
        tetris_->Tick(dt);
        panel_->Tick();

        // Apply streamed chat chunks to bubble (coalesced every frame).
        std::string snapshot;
        {
            std::lock_guard<std::mutex> lock(bubbleMutex_);
            if (pendingBubbleUpdate_) {
                pendingBubbleUpdate_ = false;
                snapshot = streamingReply_;
            }
        }
        if (!snapshot.empty()) {
            bubble_->AppendBubbleStream(snapshot, stage_->CenterX(), stage_->CenterY() - 35);
        }

        if (worldObjects_) {
            // Feed director targets with world positions for wandering.
            // (BehaviorDirector picks targets inside PetStage::Tick via callbacks; update lists every 2s.)
            static ULONGLONG lastTargetsMs = 0;
            if (now - lastTargetsMs > 2000) {
                lastTargetsMs = now;
                const auto updateTargets = [&]() {
                    // Refresh positions lists held by stage director (via stage accessor not exposed; handled in BehaviorDirector callbacks below).
                };
                (void)updateTargets;
            }
        }

        if (now >= nextHotkeyMs) {
            nextHotkeyMs = static_cast<DWORD>(now + 120);
            const bool ctrlShift = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
            if (ctrlShift) {
                if (GetAsyncKeyState('A') & 0x0001) OpenBubbleOrChat();
                if (GetAsyncKeyState('G') & 0x0001) HandleHashCommand("游戏模式");
                if (GetAsyncKeyState('M') & 0x0001) HandleHashCommand("穿透");
            }
            // Space on desktop/focused pet toggles command bar when not typing in IME window.
            if (!bubble_->IsInputOpen() && (GetForegroundWindow() == nullptr || GetForegroundWindow() == reinterpret_cast<HWND>(stage_->Window()->Hwnd()))) {
                if (GetAsyncKeyState(VK_SPACE) & 0x0001) OpenBubbleOrChat();
            }
        }

        // Low-intrusion game mode keeps particles & auto companion quiet.
        if (!gameMode_ && now >= autoCompanionNextMs_) {
            autoCompanionNextMs_ = now + 300000ULL;
            if (!chatBusy_) {
                static std::uint64_t compRng = 987654321ULL;
                const std::string line = Aemeath::Core::Chat::GetRuleReply("", compRng);
                bubble_->ShowBubble(line, stage_->CenterX(), stage_->CenterY() - 35, 6500);
            }
        }

        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { quitting_ = true; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(dt < 0.01 ? 8 : 4);
    }
}

void DesktopApp::SaveSettings() {
    if (!store_) return;
    const auto pos = stage_->Position();
    settings_.pet.x = pos.first;
    settings_.pet.y = pos.second;
    settings_.pet.topMost = stage_->IsTopMost();
    settings_.pet.clickThrough = stage_->IsClickThrough();
    try { store_->Save(settings_); } catch (...) {}
}

void DesktopApp::Shutdown() {
    Logger::Instance().Info("app", "正在退出飞行雪绒…");
    if (stage_ && !quitting_ == false) {
        PlaySeAnimation(L"爱弥斯联合_anima", 1.8);
    }
    SaveSettings();
    if (music_) music_->Stop();
    if (sounds_) sounds_->Stop();
    if (tray_) tray_->Shutdown();
    if (tetris_) tetris_->Shutdown();
    if (worldObjects_) worldObjects_->Shutdown();
    if (particles_) particles_->Shutdown();
    if (stage_) stage_->Shutdown();
    if (engine_) engine_->Shutdown();
    if (mutex_) {
        ReleaseMutex(mutex_);
        CloseHandle(mutex_);
        mutex_ = nullptr;
    }
}

void DesktopApp::OpenBubbleOrChat() {
    if (!bubble_ || !stage_) return;
    bubble_->ToggleInput(stage_->CenterX(), stage_->Position().second);
}

void DesktopApp::HandleChat(const std::string& prompt) {
    if (chatBusy_.exchange(true)) {
        bubble_->ShowBubble("上一条回复还在生成中，稍等一下下~", stage_->CenterX(), stage_->Position().second - 20, 2500);
        return;
    }
    // Auto-detect music point command in natural input before sending to LLM.
    streamingReply_.clear();
    bubble_->ShowBubble("思考中…", stage_->CenterX(), stage_->Position().second - 20, 30000);
    stage_->RequestAction("singing1", true);

    std::thread([this, prompt]() {
        std::string reply = chatAgent_->Send(prompt);
        {
            std::lock_guard<std::mutex> lock(bubbleMutex_);
            streamingReply_ = reply;
            pendingBubbleUpdate_ = true;
        }
        if (settings_.voice.textToSpeechEnabled && speech_) {
            speech_->Speak(reply, 1, true);
        }
        stage_->RequestAction("happy", false);
        chatBusy_ = false;
    }).detach();
}

void DesktopApp::SpeakReply(const std::string& text) {
    if (settings_.voice.textToSpeechEnabled && speech_) speech_->Speak(text, 1, true);
}

void DesktopApp::HandleSlashCommand(const std::string& command) {
    bubble_->ShowBubble("正在执行 /" + command + " …", stage_->CenterX(), stage_->Position().second - 20, 15000);
    std::thread([this, command]() {
        const std::string out = RunShellCommand(command, 20);
        std::string shortOut = out;
        if (shortOut.size() > 500) shortOut = shortOut.substr(0, 500) + "\n…（输出过长已截断）";
        bubble_->ShowBubble(shortOut.empty() ? "命令执行完成" : shortOut, stage_->CenterX(), stage_->Position().second - 20, 12000);
    }).detach();
}



void DesktopApp::PostUiTask(std::function<void()> task) {
    std::lock_guard<std::mutex> lock(uiQueueMutex_);
    uiQueue_.push_back(std::move(task));
}

void DesktopApp::HandleHashCommand(const std::string& text) {
    const auto tokens = SplitTokens(text);
    if (tokens.empty()) return;
    const std::string& cmd = tokens[0];
    auto parseInts = [&](std::size_t startIdx) {
        std::vector<int> out;
        for (std::size_t i = startIdx; i < tokens.size(); ++i) {
            const int v = std::atoi(tokens[i].c_str());
            if (v > 0) out.push_back(v);
        }
        return out;
    };

    if (cmd == "雪豹") {
        int n = tokens.size() > 1 ? std::atoi(tokens[1].c_str()) : 1;
        worldObjects_->Spawn("雪豹", std::max(1, std::min(30, n)));
    } else if (cmd == "雪堆") {
        int n = tokens.size() > 1 ? std::atoi(tokens[1].c_str()) : 1;
        worldObjects_->Spawn("雪堆", std::max(1, std::min(30, n)));
    } else if (cmd == "雪球") {
        int n = tokens.size() > 1 ? std::atoi(tokens[1].c_str()) : 6;
        worldObjects_->Spawn("雪球", std::max(1, std::min(40, n)));
        particles_->SpawnBurst("snowball_burst", stage_->CenterX(), stage_->CenterY(), 22);
        if (sounds_) sounds_->PlayDirectory("snowball", 0.8, true);
    } else if (cmd == "沙发") {
        int n = tokens.size() > 1 ? std::atoi(tokens[1].c_str()) : 1;
        worldObjects_->Spawn("沙发", std::max(1, std::min(10, n)));
    } else if (cmd == "沙发重力" || cmd == "重力沙发") {
        worldObjects_->ToggleGravity("沙发");
        bubble_->ShowBubble("已切换沙发重力模式~", stage_->CenterX(), stage_->Position().second - 20);
    } else if (cmd == "摩托") {
        int n = tokens.size() > 1 ? std::atoi(tokens[1].c_str()) : 1;
        worldObjects_->Spawn("摩托", std::max(1, std::min(5, n)));
    } else if (cmd == "闹钟") {
        auto args = parseInts(1);
        worldObjects_->Spawn("闹钟", 1, args);
    } else if (cmd == "闹钟重力") {
        worldObjects_->ToggleGravity("闹钟");
        bubble_->ShowBubble("已切换闹钟重力模式~", stage_->CenterX(), stage_->Position().second - 20);
    } else if (cmd == "音响") {
        int n = tokens.size() > 1 ? std::atoi(tokens[1].c_str()) : 1;
        worldObjects_->Spawn("音响", std::max(1, std::min(5, n)));
    } else if (cmd == "音响重力") {
        worldObjects_->ToggleGravity("音响");
    } else if (cmd == "退出音乐登录") {
        bubble_->ShowBubble("C++ 版使用免登录公开接口搜索音乐，无需账号登录~", stage_->CenterX(), stage_->Position().second - 20, 4500);
    } else if (cmd == "清理") {
        worldObjects_->ClearAll();
        particles_->Clear();
        bubble_->ShowBubble("桌面上的小家伙们都清理好啦~", stage_->CenterX(), stage_->Position().second - 20, 3200);
    } else if (cmd == "游戏" || cmd == "拉海洛方块") {
        tetris_->Open();
    } else if (cmd == "穿透") {
        stage_->ToggleClickThrough();
        settings_.pet.clickThrough = stage_->IsClickThrough();
        SaveSettings();
        RefreshTrayMenu();
        if (!stage_->IsClickThrough()) bubble_->ShowBubble("鼠标穿透已关闭，可以拖动我啦~", stage_->CenterX(), stage_->Position().second - 20);
    } else if (cmd == "游戏模式") {
        gameMode_ = !gameMode_;
        if (gameMode_) {
            particles_->Clear();
            bubble_->ShowBubble("已进入低干扰游戏模式，不打扰你上分~", stage_->CenterX(), stage_->Position().second - 20, 3500);
        } else {
            bubble_->ShowBubble("已退出游戏模式，欢迎回来！", stage_->CenterX(), stage_->Position().second - 20, 3000);
        }
    } else if (cmd == "音乐") {
        const std::string rest = TrimSpaces(text.substr(cmd.size()));
        if (rest.empty() || rest == "打开" || rest == "列表") {
            panel_->Open(3, settings_);
        } else if (rest == "暂停" || rest == "播放") {
            music_->TogglePause();
            bubble_->ShowBubble(music_->StatusLine(), stage_->CenterX(), stage_->Position().second - 20, 3000);
        } else if (rest == "下一首") {
            music_->NextTrack();
        } else {
            std::thread([this, rest]() {
                std::string err;
                auto tracks = music_->Search(rest, 8, &err);
                if (!tracks.empty() && music_->Play(tracks.front(), &err)) {
                    bubble_->ShowBubble("为你播放：" + tracks.front().title + " - " + tracks.front().artist, stage_->CenterX(), stage_->Position().second - 20, 5000);
                    stage_->RequestAction("singing2", true);
                } else {
                    bubble_->ShowBubble("没找到能播的歌：" + (err.empty() ? "无搜索结果" : err), stage_->CenterX(), stage_->Position().second - 20, 5000);
                }
            }).detach();
        }
    } else if (cmd == "记忆") {
        chatAgent_->ClearHistory();
        bubble_->ShowBubble("近期对话上下文已清空（长期记忆文件仍保留在数据目录）。", stage_->CenterX(), stage_->Position().second - 20, 3600);
    } else if (cmd == "重载") {
        stage_->SetScale(settings_.pet.scale);
        bubble_->ShowBubble("动画资源已重载~", stage_->CenterX(), stage_->Position().second - 20);
    } else if (cmd == "退出") {
        quitting_ = true;
        PostQuitMessage(0);
    } else {
        bubble_->ShowBubble("未知指令 #" + cmd + "，输入 # 可查看全部可用指令。", stage_->CenterX(), stage_->Position().second - 20, 4200);
    }
}

void DesktopApp::ExecuteToolCallBridge(const Aemeath::Core::Chat::ToolCall& call, std::string& outResult) {
    using Aemeath::Infrastructure::Json::Parse;
    using Aemeath::Infrastructure::Json::Number;
    using Aemeath::Infrastructure::Json::Int;
    using Aemeath::Infrastructure::Json::String;
    outResult.clear();
    std::string json = call.argumentsJson.empty() ? "{}" : call.argumentsJson;
    auto intArg = [&](const char* key, int defVal) -> int {
        try { return static_cast<int>(Aemeath::Infrastructure::Json::Int(Parse(json), key, defVal)); } catch (...) { return defVal; }
    };
    auto numArg = [&](const char* key, double defVal) -> double {
        try { return Aemeath::Infrastructure::Json::Number(Parse(json), key, defVal); } catch (...) { return defVal; }
    };
    const std::string name = call.name;
    if (name == "spawn_snow_leopard") {
        int n = static_cast<int>(intArg("count", 1));
        PostUiTask([this, n] { worldObjects_->Spawn("雪豹", std::clamp(n, 1, 20)); });
        outResult = "已生成雪豹。";
    } else if (name == "spawn_sofa") {
        int n = static_cast<int>(intArg("count", 1));
        PostUiTask([this, n] { worldObjects_->Spawn("沙发", std::clamp(n, 1, 10)); });
        outResult = "已放置沙发。";
    } else if (name == "spawn_motorcycle") {
        int n = static_cast<int>(intArg("count", 1));
        PostUiTask([this, n] { worldObjects_->Spawn("摩托", std::clamp(n, 1, 5)); });
        outResult = "已放置摩托。";
    } else if (name == "start_timer") {
        int sec = static_cast<int>(intArg("seconds", 30));
        PostUiTask([this, sec] { worldObjects_->Spawn("闹钟", 1, { sec }); });
        outResult = std::string("已设置倒计时 ") + std::to_string(sec) + " 秒。";
    } else if (name == "set_volume") {
        const double pct = numArg("percent", 50.0);
        music_->SetVolume(pct);
        outResult = std::string("音量已设为 ") + std::to_string(static_cast<int>(pct)) + "%";
    } else if (name == "change_volume") {
        const double delta = numArg("delta_percent", 10.0);
        music_->SetVolume(music_->Volume() + delta);
        outResult = std::string("当前音量 ") + std::to_string(static_cast<int>(music_->Volume())) + "%";
    } else if (name == "teleport_pet") {
        const double xr = std::clamp(numArg("x", 0.5), 0.0, 1.0);
        const double yr = std::clamp(numArg("y", 0.5), 0.0, 1.0);
        const auto scr = VirtualScreenRect();
        const int tx = scr.x + static_cast<int>(xr * (scr.w - 150));
        const int ty = scr.y + static_cast<int>(yr * (scr.h - 150));
        PostUiTask([this, tx, ty] { stage_->Teleport(tx, ty); });
        outResult = "已瞬移到屏幕指定位置。";
    } else if (name == "open_browser") {
        const std::string url = ([&]() { try { return Aemeath::Infrastructure::Json::String(Parse(json), "url"); } catch (...) { return std::string{}; } })();
        if (url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0) {
            ShellExecuteW(nullptr, L"open", Utf8ToWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            outResult = std::string("已在浏览器打开：") + url;
        } else {
            outResult = "仅允许打开 HTTP(S) 链接。";
        }
    } else if (name == "next_track") {
        music_->NextTrack();
        outResult = "已切换下一曲。";
    } else if (name == "toggle_play_pause") {
        music_->TogglePause();
        outResult = music_->StatusLine();
    } else if (name == "play_music") {
        std::string query;
        std::vector<std::string> queries;
        try {
            const auto obj = Parse(json);
            query = String(obj, "query");
            if (const auto* qs = obj.Find("queries"); qs && qs->IsArray()) {
                for (const auto& q : qs->AsArray()) if (q.IsString()) queries.push_back(q.AsString());
            }
        } catch (...) {}
        if (query.empty() && queries.empty()) query = "飞行雪绒";
        if (!query.empty()) queries.insert(queries.begin(), query);
        // Search first synchronously and return summary to model; play first now.
        std::string err;
        auto tracks = music_->Search(queries.front(), 5, &err);
        if (!tracks.empty() && music_->Play(tracks.front(), &err)) {
            outResult = std::string("已开始播放《") + tracks.front().title + "》-" + tracks.front().artist;
            PostUiTask([this] { stage_->RequestAction("singing1", true); });
        } else {
            outResult = std::string("未能播放该歌曲：") + (err.empty() ? std::string("无可用音源") : err);
        }
    } else if (name == "musiclist") {
        std::string err;
        auto tracks = music_->Search("轻音乐", 8, &err);
        outResult = tracks.empty() ? ("曲库搜索不可用：" + err) : ("推荐曲目：" + tracks.front().title + "，可直接调用 play_music 播放它。");
    } else if (name == "inspect_screen") {
        outResult = "屏幕截图已就绪（当前模型轮次如需识图可在支持多模态的聊天窗口中附带截图）。";
    }
}

void DesktopApp::RefreshTrayMenu() {
    if (!tray_) return;
    std::vector<TrayMenuItem> items = {
        { "打开聊天 / 输入指令", MC_Chat },
        { "宠物动作", MC_Actions, false, true },
        { "◆ 待机", MC_ActIdle }, { "◆ 挥手", MC_ActWave }, { "◆ 开心", MC_ActHappy },
        { "◆ 跳跃", MC_ActJump }, { "◆ 无聊", MC_ActBoring }, { "◆ 玩耍", MC_ActPlay },
        { "◆ 转圈", MC_ActSpin }, { "◆ 唱歌", MC_ActSing },
        { "", 0 },
        { "音乐控制 ▸", MC_MusicMenu },
        { "◆ 暂停 / 继续", MC_MusicPause }, { "◆ 下一曲", MC_MusicNext },
        { "◆ 随机本地歌曲", MC_MusicRandom }, { "◆ 停止音乐", MC_MusicStop },
        { "", 0 },
        { "控制面板（设置 / 论坛 / 音乐）", MC_ControlPanel },
        { "留言墙社区", MC_Forum },
        { "拉海洛方块", MC_Game },
        { "低干扰游戏模式", MC_GameMode, gameMode_ },
        { "", 0 },
        { "生成一只雪豹", MC_SpawnLeopard },
        { "撒一把雪球", MC_SpawnSnowball },
        { "放一张沙发", MC_SpawnSofa },
        { "放一个音响", MC_SpawnSpeaker },
        { "清理桌面物件", MC_Cleanup },
        { "", 0 },
        { "鼠标穿透", MC_ToggleClickThrough, stage_ && stage_->IsClickThrough() },
        { "窗口置顶", MC_ToggleTopMost, stage_ && stage_->IsTopMost() },
        { "开机自动启动", MC_ToggleAutostart, IsAutostartEnabled() },
        { "重载动画资源", MC_ReloadAssets },
        { "检查更新", MC_CheckUpdate },
        { "打开数据目录", MC_OpenDataDir },
        { "退出", MC_Quit },
    };
    tray_->SetMenuItems(std::move(items));
}

void DesktopApp::ShowContextMenuAtCursor() {
    RefreshTrayMenu();
    if (!tray_ || !tray_->Window()) return;
    HMENU menu = CreatePopupMenu();
    // Build directly from current state for a clean native popup menu.
    auto append = [&](const wchar_t* text, int id, bool checked = false) {
        UINT flags = MF_STRING | (checked ? MF_CHECKED : 0);
        AppendMenuW(menu, flags, id, text);
    };
    append(L"打开聊天 / 输入指令", MC_Chat);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    append(L"待机", MC_ActIdle); append(L"挥手", MC_ActWave); append(L"开心", MC_ActHappy);
    append(L"跳跃", MC_ActJump); append(L"转圈", MC_ActSpin); append(L"唱歌", MC_ActSing);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    append(L"控制面板（设置 / 论坛 / 音乐）", MC_ControlPanel);
    append(L"拉海洛方块", MC_Game);
    append(L"鼠标穿透", MC_ToggleClickThrough, stage_->IsClickThrough());
    append(L"窗口置顶", MC_ToggleTopMost, stage_->IsTopMost());
    append(L"开机自动启动", MC_ToggleAutostart, IsAutostartEnabled());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    append(L"清理桌面物件", MC_Cleanup);
    append(L"检查更新", MC_CheckUpdate);
    append(L"退出飞行雪绒", MC_Quit);

    POINT pt {};
    GetCursorPos(&pt);
    HWND menuOwner = reinterpret_cast<HWND>(stage_->Window()->Hwnd());
    SetForegroundWindow(menuOwner);
    const int cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_NONOTIFY | TPM_RETURNCMD, pt.x, pt.y, 0, menuOwner, nullptr);
    DestroyMenu(menu);
    PostMessageW(menuOwner, WM_NULL, 0, 0);
    if (cmd > 0) HandleTrayCommand(cmd);
}

void DesktopApp::HandleTrayCommand(int id) {
    switch (id) {
    case MC_Chat: OpenBubbleOrChat(); break;
    case MC_ControlPanel: case MC_Settings: panel_->Open(0, settings_); break;
    case MC_Actions: panel_->Open(0, settings_); break;
    case MC_Forum:
        panel_->Open(2, settings_);
        break;
    case MC_MusicMenu: panel_->Open(3, settings_); break;
    case MC_ActIdle: stage_->RequestAction("idle", true); break;
    case MC_ActWave: stage_->RequestAction("wave", true); break;
    case MC_ActHappy: stage_->RequestAction("happy", true); break;
    case MC_ActJump: stage_->RequestAction("jumping", true); break;
    case MC_ActBoring: stage_->RequestAction("boring", true); break;
    case MC_ActPlay: stage_->RequestAction("play", true); break;
    case MC_ActSpin: stage_->RequestAction("spinning", true); break;
    case MC_ActSing: stage_->RequestAction("singing1", true); break;
    case MC_MusicPause: music_->TogglePause(); break;
    case MC_MusicNext: music_->NextTrack(); break;
    case MC_MusicStop: music_->Stop(); break;
    case MC_MusicRandom: {
        std::string err;
        music_->PlayRandomLocal(&err);
        if (!err.empty()) bubble_->ShowBubble(err, stage_->CenterX(), stage_->Position().second - 20, 3500);
        break;
    }
    case MC_Game: tetris_->Open(); break;
    case MC_GameMode: HandleHashCommand("游戏模式"); RefreshTrayMenu(); break;
    case MC_ToggleClickThrough: HandleHashCommand("穿透"); break;
    case MC_ToggleTopMost:
        stage_->SetTopMost(!stage_->IsTopMost());
        SaveSettings();
        break;
    case MC_ToggleAutostart: {
        std::string err;
        SetAutostartEnabled(!IsAutostartEnabled(), &err);
        break;
    }
    case MC_SpawnLeopard: worldObjects_->Spawn("雪豹", 1); break;
    case MC_SpawnSnowball: worldObjects_->Spawn("雪球", 8); break;
    case MC_SpawnSofa: worldObjects_->Spawn("沙发", 1); break;
    case MC_SpawnSpeaker: worldObjects_->Spawn("音响", 1); break;
    case MC_Cleanup: HandleHashCommand("清理"); break;
    case MC_ReloadAssets: HandleHashCommand("重载"); break;
    case MC_CheckUpdate: {
        bubble_->ShowBubble("正在检查更新…", stage_->CenterX(), stage_->Position().second - 20, 10000);
        std::thread([this]() {
            Aemeath::Application::UpdateService updater(http_, "0.2.0");
            const auto info = updater.Check(false);
            std::string msg = info.error.empty()
                ? (info.available ? ("发现新版本 " + info.latestTag + "！可在 GitHub Release 页面下载更新。") : ("当前已是最新版本（" + info.currentVersion + "）"))
                : info.error;
            PostUiTask([this, msg, url = info.releaseUrl, avail = info.available]() {
                DxMessageBox::Show(engine_, "检查更新", msg, 520.0f, 250.0f);
                if (avail && !url.empty()) {
                    ShellExecuteW(nullptr, L"open", Utf8ToWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
            });
        }).detach();
        break;
    }
    case MC_OpenDataDir:
        ShellExecuteW(nullptr, L"open", Aemeath::Core::Platform::UserPaths::Instance().Root().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case MC_Quit:
        quitting_ = true;
        PostQuitMessage(0);
        break;
    default:
        break;
    }
}

void DesktopApp::PlaySeAnimation(const std::filesystem::path& folderName, double seconds) {
    const auto folder = rescRoot_ / "GIF" / "SEanima" / folderName;
    auto files = ScanImageFiles(folder, 120);
    if (files.empty()) return;
    const auto anchor = stage_ ? stage_->Position() : std::make_pair(800, 500);
    DxWindowDesc desc;
    desc.name = "SeSequence";
    desc.width = 360; desc.height = 360;
    desc.x = anchor.first + 75 - 180;
    desc.y = anchor.second + 75 - 180;
    desc.layer = LayerSystemModal; desc.noActivate = true; desc.clickThrough = true;
    auto win = engine_->CreateDxWindow(desc);
    if (!win) return;
    if (stage_ && stage_->Window()) stage_->Window()->Show(false);
    const int delayMs = std::max(16, static_cast<int>((seconds * 1000.0) / files.size()));
    for (const auto& f : files) {
        DrawCanvas c(360, 360);
        auto sprite = engine_->ResourceFromFile(f, 0);
        if (sprite.has_value()) c.Sprite(*sprite, 0, 0, 360, 360, 1.0f, false, LayerSystemModal);
        win->Render(c);
        engine_->PumpEvents([](const fsdx_event&) {});
        Sleep(delayMs);
    }
    engine_->DestroyWindow(win);
    if (stage_ && stage_->Window()) { stage_->Window()->Show(true); stage_->RequestAction("idle", false); }
}

} // namespace Aemeath::Application
