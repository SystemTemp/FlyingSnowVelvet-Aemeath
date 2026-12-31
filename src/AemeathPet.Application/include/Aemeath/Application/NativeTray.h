#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace Aemeath::Application {
struct TrayMenuItem {
    std::string label;
    int id { 0 };      // command id (>0), 0 = separator
    bool checked { false };
    bool enabled { true };
};

class NativeTray final {
public:
    static constexpr UINT kCallbackMessage = WM_APP + 42;

    bool Initialize(HINSTANCE instance, const std::wstring& tooltip, const std::wstring& iconPathUtf8Wide = {});
    void Shutdown();
    void SetTooltip(const std::wstring& tooltip);
    void SetMenuItems(const std::vector<TrayMenuItem>& items) { items_ = items; }

    // Call from main event pump; handles callback message dispatch and context menu command selection.
    bool HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result);
    std::function<void(int commandId)> onCommand;
    std::function<void()> onDoubleClick;

    [[nodiscard]] HWND Window() const noexcept { return hwnd_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void ShowMenu();

    HWND hwnd_ { nullptr };
    HICON icon_ { nullptr };
    bool ownsIcon_ { false };
    bool added_ { false };
    std::wstring tooltip_ { L"飞行雪绒" };
    std::vector<TrayMenuItem> items_;
};

} // namespace Aemeath::Application
