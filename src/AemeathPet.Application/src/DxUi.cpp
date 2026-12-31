#include "Aemeath/Application/DxUi.h"

#include "Aemeath/Application/SystemIntegration.h"
#include "Aemeath/Core/Platform/Utf8.h"

#include <windows.h>

#include <algorithm>
#include <cstring>

namespace Aemeath::Application {
namespace {

const Aemeath::Dx::Color kBg1 = Aemeath::Dx::Color::Rgba(40, 34, 54, 246);
const Aemeath::Dx::Color kBg2 = Aemeath::Dx::Color::Rgba(30, 27, 44, 248);
const Aemeath::Dx::Color kAccentA = Aemeath::Dx::Color::Rgba(255, 136, 180, 245);
const Aemeath::Dx::Color kAccentB = Aemeath::Dx::Color::Rgba(185, 120, 255, 235);
const Aemeath::Dx::Color kTextMain = Aemeath::Dx::Color::Rgba(250, 245, 252, 255);
const Aemeath::Dx::Color kTextDim = Aemeath::Dx::Color::Rgba(185, 178, 205, 235);
const Aemeath::Dx::Color kInputBg = Aemeath::Dx::Color::Rgba(58, 50, 78, 245);

std::string OpenClipboardText() {
    if (!OpenClipboard(nullptr)) return {};
    std::string out;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        auto* ptr = static_cast<const wchar_t*>(GlobalLock(h));
        if (ptr) out = Aemeath::Core::Platform::WideToUtf8(ptr);
        GlobalUnlock(h);
    }
    CloseClipboard();
    return out;
}

bool InRect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= x + w && py >= y && py <= y + h;
}

} // namespace

std::string Utf8FromCodepoint(std::uint32_t cp) {
    std::string out;
    if (cp <= 0x7F) out.push_back(static_cast<char>(cp));
    else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

std::string EncodeUtf8Wide(const std::wstring& w) {
    return Aemeath::Core::Platform::WideToUtf8(w);
}

PanelController::PanelController(std::shared_ptr<DxWindow> window) : window_(std::move(window)) {
    if (window_) {
        w_ = window_->Width();
        h_ = window_->Height();
        visible_ = window_->Visible();
    }
}

void PanelController::Show(bool visible) {
    visible_ = visible;
    if (!window_) return;
    window_->Show(visible);
    if (visible) {
        window_->Activate();
        BeginFrame();
        EndFrame();
    }
}

void PanelController::MoveTo(int x, int y) {
    if (window_) window_->SetGeometry(x, y, w_, h_);
}

void PanelController::Resize(int w, int h) {
    w_ = w; h_ = h;
    if (window_) window_->SetGeometry(window_->Position().first, window_->Position().second, w, h);
}

void PanelController::SetValue(const std::string& id, const std::string& val) { values_[id] = val; }

std::string PanelController::Value(const std::string& id) const {
    const auto it = values_.find(id);
    return it == values_.end() ? std::string{} : it->second;
}

void PanelController::BeginFrame() {
    items_.clear();
}

void PanelController::Button(const std::string& id, const std::string& label, float x, float y, float w, float h,
    bool primary, bool enabled, bool toggled) {
    DrawItem item;
    item.type = 2; item.id = id; item.text = label;
    item.x = x; item.y = y; item.w = w; item.h = h;
    item.primary = primary; item.enabled = enabled; item.toggled = toggled;
    items_.push_back(std::move(item));
}

void PanelController::TextBox(const std::string& id, float x, float y, float w, float h,
    const std::string& placeholder, bool multiline, bool password) {
    DrawItem item;
    item.type = 3; item.id = id;
    item.text = Value(id);
    item.placeholder = placeholder;
    item.x = x; item.y = y; item.w = w; item.h = h;
    item.multiline = multiline; item.password = password;
    items_.push_back(std::move(item));
}

void PanelController::Label(const std::string& text, float x, float y, float w, float h, float fontSize, Aemeath::Dx::Color color, bool bold) {
    DrawItem item;
    item.type = 0; item.text = text;
    item.x = x; item.y = y; item.w = w; item.h = h;
    item.fontSize = fontSize;
    item.color = color.a == 0 ? kTextMain : color;
    item.enabled = bold;
    items_.push_back(std::move(item));
}

void PanelController::Card(float x, float y, float w, float h, const std::string& heading) {
    DrawItem item;
    item.type = 1; item.text = heading;
    item.x = x; item.y = y; item.w = w; item.h = h;
    items_.push_back(std::move(item));
}

void PanelController::EndFrame() {
    if (!window_) return;
    Aemeath::Dx::DrawCanvas canvas(w_, h_);
    DrawAll(canvas);
    window_->Render(canvas);
}

void PanelController::DrawAll(Aemeath::Dx::DrawCanvas& canvas) {
    canvas.GradientRect(0, 0, static_cast<float>(w_), static_cast<float>(h_), kBg1, kBg2, static_cast<float>(w_), static_cast<float>(h_), 14.0f, LayerPanel);
    canvas.Rect(0, 0, static_cast<float>(w_), 46, Aemeath::Dx::Color::Rgba(255, 255, 255, 16), {}, 0, 0, LayerPanel);
    canvas.Text(title_, 16, 10, static_cast<float>(w_) - 70, 28, 16.0f, kTextMain, 0, true, {}, LayerPanel);
    // Close button
    const bool closeHot = InRect(mouseX_, mouseY_, static_cast<float>(w_ - 36), 10, 26, 26);
    canvas.Rect(static_cast<float>(w_ - 36), 10, 26, 26, closeHot ? Aemeath::Dx::Color::Rgba(230, 90, 130, 230) : Aemeath::Dx::Color::Rgba(255,255,255,25), {}, 0, 6.0f, LayerPanel);
    canvas.Text("×", static_cast<float>(w_ - 38), 7, 30, 30, 16, kTextMain, 0x0004, true, {}, LayerPanel);

    for (const auto& it : items_) {
        switch (it.type) {
        case 0:
            canvas.Text(it.text, it.x, it.y, it.w, it.h, it.fontSize, it.color, 0, it.enabled, {}, LayerPanel);
            break;
        case 1:
            canvas.Rect(it.x, it.y, it.w, it.h, Aemeath::Dx::Color::Rgba(255, 255, 255, 14), Aemeath::Dx::Color::Rgba(255, 180, 220, 40), 1.0f, 10.0f, LayerPanel);
            if (!it.text.empty()) canvas.Text(it.text, it.x + 12, it.y + 8, it.w - 24, 24, 14.5f, Aemeath::Dx::Color::Rgba(255, 180, 215), 0, true, {}, LayerPanel);
            break;
        case 2: {
            const bool hovered = InRect(mouseX_, mouseY_, it.x, it.y, it.w, it.h);
            auto colA = it.primary ? kAccentA : (it.toggled ? Aemeath::Dx::Color::Rgba(140, 90, 180, 235) : Aemeath::Dx::Color::Rgba(78, 68, 102, 245));
            auto colB = it.primary ? kAccentB : (it.toggled ? Aemeath::Dx::Color::Rgba(180, 120, 230, 235) : Aemeath::Dx::Color::Rgba(62, 54, 84, 245));
            if (hovered && it.enabled) {
                colA = Aemeath::Dx::Color::Rgba(std::min(255, colA.r + 25), std::min(255, colA.g + 25), std::min(255, colA.b + 25), colA.a);
            }
            if (!it.enabled) { colA = Aemeath::Dx::Color::Rgba(55, 50, 65, 180); colB = colA; }
            canvas.GradientRect(it.x, it.y, it.w, it.h, colA, colB, it.x + it.w, it.y, 7.0f, LayerPanel);
            canvas.Text(it.text, it.x + 4, it.y, it.w - 8, it.h, 13.5f,
                it.enabled ? kTextMain : kTextDim, 0x0004 | 0x0080, it.primary, {}, LayerPanel);
            break;
        }
        case 3: {
            const bool focused = focusId_ == it.id;
            canvas.Rect(it.x, it.y, it.w, it.h, kInputBg, focused ? kAccentA : Aemeath::Dx::Color::Rgba(255, 255, 255, 35), focused ? 1.6f : 1.0f, 7.0f, LayerPanel);
            std::string display = it.password ? std::string(it.text.size() / 3, '*') : it.text;
            if (it.id == focusId_ && !imeText_.empty()) display += "[" + imeText_ + "]";
            if (display.empty() && it.id != focusId_) {
                canvas.Text(it.placeholder, it.x + 10, it.y + 4, it.w - 20, it.h - 8, 13.5f, kTextDim, 0, false, {}, LayerPanel);
            } else {
                canvas.Text(display, it.x + 10, it.y + 4, it.w - 20, it.h - 8, 13.5f, kTextMain, it.multiline ? 0x1000u : 0u, false, {}, LayerPanel);
            }
            break;
        }
        default: break;
        }
    }
    if (customDraw) customDraw(canvas);
}

void PanelController::SubmitActive() {
    if (onSubmit_ && !focusId_.empty()) onSubmit_(focusId_, Value(focusId_));
}

bool PanelController::HandleEvent(const fsdx_event& ev) {
    if (!window_ || ev.window != window_->Handle()) return false;

    switch (ev.type) {
    case FSDX_EVENT_POINTER_MOVE:
        mouseX_ = static_cast<float>(ev.x);
        mouseY_ = static_cast<float>(ev.y);
        if (window_->Visible()) { BeginFrame(); EndFrame(); }
        return true;
    case FSDX_EVENT_POINTER_PRESS:
        mouseX_ = static_cast<float>(ev.x);
        mouseY_ = static_cast<float>(ev.y);
        if (ev.button == 2) {
            if (customClick) customClick(mouseX_, mouseY_, true);
            return true;
        }
        // Close button
        if (InRect(mouseX_, mouseY_, static_cast<float>(w_ - 36), 10, 26, 26)) {
            Show(false);
            return true;
        }
        focusId_.clear();
        imeText_.clear();
        pressed_ = true;
        for (const auto& it : items_) {
            if (it.type == 2 && it.enabled && InRect(mouseX_, mouseY_, it.x, it.y, it.w, it.h)) {
                hotId_ = it.id;
            } else if (it.type == 3 && InRect(mouseX_, mouseY_, it.x, it.y, it.w, it.h)) {
                focusId_ = it.id;
            }
        }
        if (customClick) customClick(mouseX_, mouseY_, false);
        BeginFrame(); EndFrame();
        return true;
    case FSDX_EVENT_POINTER_RELEASE:
        pressed_ = false;
        if (!hotId_.empty() && InRect(mouseX_, mouseY_, mouseX_ - 1, mouseY_ - 1, 3, 3)) {
            const std::string clicked = hotId_;
            hotId_.clear();
            if (onSubmit_) onSubmit_(clicked, Value(clicked));
        }
        BeginFrame(); EndFrame();
        return true;
    case FSDX_EVENT_TEXT_INPUT: {
        if (focusId_.empty()) return true;
        if (ev.codepoint >= 0x20 && ev.codepoint != 127) {
            values_[focusId_] += Utf8FromCodepoint(ev.codepoint);
        }
        BeginFrame(); EndFrame();
        return true;
    }
    case FSDX_EVENT_IME_COMPOSITION:
        if (!focusId_.empty()) {
            imeText_ += Utf8FromCodepoint(ev.codepoint);
            BeginFrame(); EndFrame();
        }
        return true;
    case FSDX_EVENT_IME_END:
        imeText_.clear();
        if (window_->Visible()) { BeginFrame(); EndFrame(); }
        return true;
    case FSDX_EVENT_KEY_PRESS: {
        const bool ctrl = (ev.modifiers & 0x02) != 0 || (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ev.key == VK_ESCAPE) {
            Show(false);
            return true;
        }
        if (focusId_.empty()) {
            if (ev.key == VK_TAB) {
                for (const auto& it : items_) {
                    if (it.type == 3) { focusId_ = it.id; break; }
                }
                BeginFrame(); EndFrame();
            }
            return true;
        }
        auto& val = values_[focusId_];
        if (ctrl && ev.key == 'V') {
            val += OpenClipboardText();
        } else if (ctrl && ev.key == 'A') {
            // Simple select-all behavior: keep it straightforward (clear is explicit via Backspace)
        } else if (ev.key == VK_BACK) {
            if (!imeText_.empty()) {
                imeText_.clear();
            } else if (!val.empty()) {
                std::size_t n = val.size() - 1;
                while (n > 0 && (static_cast<unsigned char>(val[n]) & 0xC0) == 0x80) --n;
                val.erase(n);
            }
        } else if (ev.key == VK_RETURN) {
            const bool multiline = [&]() {
                for (const auto& it : items_) if (it.id == focusId_) return it.multiline;
                return false;
            }();
            if (multiline && !ctrl) {
                val += "\n";
            } else {
                SubmitActive();
            }
        } else if (ev.key == VK_TAB) {
            focusId_.clear();
            for (const auto& it : items_) {
                if (it.type == 3) { focusId_ = it.id; break; }
            }
        }
        BeginFrame(); EndFrame();
        return true;
    }
    default:
        return false;
    }
}

namespace {
std::vector<std::shared_ptr<PanelController>>& GlobalMessageBoxes() {
    static std::vector<std::shared_ptr<PanelController>> boxes;
    return boxes;
}
}

void DxMessageBox::Show(std::shared_ptr<DxEngine> engine, const std::string& title, const std::string& message, float width, float height) {
    const auto screen = PrimaryScreenRect();
    DxWindowDesc desc;
    desc.name = "MessageBox";
    desc.width = static_cast<int>(width); desc.height = static_cast<int>(height);
    desc.x = screen.x + (screen.w - desc.width) / 2;
    desc.y = screen.y + (screen.h - desc.height) / 3;
    desc.layer = LayerDialog;
    desc.noActivate = false;
    auto win = engine->CreateDxWindow(desc);
    if (!win) return;
    auto ctrl = std::make_shared<PanelController>(win);
    ctrl->Title(title);
    auto weakCtrl = std::weak_ptr<PanelController>(ctrl);
    ctrl->customClick = [weakCtrl](float x, float y, bool right) {
        auto c = weakCtrl.lock();
        if (!c || right || !c->Window()) return;
        const float w = static_cast<float>(c->Window()->Width());
        const float h = static_cast<float>(c->Window()->Height());
        if (x >= w * 0.5f - 45 && x <= w * 0.5f + 45 && y >= h - 56 && y <= h - 20) {
            auto& list = GlobalMessageBoxes();
            auto it = std::find(list.begin(), list.end(), c);
            if (it != list.end()) list.erase(it);
        }
    };
    ctrl->customDraw = [message, width, height](Aemeath::Dx::DrawCanvas& c) {
        c.Text(message, 24, 64, width - 48, height - 125, 14.5f, Aemeath::Dx::Color::Rgba(250,245,252), 0x1000, false, {}, LayerPanel);
        c.GradientRect(width * 0.5f - 45, height - 56, 90, 34, Aemeath::Dx::Color::Rgba(255,136,180), Aemeath::Dx::Color::Rgba(185,120,255), width * 0.5f + 45, height - 22, 8.0f, LayerPanel);
        c.Text("确定", width * 0.5f - 45, height - 56, 90, 34, 14, Aemeath::Dx::Color::Rgba(250,245,252), 0x0004 | 0x0080, true, {}, LayerPanel);
    };
    GlobalMessageBoxes().push_back(ctrl);
    ctrl->Show(true);
}

} // namespace Aemeath::Application
