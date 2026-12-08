#ifdef _WIN32

#include "lan_kvm/platform.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <array>
#include <cstring>
#include <thread>

namespace lan_kvm {

// MinGW's shellapi headers do not expose DROPFILES in every header mode.
// CF_HDROP uses this stable Win32 memory layout.
#pragma pack(push, 1)
struct ClipboardDropFiles {
    DWORD file_list_offset;
    POINT drop_point;
    BOOL non_client_area;
    BOOL wide_chars;
};
#pragma pack(pop)

class WindowsClipboardPlatform final : public ClipboardPlatform {
public:
    ~WindowsClipboardPlatform() override { stop(); }

    bool start(ChangeHandler handler, std::string& error) override {
        handler_ = std::move(handler);
        running_.store(true);
        thread_ = std::thread([this] {
            thread_id_ = GetCurrentThreadId();
            const wchar_t* class_name = L"LanKvmClipboardWindow";
            WNDCLASSW klass{};
            klass.lpfnWndProc = &window_proc;
            klass.hInstance = GetModuleHandleW(nullptr);
            klass.lpszClassName = class_name;
            RegisterClassW(&klass);
            window_ = CreateWindowExW(0, class_name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, klass.hInstance, this);
            if (!window_ || !AddClipboardFormatListener(window_)) return;
            MSG message{};
            while (running_.load() && GetMessageW(&message, nullptr, 0, 0) > 0) {
                TranslateMessage(&message); DispatchMessageW(&message);
            }
            RemoveClipboardFormatListener(window_);
            DestroyWindow(window_);
            window_ = nullptr;
        });
        return true;
    }

    void stop() override {
        if (!running_.exchange(false)) return;
        if (thread_id_) PostThreadMessageW(thread_id_, WM_QUIT, 0, 0);
        if (thread_.joinable()) thread_.join();
    }

    bool read(ClipboardKind kind, std::vector<uint8_t>& data, std::string& error) override {
        if (!OpenClipboard(nullptr)) { error = "could not open Windows clipboard"; return false; }
        UINT format = kind == ClipboardKind::png ? CF_DIB : CF_UNICODETEXT;
        if (kind == ClipboardKind::html) format = RegisterClipboardFormatW(L"HTML Format");
        if (kind == ClipboardKind::rtf) format = RegisterClipboardFormatW(L"Rich Text Format");
        if (kind == ClipboardKind::file_list) format = CF_HDROP;
        HANDLE handle = GetClipboardData(format);
        if (!handle) { CloseClipboard(); error = "clipboard format unavailable"; return false; }
        if (format == CF_UNICODETEXT) {
            const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(handle));
            if (!text) { CloseClipboard(); error = "could not lock clipboard text"; return false; }
            int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
            data.resize(bytes > 0 ? bytes - 1 : 0);
            if (bytes > 1) WideCharToMultiByte(CP_UTF8, 0, text, -1, reinterpret_cast<char*>(data.data()), bytes, nullptr, nullptr);
            GlobalUnlock(handle);
        } else if (format == CF_HDROP) {
            auto* drop = static_cast<HDROP>(handle);
            const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                const UINT length = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring path(static_cast<size_t>(length) + 1, L'\0');
                DragQueryFileW(drop, i, path.data(), length + 1);
                path.resize(length);
                int bytes = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
                const size_t old_size = data.size();
                data.resize(old_size + (bytes > 0 ? bytes - 1 : 0) + 1);
                if (bytes > 1) WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, reinterpret_cast<char*>(data.data() + old_size), bytes, nullptr, nullptr);
                data.back() = '\n';
            }
        } else {
            const SIZE_T size = GlobalSize(handle);
            const void* bytes = GlobalLock(handle);
            if (!bytes) { CloseClipboard(); error = "could not lock clipboard image"; return false; }
            data.assign(static_cast<const uint8_t*>(bytes), static_cast<const uint8_t*>(bytes) + size);
            GlobalUnlock(handle);
        }
        CloseClipboard();
        return data.size() <= kMaxClipboardBytes;
    }

    bool write(ClipboardKind kind, const std::vector<uint8_t>& data, std::string& error) override {
        if (!OpenClipboard(nullptr)) { error = "could not open Windows clipboard"; return false; }
        EmptyClipboard();
        UINT format = kind == ClipboardKind::text ? CF_UNICODETEXT : CF_DIB;
        if (kind == ClipboardKind::html) format = RegisterClipboardFormatW(L"HTML Format");
        if (kind == ClipboardKind::rtf) format = RegisterClipboardFormatW(L"Rich Text Format");
        if (kind == ClipboardKind::file_list) format = CF_HDROP;
        if (kind == ClipboardKind::text) {
            int chars = MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()), nullptr, 0);
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (chars + 1) * sizeof(wchar_t));
            if (!memory) { CloseClipboard(); error = "clipboard allocation failed"; return false; }
            auto* text = static_cast<wchar_t*>(GlobalLock(memory));
            MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()), text, chars);
            text[chars] = L'\0'; GlobalUnlock(memory);
            SetClipboardData(format, memory);
        } else if (kind == ClipboardKind::file_list) {
            std::vector<wchar_t> paths;
            for (size_t begin = 0; begin < data.size();) {
                size_t end = begin;
                while (end < data.size() && data[end] != '\n') ++end;
                const std::string path(reinterpret_cast<const char*>(data.data() + begin), end - begin);
                int chars = MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), nullptr, 0);
                const size_t old_size = paths.size(); paths.resize(old_size + chars + 1);
                if (chars > 0) MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), paths.data() + old_size, chars);
                paths[old_size + chars] = L'\0'; begin = end + 1;
            }
            paths.push_back(L'\0');
            const size_t bytes = sizeof(ClipboardDropFiles) + paths.size() * sizeof(wchar_t);
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (!memory) { CloseClipboard(); error = "clipboard allocation failed"; return false; }
            auto* drop = static_cast<ClipboardDropFiles*>(GlobalLock(memory));
            drop->file_list_offset = sizeof(ClipboardDropFiles); drop->wide_chars = TRUE;
            memcpy(reinterpret_cast<uint8_t*>(drop) + sizeof(ClipboardDropFiles), paths.data(), paths.size() * sizeof(wchar_t));
            GlobalUnlock(memory); SetClipboardData(format, memory);
        } else {
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, data.size());
            if (!memory) { CloseClipboard(); error = "clipboard allocation failed"; return false; }
            void* target = GlobalLock(memory); memcpy(target, data.data(), data.size()); GlobalUnlock(memory);
            SetClipboardData(format, memory);
        }
        CloseClipboard();
        return true;
    }

private:
    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        auto* self = reinterpret_cast<WindowsClipboardPlatform*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
            self = static_cast<WindowsClipboardPlatform*>(create->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (self && message == WM_CLIPBOARDUPDATE && self->handler_) {
            std::vector<uint8_t> data; std::string error;
            if (self->read(ClipboardKind::text, data, error)) self->handler_(ClipboardKind::text, data);
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }

    ChangeHandler handler_;
    std::atomic<bool> running_{false};
    std::thread thread_;
    DWORD thread_id_ = 0;
    HWND window_ = nullptr;
};

std::unique_ptr<ClipboardPlatform> create_clipboard_platform() { return std::make_unique<WindowsClipboardPlatform>(); }

} // namespace lan_kvm

#endif
