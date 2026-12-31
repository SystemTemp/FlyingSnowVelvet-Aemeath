#pragma once

#include "Aemeath/Dx/DxEngine.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Aemeath::Application {

using namespace Aemeath::Dx;
// Combined pet bubble + input bar (supports IME text input, slash commands and hash command hints).
class BubbleWindow final {
public:
    std::function<void(const std::string& text)> onSubmitChat;
    std::function<void(const std::string& text)> onSubmitHash;
    std::function<void(const std::string& text)> onSubmitCommand;
    std::function<void()> onFocusChanged;

    bool Initialize(std::shared_ptr<DxEngine> engine);
    void Shutdown();

    // Non-editing speech bubble above the pet.
    void ShowBubble(const std::string& text, float petAnchorX, float petAnchorY, int durationMs = 4500);
    void AppendBubbleStream(const std::string& fullText, float petAnchorX, float petAnchorY);
    void HideBubble();

    // Toggle interactive input bar (activates window for IME typing).
    void ShowInput(float petAnchorX, float petAnchorY);
    void ToggleInput(float petAnchorX, float petAnchorY);
    void HideInput();
    [[nodiscard]] bool IsInputOpen() const noexcept { return inputVisible_; }
    [[nodiscard]] bool IsBubbleVisible() const noexcept { return bubbleVisible_; }

    void UpdatePosition(float petAnchorX, float petAnchorY);
    void Tick();
    bool HandleEvent(const fsdx_event& ev);

private:
    struct HintItem { std::string name, usage, desc; };
    void RenderBubble();
    void RenderInput();
    void BuildHints();

    std::shared_ptr<DxEngine> engine_;
    std::shared_ptr<DxWindow> bubbleWin_;
    std::shared_ptr<DxWindow> inputWin_;

    std::string bubbleText_, imeText_;
    float petX_ { 0 }, petY_ { 0 };
    bool bubbleVisible_ { false }, inputVisible_ { false };
    std::uint64_t bubbleExpiresAt_ { 0 };
    std::string inputText_;
    std::vector<HintItem> allHints_, filteredHints_;
};

} // namespace Aemeath::Application
