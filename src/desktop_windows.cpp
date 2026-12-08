#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>

#include "lan_kvm/app_controller.hpp"

#include <memory>
#include <string>

namespace {

constexpr UINT kStateMessage = WM_APP + 1;
constexpr UINT kPeerMessage = WM_APP + 2;
constexpr UINT kTrayMessage = WM_APP + 3;
constexpr UINT kTrayOpen = 1001;
constexpr UINT kTrayConnect = 1002;
constexpr UINT kTrayDisconnect = 1003;
constexpr UINT kTrayQuit = 1004;

std::wstring widen(const std::string& value) {
    if (value.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0);
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), result.data(), size);
    return result;
}

std::string narrow(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<size_t>(length));
    const int size = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
    return result;
}

class WindowsDesktop {
public:
    int run(HINSTANCE instance) {
        instance_ = instance;
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&controls);
        WNDCLASSW klass{};
        klass.hInstance = instance;
        klass.lpfnWndProc = &window_proc;
        klass.lpszClassName = L"LanKvmDesktopWindow";
        klass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        klass.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&klass);
        window_ = CreateWindowExW(0, klass.lpszClassName, L"LAN KVM 设置",
                                  WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 540, 470, nullptr, nullptr, instance, this);
        if (!window_) return 1;
        create_controls();
        load_settings();
        add_tray_icon();
        controller_ = std::make_unique<lan_kvm::AppController>(settings_);
        controller_->set_state_handler([this](lan_kvm::AppState state, const std::string& message) {
            auto* payload = new StatePayload{state, message};
            PostMessageW(window_, kStateMessage, 0, reinterpret_cast<LPARAM>(payload));
        });
        controller_->set_peer_handler([this](const lan_kvm::DiscoveredPeer& peer) {
            auto* payload = new PeerPayload{peer};
            PostMessageW(window_, kPeerMessage, 0, reinterpret_cast<LPARAM>(payload));
        });
        if (!settings_.pairing_secret.empty()) {
            std::string error;
            if (!controller_->start(error)) set_status("启动失败: " + error, lan_kvm::AppState::error);
        }
        ShowWindow(window_, SW_SHOW);
        UpdateWindow(window_);
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        controller_->disconnect();
        remove_tray_icon();
        return static_cast<int>(message.wParam);
    }

private:
    struct StatePayload { lan_kvm::AppState state; std::string message; };
    struct PeerPayload { lan_kvm::DiscoveredPeer peer; };

    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        WindowsDesktop* self = reinterpret_cast<WindowsDesktop*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
            self = static_cast<WindowsDesktop*>(create->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(window, message, wparam, lparam);
        return self->handle_message(window, message, wparam, lparam);
    }

    LRESULT handle_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_COMMAND && LOWORD(wparam) == kTrayOpen) { ShowWindow(window, SW_SHOW); SetForegroundWindow(window); return 0; }
        if (message == WM_COMMAND && LOWORD(wparam) == kTrayConnect) { save_and_connect(); return 0; }
        if (message == WM_COMMAND && LOWORD(wparam) == kTrayDisconnect) { if (controller_) controller_->disconnect(); return 0; }
        if (message == WM_COMMAND && LOWORD(wparam) == kTrayQuit) { DestroyWindow(window); return 0; }
        if (message == WM_COMMAND && LOWORD(wparam) == 2001) { save_and_connect(); return 0; }
        if (message == WM_COMMAND && LOWORD(wparam) == 2002) { if (controller_) controller_->disconnect(); return 0; }
        if (message == kStateMessage) {
            auto* payload = reinterpret_cast<StatePayload*>(lparam);
            set_status(payload->message, payload->state);
            delete payload;
            return 0;
        }
        if (message == kPeerMessage) {
            auto* payload = reinterpret_cast<PeerPayload*>(lparam);
            if (peer_address_) SetWindowTextW(peer_address_, widen(payload->peer.address).c_str());
            delete payload;
            return 0;
        }
        if (message == kTrayMessage && lparam == WM_RBUTTONUP) { show_tray_menu(); return 0; }
        if (message == WM_CLOSE) { ShowWindow(window, SW_HIDE); return 0; }
        if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
        return DefWindowProcW(window, message, wparam, lparam);
    }

    HWND add_label(const wchar_t* text, int x, int y, int width = 110) {
        return CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, width, 24, window_, nullptr, instance_, nullptr);
    }

    HWND add_edit(int x, int y, int width, bool password = false) {
        DWORD style = WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL;
        HWND edit = CreateWindowW(L"EDIT", L"", style, x, y, width, 26, window_, nullptr, instance_, nullptr);
        if (password) SendMessageW(edit, EM_SETPASSWORDCHAR, L'*', 0);
        return edit;
    }

    HWND add_check(const wchar_t* text, int x, int y) {
        return CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, x, y, 300, 24, window_, nullptr, instance_, nullptr);
    }

    void create_controls() {
        add_label(L"控制角色", 28, 28);
        role_ = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 150, 24, 310, 160, window_, nullptr, instance_, nullptr);
        SendMessageW(role_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Mac 控制端"));
        SendMessageW(role_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows 目标端"));
        add_label(L"设备名称", 28, 72); device_name_ = add_edit(150, 68, 310);
        add_label(L"配对密钥", 28, 116); secret_ = add_edit(150, 112, 310, true);
        add_label(L"目标地址", 28, 160); peer_address_ = add_edit(150, 156, 310);
        add_label(L"TCP 端口", 28, 204); port_ = add_edit(150, 200, 100);
        auto_discover_ = add_check(L"自动发现局域网设备", 150, 244);
        auto_connect_ = add_check(L"发现后自动连接", 150, 274);
        edge_switching_ = add_check(L"启用屏幕边缘切换", 150, 304);
        clipboard_sync_ = add_check(L"同步系统剪贴板", 150, 334);
        status_ = CreateWindowW(L"STATIC", L"未启动", WS_CHILD | WS_VISIBLE, 28, 390, 245, 24, window_, nullptr, instance_, nullptr);
        connect_ = CreateWindowW(L"BUTTON", L"连接", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 285, 384, 95, 30, window_, reinterpret_cast<HMENU>(2001), instance_, nullptr);
        disconnect_ = CreateWindowW(L"BUTTON", L"断开连接", WS_CHILD | WS_VISIBLE, 390, 384, 105, 30, window_, reinterpret_cast<HMENU>(2002), instance_, nullptr);
        EnableWindow(disconnect_, FALSE);
    }

    void load_settings() {
        settings_ = lan_kvm::AppSettings::load();
        SendMessageW(role_, CB_SETCURSEL, settings_.role == lan_kvm::SessionConfig::Role::target ? 1 : 0, 0);
        SetWindowTextW(device_name_, widen(settings_.device_name).c_str());
        SetWindowTextW(secret_, widen(settings_.pairing_secret).c_str());
        SetWindowTextW(peer_address_, widen(settings_.peer_address).c_str());
        SetWindowTextW(port_, widen(std::to_string(settings_.port)).c_str());
        SendMessageW(auto_discover_, BM_SETCHECK, settings_.auto_discover ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(auto_connect_, BM_SETCHECK, settings_.auto_connect ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(edge_switching_, BM_SETCHECK, settings_.edge_switching ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(clipboard_sync_, BM_SETCHECK, settings_.clipboard_sync ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    void save_and_connect() {
        settings_.role = SendMessageW(role_, CB_GETCURSEL, 0, 0) == 1 ? lan_kvm::SessionConfig::Role::target : lan_kvm::SessionConfig::Role::controller;
        settings_.device_name = narrow(device_name_); settings_.pairing_secret = narrow(secret_); settings_.peer_address = narrow(peer_address_);
        settings_.port = static_cast<uint16_t>(_wtoi(widen(narrow(port_)).c_str()));
        settings_.auto_discover = SendMessageW(auto_discover_, BM_GETCHECK, 0, 0) == BST_CHECKED;
        settings_.auto_connect = SendMessageW(auto_connect_, BM_GETCHECK, 0, 0) == BST_CHECKED;
        settings_.edge_switching = SendMessageW(edge_switching_, BM_GETCHECK, 0, 0) == BST_CHECKED;
        settings_.clipboard_sync = SendMessageW(clipboard_sync_, BM_GETCHECK, 0, 0) == BST_CHECKED;
        std::string error;
        if (!settings_.save(error)) { set_status("保存失败: " + error, lan_kvm::AppState::error); return; }
        if (settings_.pairing_secret.empty()) {
            set_status("请输入配对密钥", lan_kvm::AppState::stopped);
            return;
        }
        if (controller_) controller_->disconnect();
        if (controller_) controller_->apply_settings(settings_);
        if (controller_ && !controller_->start(error)) {
            set_status("启动失败: " + error, lan_kvm::AppState::error);
            return;
        }
        if (settings_.role == lan_kvm::SessionConfig::Role::controller && !settings_.auto_connect) controller_->connect_now();
    }

    void set_status(const std::string& message, lan_kvm::AppState state = lan_kvm::AppState::stopped) {
        SetWindowTextW(status_, widen(message).c_str());
        EnableWindow(connect_, state != lan_kvm::AppState::connected && state != lan_kvm::AppState::connecting);
        EnableWindow(disconnect_, state != lan_kvm::AppState::stopped);
    }

    void add_tray_icon() {
        tray_.cbSize = sizeof(tray_); tray_.hWnd = window_; tray_.uID = 1; tray_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; tray_.uCallbackMessage = kTrayMessage; tray_.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512)); wcscpy_s(tray_.szTip, L"LAN KVM"); Shell_NotifyIconW(NIM_ADD, &tray_);
    }
    void remove_tray_icon() { Shell_NotifyIconW(NIM_DELETE, &tray_); }
    void show_tray_menu() {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, kTrayOpen, L"打开设置"); AppendMenuW(menu, MF_STRING, kTrayConnect, L"保存并连接"); AppendMenuW(menu, MF_STRING, kTrayDisconnect, L"断开连接"); AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); AppendMenuW(menu, MF_STRING, kTrayQuit, L"退出");
        POINT point; GetCursorPos(&point); SetForegroundWindow(window_); TrackPopupMenu(menu, TPM_RIGHTBUTTON, point.x, point.y, 0, window_, nullptr); DestroyMenu(menu);
    }

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    HWND role_ = nullptr, device_name_ = nullptr, secret_ = nullptr, peer_address_ = nullptr, port_ = nullptr;
    HWND auto_discover_ = nullptr, auto_connect_ = nullptr, edge_switching_ = nullptr, clipboard_sync_ = nullptr, status_ = nullptr, connect_ = nullptr, disconnect_ = nullptr;
    NOTIFYICONDATAW tray_{};
    lan_kvm::AppSettings settings_;
    std::unique_ptr<lan_kvm::AppController> controller_;
};

} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    WindowsDesktop app;
    return app.run(instance);
}

#endif
