#ifdef _WIN32

#include "lan_kvm/platform.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <mutex>
#include <set>
#include <thread>

namespace lan_kvm {

class WindowsInputPlatform final : public InputPlatform {
public:
    ~WindowsInputPlatform() override { stop(); }

    bool start(EventHandler handler, std::string& error) override {
        handler_ = std::move(handler);
        instance_ = this;
        running_.store(true);
        thread_ = std::thread([this] {
            thread_id_ = GetCurrentThreadId();
            hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, &keyboard_callback, GetModuleHandleW(nullptr), 0);
            mouse_hook_ = SetWindowsHookExW(WH_MOUSE_LL, &mouse_callback, GetModuleHandleW(nullptr), 0);
            if (!hook_ || !mouse_hook_) {
                running_.store(false);
                return;
            }
            MSG message{};
            while (running_.load() && GetMessageW(&message, nullptr, 0, 0) > 0) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (hook_) { UnhookWindowsHookEx(hook_); hook_ = nullptr; }
            if (mouse_hook_) { UnhookWindowsHookEx(mouse_hook_); mouse_hook_ = nullptr; }
        });
        while (running_.load() && thread_id_ == 0) Sleep(1);
        if (!running_.load()) {
            error = "could not install Windows low-level input hooks";
            if (thread_.joinable()) thread_.join();
            instance_ = nullptr;
            return false;
        }
        return true;
    }

    void stop() override {
        if (!running_.exchange(false)) return;
        if (thread_id_) PostThreadMessageW(thread_id_, WM_QUIT, 0, 0);
        if (thread_.joinable()) thread_.join();
        instance_ = nullptr;
    }

    bool inject(const InputEvent& event, std::string& error) override {
        INPUT input{};
        if (event.kind == InputKind::mouse_move) {
            input.type = INPUT_MOUSE;
            input.mi.dwFlags = MOUSEEVENTF_MOVE;
            input.mi.dx = event.dx;
            input.mi.dy = event.dy;
        } else if (event.kind == InputKind::mouse_button_down || event.kind == InputKind::mouse_button_up) {
            input.type = INPUT_MOUSE;
            const bool down = event.kind == InputKind::mouse_button_down;
            if (event.button == 0) input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
            else if (event.button == 1) input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
            else if (event.button == 2) input.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
            else { input.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP; input.mi.mouseData = event.button; }
        } else if (event.kind == InputKind::mouse_wheel) {
            input.type = INPUT_MOUSE;
            input.mi.dwFlags = MOUSEEVENTF_WHEEL;
            input.mi.mouseData = event.wheel_y;
        } else if (event.kind == InputKind::key_down || event.kind == InputKind::key_up) {
            input.type = INPUT_KEYBOARD;
            input.ki.wVk = mac_key_to_windows_vk(event.key);
            input.ki.dwFlags = event.kind == InputKind::key_up ? KEYEVENTF_KEYUP : 0;
        } else { error = "unsupported Windows input event"; return false; }
        input.ki.dwExtraInfo = kInjectedTag;
        input.mi.dwExtraInfo = kInjectedTag;
        if (SendInput(1, &input, sizeof(INPUT)) != 1) { error = "SendInput failed"; return false; }
        return true;
    }

    void move_cursor_to(int32_t x, int32_t y) override { SetCursorPos(x, y); }

    void set_cursor_visible(bool visible) override { ShowCursor(visible ? TRUE : FALSE); }

    void set_cursor_captured(bool captured) override { (void)captured; }

    void release_all() override {
        std::lock_guard lock(mutex_);
        for (WORD key : pressed_) {
            INPUT input{};
            input.type = INPUT_KEYBOARD;
            input.ki.wVk = key;
            input.ki.dwFlags = KEYEVENTF_KEYUP;
            input.ki.dwExtraInfo = kInjectedTag;
            SendInput(1, &input, sizeof(INPUT));
        }
        pressed_.clear();
    }

    std::vector<ScreenInfo> screens() const override {
        std::vector<ScreenInfo> result;
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) {
            auto* screens = reinterpret_cast<std::vector<ScreenInfo>*>(data);
            MONITORINFO info{sizeof(info)};
            if (!GetMonitorInfoW(monitor, &info)) return TRUE;
            ScreenInfo screen;
            screen.id = "monitor-" + std::to_string(screens->size());
            screen.x = info.rcMonitor.left; screen.y = info.rcMonitor.top;
            screen.width = info.rcMonitor.right - info.rcMonitor.left;
            screen.height = info.rcMonitor.bottom - info.rcMonitor.top;
            screen.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
            screens->push_back(std::move(screen));
            return TRUE;
        }, reinterpret_cast<LPARAM>(&result));
        return result;
    }

private:
    static WORD mac_key_to_windows_vk(uint16_t key) {
        static const WORD letters[] = {'A', 'S', 'D', 'F', 'H', 'G', 'Z', 'X', 'C', 'V', 0, 'B', 'Q', 'W', 'E', 'R', 'Y', 'T', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '1', '0', 'O', 'U', 0, 'I', 'P', 0, 'L', 'J', 0, 'K', 0, 0, 0, 0, 'N', 'M'};
        if (key < sizeof(letters) / sizeof(letters[0]) && letters[key]) return letters[key];
        switch (key) {
            case 36: return VK_RETURN; case 48: return VK_TAB; case 49: return VK_SPACE;
            case 51: return VK_BACK; case 53: return VK_ESCAPE; case 56: case 60: return VK_SHIFT;
            case 59: case 62: return VK_CONTROL; case 58: case 61: return VK_MENU;
            case 55: case 54: return VK_CONTROL; case 123: return VK_LEFT; case 124: return VK_RIGHT;
            case 125: return VK_DOWN; case 126: return VK_UP; case 117: return VK_DELETE;
            default: return static_cast<WORD>(key);
        }
    }

    static constexpr ULONG_PTR kInjectedTag = 0x4c4b5631;
    static LRESULT CALLBACK keyboard_callback(int code, WPARAM message, LPARAM data) {
        if (code < 0 || !instance_) return CallNextHookEx(nullptr, code, message, data);
        const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
        if (info->dwExtraInfo == kInjectedTag) return CallNextHookEx(nullptr, code, message, data);
        InputEvent event;
        event.source_platform = Platform::windows;
        event.kind = message == WM_KEYDOWN || message == WM_SYSKEYDOWN ? InputKind::key_down : InputKind::key_up;
        event.key = info->vkCode;
        if (GetKeyState(VK_SHIFT) & 0x8000) event.modifiers |= modifier_shift;
        if (GetKeyState(VK_CONTROL) & 0x8000) event.modifiers |= modifier_control;
        if (GetKeyState(VK_MENU) & 0x8000) event.modifiers |= modifier_alt;
        event.sequence = ++instance_->sequence_;
        if (event.kind == InputKind::key_down) instance_->pressed_.insert(event.key);
        if (event.kind == InputKind::key_up) instance_->pressed_.erase(event.key);
        return instance_->handler_ && instance_->handler_(event) ? 1 : CallNextHookEx(nullptr, code, message, data);
    }

    static LRESULT CALLBACK mouse_callback(int code, WPARAM message, LPARAM data) {
        if (code < 0 || !instance_) return CallNextHookEx(nullptr, code, message, data);
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
        if (info->flags & LLMHF_INJECTED) return CallNextHookEx(nullptr, code, message, data);
        InputEvent event;
        event.source_platform = Platform::windows;
        event.x = info->pt.x; event.y = info->pt.y; event.sequence = ++instance_->sequence_;
        if (message == WM_MOUSEMOVE) {
            event.dx = event.x - instance_->last_x_;
            event.dy = event.y - instance_->last_y_;
            instance_->last_x_ = event.x;
            instance_->last_y_ = event.y;
        }
        switch (message) {
            case WM_MOUSEMOVE: event.kind = InputKind::mouse_move; break;
            case WM_LBUTTONDOWN: event.kind = InputKind::mouse_button_down; event.button = 0; break;
            case WM_LBUTTONUP: event.kind = InputKind::mouse_button_up; event.button = 0; break;
            case WM_RBUTTONDOWN: event.kind = InputKind::mouse_button_down; event.button = 1; break;
            case WM_RBUTTONUP: event.kind = InputKind::mouse_button_up; event.button = 1; break;
            case WM_MBUTTONDOWN: event.kind = InputKind::mouse_button_down; event.button = 2; break;
            case WM_MBUTTONUP: event.kind = InputKind::mouse_button_up; event.button = 2; break;
            case WM_MOUSEWHEEL: event.kind = InputKind::mouse_wheel; event.wheel_y = GET_WHEEL_DELTA_WPARAM(info->mouseData); break;
            default: return CallNextHookEx(nullptr, code, message, data);
        }
        return instance_->handler_ && instance_->handler_(event) ? 1 : CallNextHookEx(nullptr, code, message, data);
    }

    inline static WindowsInputPlatform* instance_ = nullptr;
    EventHandler handler_;
    HHOOK hook_ = nullptr;
    HHOOK mouse_hook_ = nullptr;
    std::thread thread_;
    std::atomic<bool> running_{false};
    DWORD thread_id_ = 0;
    std::mutex mutex_;
    std::set<WORD> pressed_;
    uint64_t sequence_ = 0;
    int32_t last_x_ = 0;
    int32_t last_y_ = 0;
};

std::unique_ptr<InputPlatform> create_input_platform() { return std::make_unique<WindowsInputPlatform>(); }

} // namespace lan_kvm

#endif
