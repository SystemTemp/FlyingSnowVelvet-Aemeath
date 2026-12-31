#pragma once

#include "Aemeath/Core/Game/LahaiTetris.h"
#include "Aemeath/Dx/DxEngine.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Aemeath::Application {
using namespace Aemeath::Core::Game;

using namespace Aemeath::Dx;
class TetrisWindow final {
public:
    std::function<void(const std::string& voiceTrigger)> onVoice;
    std::function<void(const std::string& relativeDir, bool interruptible)> onSoundDir;
    std::function<void(const std::string& keyword, const std::string& artist)> onRequestBgm;

    bool Initialize(std::shared_ptr<DxEngine> engine, const std::filesystem::path& avatarDir, const std::filesystem::path& stateDir);
    void Shutdown();
    void Open();
    void Close();
    bool IsOpen() const noexcept { return visible_; }

    void Tick(double dtSec);
    bool HandleEvent(const fsdx_event& ev);

private:
    void Render();
    void ApplyAction(int action);
    void LoadBest();
    void SaveBest();
    void LoadTips(const std::filesystem::path& tipFile);
    std::string RandomTip() const;
    Aemeath::Dx::Color ColorForCell(const std::string& kind, float brightness = 1.0f, int alpha = 255) const;

    std::shared_ptr<DxEngine> engine_;
    std::shared_ptr<DxWindow> window_;
    std::filesystem::path avatarDir_, stateDir_;
    LahaiTetris game_;
    bool visible_ { false };
    double flashTimer_ { 0.0 };
    int best_ { 0 };
    std::string tipText_ { "方向键移动，↑旋转，空格硬降，1-6释放技能" };
    std::vector<std::string> tips_;
    double tipTimer_ { 0.0 };
    double idleVoiceTimer_ { 45.0 };
    double idleChatCooldown_ { 0.0 };
    int heldAction_ { 0 };
    double repeatTimer_ { 0.0 };
};

} // namespace Aemeath::Application
