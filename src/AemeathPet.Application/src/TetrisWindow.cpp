#include "Aemeath/Application/TetrisWindow.h"

#include "Aemeath/Core/Platform/Utf8.h"
#include "Aemeath/Dx/DrawCanvas.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <random>

namespace Aemeath::Application {

using namespace Aemeath::Dx;
namespace {

constexpr int kDesignW = 980;
constexpr int kDesignH = 800;
constexpr int kMinW = 600;
constexpr int kMinH = 480;

enum ActionId {
    ActNone = 0,
    ActLeft = 1,
    ActRight = 2,
    ActSoftDrop = 3,
    ActRotate = 4,
    ActHardDrop = 5,
    ActTogglePause = 6,
    ActClose = 7,
};

void DrawCard(DrawCanvas& c, float x, float y, float w, float h, const std::string& heading = {}) {
    c.Rect(x, y, w, h, Color::Rgba(255, 255, 255, 12), Color::Rgba(255, 180, 220, 35), 1.0f, 10.0f);
    if (!heading.empty()) c.Text(heading, x + 12, y + 8, w - 24, 22, 14, Color::Rgba(255, 180, 215), 0, true);
}

void DrawButton(DrawCanvas& c, const std::string& label, float x, float y, float w, float h, bool primary = false, bool active = false) {
    if (primary || active) {
        c.GradientRect(x, y, w, h, Color::Rgba(255, 136, 180), Color::Rgba(185, 120, 255), x + w, y, 8.0f);
    } else {
        c.Rect(x, y, w, h, Color::Rgba(78, 68, 102, 245), Color::Rgba(255, 255, 255, 30), 1.0f, 8.0f);
    }
    c.Text(label, x, y, w, h, 14, Color::Rgba(250, 245, 252), 0x0004 | 0x0080, primary || active);
}

} // namespace

bool TetrisWindow::Initialize(std::shared_ptr<DxEngine> engine, const std::filesystem::path& avatarDir, const std::filesystem::path& stateDir) {
    engine_ = std::move(engine);
    avatarDir_ = avatarDir;
    stateDir_ = stateDir;
    DxWindowDesc desc;
    desc.name = "LahaiTetris";
    desc.width = kDesignW; desc.height = kDesignH;
    desc.x = 120; desc.y = 60;
    desc.topMost = true; desc.toolWindow = false; desc.noActivate = false; desc.clickThrough = false;
    desc.layer = LayerDialog;
    window_ = engine_->CreateDxWindow(desc);
    if (!window_) return false;
    window_->Show(false);
    LoadBest();
    LoadTips(avatarDir.parent_path() / "text" / "tips.txt");

    game_.onVoiceTrigger = [this](const std::string& ev) {
        if (ev == "game_over") tipText_ = "游戏结束！按 Enter 或点击「再来一局」重新开始。";
        else if (ev == "score_1000") tipText_ = "分数达到 1000！雪绒为你鼓掌~";
        else if (ev == "score_5000") tipText_ = "分数突破 5000，节奏越来越棒了！";
        else if (ev == "score_10000") tipText_ = "破万啦！继续冲击爱弥斯的 915800 纪录！";
        else if (ev == "break_record") tipText_ = "破纪录啦！你超越了爱弥斯的 915800 分！";
        else if (ev == "level_up") tipText_ = "等级提升！方块下落速度加快了。";
        else if (ev == "combo_over_five") tipText_ = "连击超过五！超厉害的~";
        else if (ev == "skill_cast") flashTimer_ = 0.55;
        if (onVoice) onVoice(ev);
    };
    game_.onSkillSound = [this](int slot, bool success) {
        static const char* names[6] = { "爱弥斯", "达妮娅", "莫宁", "千咲", "琳奈", "西格莉卡" };
        if (slot < 1 || slot > 6) return;
        if (onSoundDir) onSoundDir(std::string(success ? "技能释放/" : "技能释放失败/") + names[slot - 1], false);
    };
    return true;
}

void TetrisWindow::Shutdown() {
    SaveBest();
    if (window_ && engine_) engine_->DestroyWindow(window_);
    window_.reset();
}

void TetrisWindow::LoadBest() {
    std::ifstream in(stateDir_ / "lahai_best.txt");
    int best = 0;
    if (in >> best) best_ = best;
}

void TetrisWindow::SaveBest() {
    std::error_code ec;
    std::filesystem::create_directories(stateDir_, ec);
    std::ofstream out(stateDir_ / "lahai_best.txt", std::ios::trunc);
    out << std::max(best_, game_.BestScore());
}

void TetrisWindow::LoadTips(const std::filesystem::path& tipFile) {
    tips_.clear();
    std::ifstream in(tipFile);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) tips_.push_back(line);
    }
}

std::string TetrisWindow::RandomTip() const {
    if (tips_.empty()) return "方向键移动，↑旋转，空格硬降，1-6释放技能";
    static std::mt19937 rng(GetTickCount());
    return tips_[rng() % tips_.size()];
}

void TetrisWindow::Open() {
    if (!window_) return;
    best_ = std::max(best_, game_.BestScore());
    visible_ = true;
    heldAction_ = ActNone;
    window_->Show(true);
    window_->Activate();
    if (game_.GameOver() || game_.AwaitingStart()) {
        game_.Reset(true);
        game_.Start();
        tipText_ = RandomTip();
        tipTimer_ = 18.0;
    }
    idleVoiceTimer_ = 40.0;
    if (onVoice) onVoice("open_lahai_tetris");
    if (onRequestBgm) onRequestBgm("星际穿跃", "鸣潮先约电台");
    Render();
}

void TetrisWindow::Close() {
    if (!visible_) return;
    visible_ = false;
    heldAction_ = ActNone;
    if (window_) window_->Show(false);
    SaveBest();
}

void TetrisWindow::ApplyAction(int action) {
    switch (action) {
    case ActLeft: game_.MoveLeft(); break;
    case ActRight: game_.MoveRight(); break;
    case ActSoftDrop: game_.SoftDrop(); break;
    case ActRotate: game_.Rotate(1); break;
    case ActHardDrop: game_.HardDrop(); break;
    case ActTogglePause:
        if (game_.GameOver()) {
            game_.Reset(true);
            game_.Start();
            tipText_ = "新的一局开始啦！";
        } else if (game_.AwaitingStart()) {
            game_.Start();
        } else if (game_.Paused()) {
            game_.Resume();
        } else {
            game_.Pause();
        }
        break;
    case ActClose: Close(); break;
    default: break;
    }
}

bool TetrisWindow::HandleEvent(const fsdx_event& ev) {
    if (!window_ || ev.window != window_->Handle()) return false;
    if (ev.type == FSDX_EVENT_CLOSE) { Close(); return true; }
    if (ev.type == FSDX_EVENT_WINDOW_MOVED || ev.type == FSDX_EVENT_DPI_CHANGED || ev.type == FSDX_EVENT_REPAINT) {
        if (visible_) Render();
        return true;
    }
    if (ev.type == FSDX_EVENT_KEY_RELEASE) {
        switch (ev.key) {
        case VK_LEFT: if (heldAction_ == ActLeft) heldAction_ = ActNone; break;
        case VK_RIGHT: if (heldAction_ == ActRight) heldAction_ = ActNone; break;
        case VK_DOWN: if (heldAction_ == ActSoftDrop) heldAction_ = ActNone; break;
        default: break;
        }
        return true;
    }
    if (ev.type == FSDX_EVENT_KEY_PRESS && visible_) {
        const bool autoRepeat = (ev.flags & FSDX_EVENT_FLAG_AUTO_REPEAT) != 0;
        int act = ActNone;
        switch (ev.key) {
        case VK_LEFT: act = ActLeft; break;
        case VK_RIGHT: act = ActRight; break;
        case VK_DOWN: act = ActSoftDrop; break;
        case VK_UP: case 'X': if (!autoRepeat) game_.Rotate(1); break;
        case 'Z': if (!autoRepeat) game_.Rotate(-1); break;
        case VK_SPACE: if (!autoRepeat) game_.HardDrop(); break;
        case VK_RETURN: if (!autoRepeat) ApplyAction(ActTogglePause); break;
        case 'P': if (!autoRepeat) ApplyAction(ActTogglePause); break;
        case VK_ESCAPE: Close(); return true;
        case '1': case '2': case '3': case '4': case '5': case '6':
            if (!autoRepeat) game_.TriggerSkill(ev.key - '0');
            break;
        default: return true;
        }
        if (act != ActNone) {
            ApplyAction(act);
            heldAction_ = act;
            repeatTimer_ = 0.18;
        }
        Render();
        return true;
    }
    if (ev.type == FSDX_EVENT_POINTER_RELEASE) {
        heldAction_ = ActNone;
        return true;
    }
    if (ev.type == FSDX_EVENT_POINTER_PRESS && visible_) {
        const float sx = window_->Width() > 0 ? static_cast<float>(window_->Width()) / kDesignW : 1.0f;
        const float sy = window_->Height() > 0 ? static_cast<float>(window_->Height()) / kDesignH : 1.0f;
        const float x = static_cast<float>(ev.x) / std::max(0.1f, sx);
        const float y = static_cast<float>(ev.y) / std::max(0.1f, sy);
        int act = ActNone;
        if (x >= 26 && x <= 136 && y >= 592 && y <= 632) act = ActLeft;
        else if (x >= 142 && x <= 252 && y >= 592 && y <= 632) act = ActRight;
        else if (x >= 26 && x <= 136 && y >= 640 && y <= 680) act = ActSoftDrop;
        else if (x >= 142 && x <= 252 && y >= 640 && y <= 680) act = ActHardDrop;
        else if (x >= 22 && x <= 258 && y >= 276 && y <= 312) act = ActTogglePause;
        else if (x >= 22 && x <= 258 && y >= 320 && y <= 354) act = ActClose;
        else if (x >= 670 && x <= 958 && y >= 180 && y < 180 + 6 * 74) {
            const int slot = static_cast<int>((y - 180) / 74) + 1;
            if (slot >= 1 && slot <= 6) game_.TriggerSkill(slot);
        } else if (x >= (kDesignW - 145) && y <= 55) {
            act = ActClose;
        }
        if (act != ActNone) {
            ApplyAction(act);
            if (act == ActLeft || act == ActRight || act == ActSoftDrop) {
                heldAction_ = act;
                repeatTimer_ = 0.18;
            }
        }
        Render();
        return true;
    }
    return false;
}

void TetrisWindow::Tick(double dtSec) {
    if (!visible_) return;
    if (flashTimer_ > 0) flashTimer_ = std::max(0.0, flashTimer_ - dtSec);
    if (heldAction_ != ActNone) {
        repeatTimer_ -= dtSec;
        while (repeatTimer_ <= 0.0) {
            ApplyAction(heldAction_);
            repeatTimer_ += 0.065;
        }
    }
    const bool active = !game_.Paused() && !game_.GameOver() && !game_.AwaitingStart();
    if (active) {
        tipTimer_ -= dtSec;
        if (tipTimer_ <= 0.0) {
            tipTimer_ = 18.0;
            tipText_ = RandomTip();
        }
        idleChatCooldown_ = std::max(0.0, idleChatCooldown_ - dtSec);
        idleVoiceTimer_ -= dtSec;
        if (idleVoiceTimer_ <= 0.0) {
            idleVoiceTimer_ = 50.0 + static_cast<double>(GetTickCount() % 35);
            if (idleChatCooldown_ <= 0.0) {
                idleChatCooldown_ = 35.0;
                if (onVoice) onVoice("idle_chat");
            }
        }
    }
    game_.Tick(dtSec);
    Render();
}

Color TetrisWindow::ColorForCell(const std::string& kind, float brightness, int alpha) const {
    int r = 180, g = 180, b = 180;
    if (kind == "A") { r = 255; g = 120; b = 126; }
    else if (kind == "B") { r = 255; g = 174; b = 90; }
    else if (kind == "C") { r = 255; g = 221; b = 96; }
    else if (kind == "D") { r = 153; g = 229; b = 118; }
    else if (kind == "E") { r = 100; g = 216; b = 196; }
    else if (kind == "F") { r = 108; g = 164; b = 255; }
    else if (kind == "G") { r = 191; g = 127; b = 255; }
    else if (kind == "SCISSOR") { r = 196; g = 54; b = 120; }
    else if (kind == "SUN") { r = 255; g = 215; b = 90; }
    r = static_cast<int>(std::min(255.0f, r * brightness));
    g = static_cast<int>(std::min(255.0f, g * brightness));
    b = static_cast<int>(std::min(255.0f, b * brightness));
    return Color::Rgba(r, g, b, alpha);
}

void TetrisWindow::Render() {
    if (!window_) return;
    const int renderW = std::max(kMinW, window_->Width());
    const int renderH = std::max(kMinH, window_->Height());
    DrawCanvas c(renderW, renderH);
    c.GradientRect(0, 0, static_cast<float>(renderW), static_cast<float>(renderH),
        Color::Rgba(28, 24, 46), Color::Rgba(46, 26, 58), static_cast<float>(renderW), static_cast<float>(renderH), 12.0f, 0);

    const float sx = static_cast<float>(renderW) / kDesignW;
    const float sy = static_cast<float>(renderH) / kDesignH;
    c.PushTransform(sx, 0.0f, 0.0f, sy, 0.0f, 0.0f);

    c.Text("拉海洛方块  ·  LAHAI TETRIS", 28, 20, 640, 36, 24, Color::Rgba(255, 205, 225), 0, true);
    c.Text("× 关闭 (Esc)", kDesignW - 140, 22, 120, 30, 14, Color::Rgba(230, 200, 220), 2);

    const int bx = 290, by = 44, cell = 35;
    c.Rect(bx - 8, by - 8, kBoardW * cell + 16, kBoardH * cell + 16, Color::Rgba(16, 15, 28, 240), Color::Rgba(255, 160, 205, 120), 2.0f, 10.0f);
    for (int y = 0; y < kBoardH; ++y) {
        for (int x = 0; x < kBoardW; ++x) {
            const auto& cellVal = game_.BoardRef()[y][x];
            if (cellVal.empty()) {
                c.Rect(bx + x * cell + 1, by + y * cell + 1, cell - 2, cell - 2, Color::Rgba(32, 30, 50, 120));
            } else {
                c.Rect(bx + x * cell + 2, by + y * cell + 2, cell - 4, cell - 4, ColorForCell(cellVal), Color::Rgba(255, 255, 255, 70), 1.0f, 5.0f);
                c.Rect(bx + x * cell + 5, by + y * cell + 5, cell - 10, 5, Color::Rgba(255, 255, 255, 80), {}, 0, 2.0f);
            }
        }
    }

    if (!game_.GameOver() && !game_.AwaitingStart()) {
        const auto ghost = game_.GhostPiece();
        for (const auto& [gx, gy] : ghost.Cells()) {
            if (gy >= 0) c.Rect(bx + gx * cell + 3, by + gy * cell + 3, cell - 6, cell - 6, Color::Rgba(0, 0, 0, 0), ColorForCell(ghost.kind, 0.9f, 110), 1.5f, 5.0f);
        }
        for (const auto& [gx, gy] : game_.Current().Cells()) {
            if (gy >= 0) {
                c.Rect(bx + gx * cell + 2, by + gy * cell + 2, cell - 4, cell - 4, ColorForCell(game_.Current().kind, 1.15f), Color::Rgba(255, 255, 255, 150), 1.2f, 5.0f);
            }
        }
    }

    auto labelVal = [&](const char* label, const std::string& val, int yPos) {
        c.Text(label, 26, yPos, 220, 20, 13, Color::Rgba(200, 185, 215), 0);
        c.Text(val, 26, yPos + 20, 220, 30, 22, Color::Rgba(255, 240, 248), 0, true);
    };
    DrawCard(c, 20, 62, 240, 200);
    labelVal("分数 SCORE", std::to_string(game_.Score()), 72);
    labelVal("最高纪录 BEST", std::to_string(std::max(best_, game_.BestScore())), 128);
    c.Text("等级 " + std::to_string(game_.Level()) + "   消行 " + std::to_string(game_.Lines()) + "   连击 " + std::to_string(game_.Combo()), 26, 192, 230, 24, 13.5f, Color::Rgba(255, 195, 220), 0, true);
    c.Text("目标：爱弥斯纪录 915800", 26, 220, 230, 24, 12, Color::Rgba(190, 175, 210), 0);

    DrawButton(c, game_.GameOver() ? "再来一局 (Enter)" : (game_.Paused() ? "继续 (P)" : "暂停 (P)"), 22, 276, 236, 36, true, heldAction_ == ActTogglePause);
    DrawButton(c, "退出游戏 (Esc)", 22, 320, 236, 34);

    DrawCard(c, 20, 376, 240, 160, "下一个");
    const int nx = 110, ny = 424, nc = 24;
    for (const auto& [px, py] : game_.Next().Cells()) {
        c.Rect(nx + (px - 5) * nc, ny + (py - 1) * nc, nc - 3, nc - 3, ColorForCell(game_.Next().kind), {}, 0, 4.0f);
    }

    DrawCard(c, 20, 560, 240, 200, "操作");
    DrawButton(c, "← 左移", 26, 592, 110, 40, false, heldAction_ == ActLeft);
    DrawButton(c, "右移 →", 142, 592, 110, 40, false, heldAction_ == ActRight);
    DrawButton(c, "软降 ↓", 26, 640, 110, 40, false, heldAction_ == ActSoftDrop);
    DrawButton(c, "硬降 (Space)", 142, 640, 110, 40, false, heldAction_ == ActHardDrop);
    c.Text("↑/X 正旋  Z 逆转\n长按方向键可连续移动\n1~6 或点右侧释放技能", 26, 692, 224, 66, 12, Color::Rgba(205, 190, 220), 0);

    DrawCard(c, 670, 62, 288, 105, "拉海洛技能");
    c.Text("空格直降与消行可减少技能CD", 682, 92, 268, 24, 12, Color::Rgba(200, 185, 215), 0);
    c.Text("释放技能后下次CD递增10%", 682, 118, 268, 24, 12, Color::Rgba(200, 185, 215), 0);
    const int skY0 = 180;
    static const char* roleNames[6] = { "爱弥斯", "达妮娅", "莫宁", "千咲", "琳奈", "西格莉卡" };
    for (int i = 0; i < 6; ++i) {
        const auto& sk = game_.Skills()[i];
        const int sy = skY0 + i * 74;
        const bool ready = game_.SkillReady(i + 1);
        c.Rect(676, sy, 282, 66, Color::Rgba(255, 255, 255, ready ? 24 : 10), ready ? Color::Rgba(255, 165, 205, 160) : Color::Rgba(120, 110, 140, 80), 1.2f, 10.0f);
        const auto avatar = avatarDir_ / Aemeath::Core::Platform::Utf8Path(sk.avatarFile);
        auto sprite = engine_->ResourceFromFile(avatar, 0);
        if (sprite.has_value()) c.Sprite(*sprite, 682, sy + 7, 52, 52, ready ? 1.0f : 0.45f);
        c.Text(std::to_string(sk.slot) + ". " + roleNames[i] + " · " + sk.name, 746, sy + 6, 204, 24, 13.5f, ready ? Color::Rgba(255, 225, 238) : Color::Rgba(160, 150, 170), 0, true);
        if (sk.remaining > 0.0) {
            const std::string status = "冷却 " + std::to_string(static_cast<int>(std::ceil(sk.remaining))) + "s";
            const float ratio = static_cast<float>(std::max(0.0, 1.0 - sk.remaining / std::max(1.0, sk.currentCooldown)));
            c.Rect(746, sy + 48, 200, 6, Color::Rgba(255, 255, 255, 40), {}, 0, 3.0f);
            c.Rect(746, sy + 48, 200 * ratio, 6, Color::Rgba(255, 140, 190), {}, 0, 3.0f);
            c.Text(status, 746, sy + 28, 200, 20, 12, Color::Rgba(185, 165, 200), 0);
        } else {
            c.Text("就绪 · 点击释放", 746, sy + 28, 200, 20, 12, Color::Rgba(160, 240, 190), 0);
        }
    }

    c.Line(bx - 8, by + 6 * cell, bx + kBoardW * cell + 8, by + 6 * cell, Color::Rgba(255, 110, 140, 90), 1.2f);
    if (flashTimer_ > 0) {
        c.Rect(bx, by, kBoardW * cell, kBoardH * cell, Color::Rgba(255, 180, 230, static_cast<int>(90 * flashTimer_)), {}, 0, 8.0f);
    }
    if (game_.GameOver() || game_.AwaitingStart() || game_.Paused()) {
        c.Rect(bx + 30, by + 280, kBoardW * cell - 60, 130, Color::Rgba(24, 20, 38, 235), Color::Rgba(255, 160, 205), 1.5f, 12.0f);
        const char* msg = game_.GameOver() ? "游戏结束" : (game_.AwaitingStart() ? "准备开始" : "已暂停");
        c.Text(msg, bx + 30, by + 296, kBoardW * cell - 60, 40, 26, Color::Rgba(255, 210, 228), 0x0004, true);
        c.Text(game_.GameOver() ? "按 Enter 再来一局 · Esc 返回桌面" : "按 P 或 Enter 继续 · Esc 返回桌面", bx + 30, by + 350, kBoardW * cell - 60, 28, 14, Color::Rgba(215, 200, 225), 0x0004);
    }

    c.Text(tipText_, bx, 758, 670, 30, 14, Color::Rgba(255, 205, 225), 0);
    c.PopTransform();
    window_->Render(c);
}

} // namespace Aemeath::Application
