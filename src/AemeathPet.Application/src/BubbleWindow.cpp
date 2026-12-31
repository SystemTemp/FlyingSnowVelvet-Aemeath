#include "Aemeath/Application/BubbleWindow.h"

#include "Aemeath/Application/DxUi.h"
#include "Aemeath/Application/SystemIntegration.h"

#include <windows.h>

#include <algorithm>

namespace Aemeath::Application {
using Aemeath::Dx::Color;
using Aemeath::Dx::DrawCanvas;

namespace {

float MeasureTextWidth(const std::string& text, float fontSize) {
    // Approximate CJK=fontSize, ASCII=0.55*fontSize, cap to reasonable box.
    float w = 0.0f;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        std::size_t step = 1;
        bool cjk = false;
        if (c >= 0xF0) { step = 4; cjk = true; }
        else if (c >= 0xE0) { step = 3; cjk = true; }
        else if (c >= 0xC0) { step = 2; cjk = false; }
        w += cjk ? fontSize : fontSize * 0.55f;
        i += step;
    }
    return w;
}

} // namespace

bool BubbleWindow::Initialize(std::shared_ptr<DxEngine> engine) {
    engine_ = std::move(engine);
    DxWindowDesc b;
    b.name = "Bubble"; b.width = 420; b.height = 140;
    b.layer = LayerPetUi; b.topMost = true; b.toolWindow = true; b.noActivate = true; b.clickThrough = true;
    bubbleWin_ = engine_->CreateDxWindow(b);
    if (bubbleWin_) bubbleWin_->Show(false);

    DxWindowDesc in;
    in.name = "CommandInput"; in.width = 520; in.height = 380;
    in.layer = LayerPetUi; in.topMost = true; in.toolWindow = true; in.noActivate = false; in.clickThrough = false;
    inputWin_ = engine_->CreateDxWindow(in);
    if (inputWin_) inputWin_->Show(false);

    allHints_ = {
        { "雪豹", "[数量]", "在屏幕底部生成雪豹" },
        { "雪堆", "[数量]", "在屏幕底部放置雪堆" },
        { "雪球", "[数量]", "在屏幕底部生成雪球" },
        { "沙发", "[数量]", "在屏幕上放置沙发" },
        { "沙发重力", "", "开关沙发重力影响" },
        { "摩托", "[数量]", "在屏幕上放置摩托" },
        { "闹钟", "[时 分 秒|分 秒|秒]", "放置倒计时闹钟（默认30秒）" },
        { "闹钟重力", "", "开关闹钟重力影响" },
        { "音响", "[数量]", "在屏幕上放置音响" },
        { "音响重力", "", "开关音响重力影响" },
        { "清理", "", "清理其余游戏物体" },
        { "游戏", "[打开/关闭/列表]", "打开拉海洛方块游戏" },
        { "拉海洛方块", "", "直接开始拉海洛方块" },
        { "音乐", "[歌名/暂停/下一首]", "搜索并播放音乐或控制播放" },
        { "穿透", "", "切换鼠标点击穿透" },
        { "游戏模式", "", "低干扰游戏模式开关" },
        { "记忆", "[清空]", "查看或清空聊天记忆" },
        { "退出", "", "退出飞行雪绒" },
    };
    return bubbleWin_ != nullptr && inputWin_ != nullptr;
}

void BubbleWindow::Shutdown() {
    bubbleWin_.reset();
    inputWin_.reset();
}

void BubbleWindow::ShowBubble(const std::string& text, float petAnchorX, float petAnchorY, int durationMs) {
    bubbleText_ = text;
    petX_ = petAnchorX; petY_ = petAnchorY;
    bubbleVisible_ = true;
    bubbleExpiresAt_ = GetTickCount64() + static_cast<ULONGLONG>(std::max(1000, durationMs));
    RenderBubble();
}

void BubbleWindow::AppendBubbleStream(const std::string& fullText, float petAnchorX, float petAnchorY) {
    bubbleText_ = fullText;
    petX_ = petAnchorX; petY_ = petAnchorY;
    bubbleVisible_ = true;
    bubbleExpiresAt_ = GetTickCount64() + 8000;
    RenderBubble();
}

void BubbleWindow::HideBubble() {
    bubbleVisible_ = false;
    bubbleText_.clear();
    if (bubbleWin_) bubbleWin_->Show(false);
}

void BubbleWindow::RenderBubble() {
    if (!bubbleWin_ || bubbleText_.empty()) { HideBubble(); return; }
    const int W = 420, H = 160;
    DrawCanvas c(W, H);
    // Soft pink-white bubble card with pointer triangle at bottom center.
    c.GradientRect(4, 4, W - 8, H - 28, Color::Rgba(255, 248, 252, 242), Color::Rgba(255, 232, 243, 242), W - 8, H - 24, 14.0f, LayerPetUi);
    c.Rect(4, 4, W - 8, H - 28, Color::Rgba(0, 0, 0, 0), Color::Rgba(245, 155, 195, 200), 1.4f, 14.0f, LayerPetUi);
    c.Text(bubbleText_, 18, 12, W - 36, H - 48, 14.5f, Color::Rgba(80, 42, 68), 0x1000, false, {}, LayerPetUi);

    if (bubbleWin_->Width() != W || bubbleWin_->Height() != H) {
        bubbleWin_->SetGeometry(static_cast<int>(petX_) - W / 2 + 75, static_cast<int>(petY_) - H - 6, W, H);
    } else {
        const auto pos = bubbleWin_->Position();
        bubbleWin_->SetGeometry(static_cast<int>(petX_) - W / 2 + 75, static_cast<int>(petY_) - H - 6);
        (void)pos;
    }
    if (!bubbleWin_->Visible()) bubbleWin_->Show(true);
    bubbleWin_->Render(c);
}

void BubbleWindow::UpdatePosition(float petAnchorX, float petAnchorY) {
    petX_ = petAnchorX; petY_ = petAnchorY;
    if (bubbleVisible_) RenderBubble();
    if (inputVisible_) RenderInput();
}

void BubbleWindow::ShowInput(float petAnchorX, float petAnchorY) {
    petX_ = petAnchorX; petY_ = petAnchorY;
    inputVisible_ = true;
    BuildHints();
    RenderInput();
    if (inputWin_) inputWin_->Activate();
    if (onFocusChanged) onFocusChanged();
}

void BubbleWindow::ToggleInput(float petAnchorX, float petAnchorY) {
    if (inputVisible_) HideInput();
    else ShowInput(petAnchorX, petAnchorY);
}

void BubbleWindow::HideInput() {
    inputVisible_ = false;
    imeText_.clear();
    if (inputWin_) inputWin_->Show(false);
}

void BubbleWindow::BuildHints() {
    filteredHints_.clear();
    std::string query = inputText_;
    if (!query.empty() && query.front() == '#') query = query.substr(1);
    for (const auto& h : allHints_) {
        if (query.empty() || h.name.find(query) != std::string::npos || h.desc.find(query) != std::string::npos) {
            filteredHints_.push_back(h);
        }
        if (filteredHints_.size() >= 6) break;
    }
}

void BubbleWindow::RenderInput() {
    if (!inputWin_) return;
    BuildHints();
    const bool showHints = !inputText_.empty() && inputText_.front() == '#' && !filteredHints_.empty();
    const int H = showHints ? std::min(370, 80 + static_cast<int>(filteredHints_.size()) * 44 + 44) : 92;
    if (inputWin_->Height() != H) {
        inputWin_->SetGeometry(static_cast<int>(petX_) - 180, static_cast<int>(petY_) + 170 - H, 520, H);
    }
    const int W = 520;
    DrawCanvas c(W, H);
    c.Rect(2, 2, W - 4, 86, Color::Rgba(34, 28, 50, 248), Color::Rgba(255, 150, 198, 220), 1.6f, 12.0f, LayerPetUi);
    c.Text("/", 16, 16, 28, 32, 22, Color::Rgba(255, 150, 198), 0, true, {}, LayerPetUi);
    std::string shown = inputText_;
    if (!imeText_.empty()) shown += "|" + imeText_ + "|";
    else shown += "|";
    if (inputText_.empty() && imeText_.empty()) {
        c.Text("聊天输入文字 · /执行命令 · #打开指令菜单", 44, 18, W - 70, 34, 13, Color::Rgba(170, 160, 190), 0, false, {}, LayerPetUi);
    } else {
        c.Text(shown, 44, 16, W - 70, 40, 16, Color::Rgba(255, 245, 250), 0x1000, false, {}, LayerPetUi);
    }
    c.Text("Enter 发送    Esc 关闭", 44, 60, W - 70, 22, 11.5f, Color::Rgba(175, 162, 195), 0, false, {}, LayerPetUi);

    if (showHints) {
        const int baseY = 98;
        for (std::size_t i = 0; i < filteredHints_.size(); ++i) {
            const auto& h = filteredHints_[i];
            const int y = baseY + static_cast<int>(i) * 42;
            c.Rect(10, y, W - 20, 38, Color::Rgba(255, 255, 255, i == 0 ? 28 : 12), {}, 0, 6.0f, LayerPetUi);
            c.Text("#" + h.name, 18, y + 6, 160, 26, 14, Color::Rgba(255, 170, 205), 0, true, {}, LayerPetUi);
            c.Text(h.usage + "  " + h.desc, 190, y + 8, W - 210, 24, 12, Color::Rgba(220, 208, 232), 0, false, {}, LayerPetUi);
        }
    }

    inputWin_->SetImePosition(44, 56);
    inputWin_->Render(c);
}

void BubbleWindow::Tick() {
    if (bubbleVisible_ && GetTickCount64() >= bubbleExpiresAt_) HideBubble();
}

bool BubbleWindow::HandleEvent(const fsdx_event& ev) {
    if (inputWin_ && ev.window == inputWin_->Handle()) {
        switch (ev.type) {
        case FSDX_EVENT_TEXT_INPUT:
            if (ev.codepoint >= 0x20) {
                inputText_ += Utf8FromCodepoint(ev.codepoint);
                RenderInput();
            }
            return true;
        case FSDX_EVENT_IME_COMPOSITION:
            imeText_ += Utf8FromCodepoint(ev.codepoint);
            RenderInput();
            return true;
        case FSDX_EVENT_IME_END:
            imeText_.clear();
            RenderInput();
            return true;
        case FSDX_EVENT_KEY_PRESS: {
            if (ev.key == VK_ESCAPE) { HideInput(); return true; }
            if (ev.key == VK_RETURN) {
                std::string cmd = inputText_;
                while (!cmd.empty() && (cmd.front() == ' ')) cmd.erase(cmd.begin());
                HideInput();
                inputText_.clear();
                if (!cmd.empty()) {
                    if (cmd.front() == '/') { if (onSubmitCommand) onSubmitCommand(cmd.substr(1)); }
                    else if (cmd.front() == '#') { if (onSubmitHash) onSubmitHash(cmd.substr(1)); }
                    else if (onSubmitChat) onSubmitChat(cmd);
                }
                return true;
            }
            if (ev.key == VK_BACK) {
                if (!inputText_.empty()) {
                    std::size_t n = inputText_.size() - 1;
                    while (n > 0 && (static_cast<unsigned char>(inputText_[n]) & 0xC0) == 0x80) --n;
                    inputText_.erase(n);
                }
                RenderInput();
                return true;
            }
            return true;
        }
        case FSDX_EVENT_CLOSE:
            HideInput();
            return true;
        default:
            return false;
        }
    }
    return false;
}

} // namespace Aemeath::Application
