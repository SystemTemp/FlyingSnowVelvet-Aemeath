#pragma once

#include "Aemeath/Dx/DrawCanvas.h"
#include "Aemeath/Dx/DxEngine.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Aemeath::Application {

using namespace Aemeath::Dx;
std::string Utf8FromCodepoint(std::uint32_t cp);
std::string EncodeUtf8Wide(const std::wstring& w);

struct UiButton {
    std::string id;
    std::string label;
    float x { 0 }, y { 0 }, w { 0 }, h { 0 };
    bool primary { false };
    bool toggle { false };
    bool toggled { false };
    bool enabled { true };
};

struct UiTextBox {
    std::string id;
    std::string text;
    std::string imeComposition;
    std::string placeholder;
    float x { 0 }, y { 0 }, w { 0 }, h { 0 };
    bool multiline { false };
    bool focused { false };
    bool password { false };
};

// Immediate-mode helper class rendered onto a DxWindow canvas and fed with FSDX events.
class PanelController final {
public:
    using SubmitCallback = std::function<void(const std::string& id, const std::string& text)>;

    explicit PanelController(std::shared_ptr<DxWindow> window);

    [[nodiscard]] std::shared_ptr<DxWindow> Window() const noexcept { return window_; }
    [[nodiscard]] bool Visible() const noexcept { return visible_; }

    void Show(bool visible = true);
    void MoveTo(int x, int y);
    void Resize(int w, int h);
    void Title(const std::string& title) { title_ = title; }
    [[nodiscard]] std::string Title() const { return title_; }

    // Immediate mode widget registration + interaction
    void BeginFrame();
    void Button(const std::string& id, const std::string& label, float x, float y, float w, float h,
        bool primary = false, bool enabled = true, bool toggled = false);
    void TextBox(const std::string& id, float x, float y, float w, float h,
        const std::string& placeholder = {}, bool multiline = false, bool password = false);
    void SetValue(const std::string& id, const std::string& val);
    [[nodiscard]] std::string Value(const std::string& id) const;
    void Label(const std::string& text, float x, float y, float w, float h, float fontSize = 14.0f,
        Aemeath::Dx::Color color = {}, bool bold = false);
    void Card(float x, float y, float w, float h, const std::string& heading = {});
    void EndFrame();

    bool HandleEvent(const fsdx_event& ev);
    void SetSubmitHandler(SubmitCallback cb) { onSubmit_ = std::move(cb); }

    // Custom draw hook executed after controls (e.g. list items, forum posts, game board).
    std::function<void(Aemeath::Dx::DrawCanvas&)> customDraw;
    std::function<void(float mx, float my, bool rightButton)> customClick;

private:
    struct HoverInfo {
        std::string hotId;
        bool mouseDown { false };
    };

    void DrawAll(Aemeath::Dx::DrawCanvas& canvas);
    void SubmitActive();

    std::shared_ptr<DxWindow> window_;
    bool visible_ { false };
    std::string title_ { "飞行雪绒" };
    int w_ { 560 }, h_ { 420 };

    struct DrawItem {
        int type { 0 }; // 0 label, 1 card, 2 button, 3 textbox
        std::string id, text, placeholder;
        float x { 0 }, y { 0 }, w { 0 }, h { 0 }, fontSize { 14 };
        bool primary { false }, enabled { true }, toggled { false }, multiline { false }, password { false };
        Aemeath::Dx::Color color {};
    };
    std::vector<DrawItem> items_;
    std::map<std::string, std::string> values_;

    std::string hotId_, activeId_, focusId_, imeText_;
    float mouseX_ { 0 }, mouseY_ { 0 };
    bool pressed_ { false };
    SubmitCallback onSubmit_;
};

// Modal message box rendered as a small centered DX dialog window.
class DxMessageBox final {
public:
    static void Show(std::shared_ptr<DxEngine> engine, const std::string& title, const std::string& message, float width = 440.0f, float height = 240.0f);
};

} // namespace Aemeath::Application
