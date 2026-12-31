#include "Aemeath/Application/NativeTray.h"

#include "Aemeath/Core/Platform/Utf8.h"

#include <shellapi.h>

namespace Aemeath::Application {
LRESULT CALLBACK NativeTray::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<NativeTray*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && self->HandleWindowMessage(hwnd, msg, wp, lp, nullptr)) {
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool NativeTray::Initialize(HINSTANCE instance, const std::wstring& tooltip, const std::wstring& iconPathWide) {
    tooltip_ = tooltip;
    WNDCLASSEXW wc {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"AemeathPetCppTrayMsgWnd";
    static bool registered = false;
    if (!registered) {
        RegisterClassExW(&wc);
        registered = true;
    }
    hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"AemeathTrayHost", WS_POPUP, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    if (!hwnd_) return false;
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    if (!iconPathWide.empty()) {
        icon_ = static_cast<HICON>(LoadImageW(nullptr, iconPathWide.c_str(), IMAGE_ICON, 32, 32, LR_LOADFROMFILE));
        if (icon_) ownsIcon_ = true;
    }
    if (!icon_) {
        icon_ = LoadIconW(nullptr, IDI_APPLICATION);
        ownsIcon_ = false;
    }

    NOTIFYICONDATAW nid {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kCallbackMessage;
    nid.hIcon = icon_;
    wcsncpy_s(nid.szTip, tooltip_.c_str(), _TRUNCATE);
    added_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    return added_;
}

void NativeTray::Shutdown() {
    if (added_ && hwnd_) {
        NOTIFYICONDATAW nid {};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd_;
        nid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        added_ = false;
    }
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (ownsIcon_ && icon_) DestroyIcon(icon_);
    icon_ = nullptr;
}

void NativeTray::SetTooltip(const std::wstring& tooltip) {
    tooltip_ = tooltip;
    if (!added_ || !hwnd_) return;
    NOTIFYICONDATAW nid {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_TIP;
    wcsncpy_s(nid.szTip, tooltip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void NativeTray::ShowMenu() {
    if (!hwnd_) return;
    HMENU menu = CreatePopupMenu();
    for (const auto& item : items_) {
        if (item.id == 0) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        } else {
            UINT flags = MF_STRING;
            if (item.checked) flags |= MF_CHECKED;
            if (!item.enabled) flags |= MF_GRAYED;
            AppendMenuW(menu, flags, static_cast<UINT_PTR>(item.id), Aemeath::Core::Platform::Utf8ToWide(item.label).c_str());
        }
    }
    POINT pt {};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    const int cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_NONOTIFY | TPM_RETURNCMD, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    if (cmd > 0 && onCommand) onCommand(cmd);
}

bool NativeTray::HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result) {
    (void)wp;
    if (hwnd == hwnd_) {
        if (msg == kCallbackMessage) {
            if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) {
                ShowMenu();
            } else if (LOWORD(lp) == WM_LBUTTONDBLCLK || LOWORD(lp) == WM_LBUTTONUP) {
                if (onDoubleClick) onDoubleClick();
            }
            if (result) *result = 0;
            return true;
        }
    }
    return false;
}

} // namespace Aemeath::Application
