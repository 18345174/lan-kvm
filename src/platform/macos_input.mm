#if defined(__APPLE__)

#include "lan_kvm/platform.hpp"
#include "lan_kvm/key_mapping.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <set>
#include <thread>

namespace lan_kvm {

namespace {
void mac_input_log(const char* format, ...) {
    FILE* file = std::fopen("/tmp/lan-kvm-input.log", "a");
    if (!file) return;
    va_list args;
    va_start(args, format);
    std::vfprintf(file, format, args);
    va_end(args);
    std::fputc('\n', file);
    std::fclose(file);
}
}

class MacInputPlatform final : public InputPlatform {
public:
    ~MacInputPlatform() override { stop(); }

    bool start(EventHandler handler, std::string& error) override {
        if (!AXIsProcessTrusted()) {
            error = "macOS Accessibility permission is required";
            return false;
        }
        const auto displays = [NSScreen screens];
        for (NSScreen* screen in displays) {
            const NSRect frame = [screen frame];
            mac_input_log("NSScreen frame x=%g y=%g w=%g h=%g scale=%g primary=%d",
                          frame.origin.x, frame.origin.y, frame.size.width, frame.size.height,
                          [screen backingScaleFactor], screen == [NSScreen mainScreen] ? 1 : 0);
        }
        handler_ = std::move(handler);
        CGEventMask mask = CGEventMaskBit(kCGEventMouseMoved) |
                           CGEventMaskBit(kCGEventLeftMouseDown) |
                           CGEventMaskBit(kCGEventLeftMouseUp) |
                           CGEventMaskBit(kCGEventLeftMouseDragged) |
                           CGEventMaskBit(kCGEventRightMouseDown) |
                           CGEventMaskBit(kCGEventRightMouseUp) |
                           CGEventMaskBit(kCGEventRightMouseDragged) |
                           CGEventMaskBit(kCGEventOtherMouseDown) |
                           CGEventMaskBit(kCGEventOtherMouseUp) |
                           CGEventMaskBit(kCGEventOtherMouseDragged) |
                           CGEventMaskBit(kCGEventScrollWheel) |
                           CGEventMaskBit(kCGEventKeyDown) |
                           CGEventMaskBit(kCGEventKeyUp);
        tap_ = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap,
                                kCGEventTapOptionDefault, mask, &event_callback, this);
        if (!tap_) {
            error = "could not create macOS event tap";
            return false;
        }
        running_.store(true);
        thread_ = std::thread([this] {
            CFRunLoopSourceRef source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap_, 0);
            run_loop_ = CFRunLoopGetCurrent();
            CFRetain(run_loop_);
            CFRunLoopAddSource(run_loop_, source, kCFRunLoopCommonModes);
            CGEventTapEnable(tap_, true);
            CFRunLoopRun();
            CFRelease(source);
            CFRelease(run_loop_);
            run_loop_ = nullptr;
        });
        return true;
    }

    void stop() override {
        if (!running_.exchange(false)) return;
        if (tap_) {
            CGEventTapEnable(tap_, false);
            if (run_loop_) CFRunLoopStop(run_loop_);
            tap_ = nullptr;
        }
        if (thread_.joinable()) thread_.join();
    }

    bool inject(const InputEvent& event, std::string& error) override {
        CGEventRef cg_event = nullptr;
        if (event.kind == InputKind::mouse_move) {
            CGPoint point{static_cast<CGFloat>(event.x), static_cast<CGFloat>(event.y)};
            cg_event = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, point, kCGMouseButtonLeft);
        } else if (event.kind == InputKind::mouse_button_down || event.kind == InputKind::mouse_button_up) {
            CGPoint point{static_cast<CGFloat>(event.x), static_cast<CGFloat>(event.y)};
            const bool down = event.kind == InputKind::mouse_button_down;
            CGEventType type = kCGEventOtherMouseDown;
            if (event.button == 0) type = down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp;
            else if (event.button == 1) type = down ? kCGEventRightMouseDown : kCGEventRightMouseUp;
            cg_event = CGEventCreateMouseEvent(nullptr, type, point, static_cast<CGMouseButton>(event.button));
        } else if (event.kind == InputKind::mouse_wheel) {
            cg_event = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitPixel, 2,
                                                      event.wheel_y, event.wheel_x);
        } else if (event.kind == InputKind::key_down || event.kind == InputKind::key_up) {
            const bool windows_shortcut = event.source_platform == Platform::windows &&
                                          ((event.modifiers & modifier_control) != 0 ||
                                           event.key == 0x11 || event.key == 0xA2 || event.key == 0xA3);
            const uint16_t mac_key = windows_vk_to_mac_keycode(event.key, windows_shortcut);
            if (mac_key == 0) { error = "unsupported Windows key code"; return false; }
            cg_event = CGEventCreateKeyboardEvent(nullptr,
                                                   static_cast<CGKeyCode>(mac_key),
                                                   event.kind == InputKind::key_down);
            CGEventFlags flags = 0;
            if (event.modifiers & modifier_command) flags |= kCGEventFlagMaskCommand;
            if (event.modifiers & modifier_shift) flags |= kCGEventFlagMaskShift;
            if ((event.modifiers & modifier_control) != 0) {
                flags |= event.source_platform == Platform::windows
                    ? kCGEventFlagMaskCommand
                    : kCGEventFlagMaskControl;
            }
            if (event.modifiers & modifier_alt) flags |= kCGEventFlagMaskAlternate;
            if (windows_shortcut) flags |= kCGEventFlagMaskCommand;
            CGEventSetFlags(cg_event, flags);
        }
        if (!cg_event) { error = "unsupported macOS input event"; return false; }
        CGEventSetIntegerValueField(cg_event, kCGEventSourceUnixProcessID, 0x4c4b56);
        CGEventPost(kCGHIDEventTap, cg_event);
        CFRelease(cg_event);
        return true;
    }

    void move_cursor_to(int32_t x, int32_t y) override { CGWarpMouseCursorPosition(CGPointMake(x, y)); }

    void set_cursor_visible(bool visible) override {
        if (visible) CGDisplayShowCursor(kCGDirectMainDisplay);
        else CGDisplayHideCursor(kCGDirectMainDisplay);
    }

    void set_cursor_captured(bool captured) override {
        // While captured, physical mouse deltas continue reaching the event
        // tap but no longer move the Mac cursor into its screen edge.
        CGAssociateMouseAndMouseCursorPosition(captured ? false : true);
    }

    void release_all() override {
        std::lock_guard lock(mutex_);
        for (CGKeyCode key : pressed_) {
            CGEventRef event = CGEventCreateKeyboardEvent(nullptr, key, false);
            if (event) { CGEventPost(kCGHIDEventTap, event); CFRelease(event); }
        }
        pressed_.clear();
    }

    std::vector<ScreenInfo> screens() const override {
        std::vector<ScreenInfo> result;
        for (NSScreen* screen in [NSScreen screens]) {
            const NSRect frame = [screen frame];
            ScreenInfo info;
            info.id = [[screen localizedName] UTF8String] ?: "display";
            info.x = static_cast<int32_t>(frame.origin.x);
            info.y = static_cast<int32_t>(frame.origin.y);
            info.width = static_cast<int32_t>(frame.size.width);
            info.height = static_cast<int32_t>(frame.size.height);
            info.scale = static_cast<float>([screen backingScaleFactor]);
            info.primary = screen == [NSScreen mainScreen];
            result.push_back(std::move(info));
        }
        return result;
    }

private:
    static CGEventRef event_callback(CGEventTapProxy, CGEventType type, CGEventRef event, void* refcon) {
        auto* self = static_cast<MacInputPlatform*>(refcon);
        if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
            if (self->tap_) CGEventTapEnable(self->tap_, true);
            return event;
        }
        InputEvent converted;
        converted.timestamp_us = CGEventGetTimestamp(event) / 1000;
        converted.x = static_cast<int32_t>(CGEventGetLocation(event).x);
        converted.y = static_cast<int32_t>(CGEventGetLocation(event).y);
        converted.dx = static_cast<int32_t>(CGEventGetIntegerValueField(event, kCGMouseEventDeltaX));
        converted.dy = static_cast<int32_t>(CGEventGetIntegerValueField(event, kCGMouseEventDeltaY));
        converted.modifiers = static_cast<uint32_t>(CGEventGetFlags(event));
        converted.modifiers = 0;
        const CGEventFlags flags = CGEventGetFlags(event);
        if (flags & kCGEventFlagMaskShift) converted.modifiers |= modifier_shift;
        if (flags & kCGEventFlagMaskControl) converted.modifiers |= modifier_control;
        if (flags & kCGEventFlagMaskAlternate) converted.modifiers |= modifier_alt;
        if (flags & kCGEventFlagMaskCommand) converted.modifiers |= modifier_command;
        converted.source_platform = Platform::macos;
        static uint32_t callback_log_count = 0;
        if (type == kCGEventMouseMoved && callback_log_count < 20) {
            mac_input_log("event mouse x=%g y=%g dx=%lld dy=%lld", CGEventGetLocation(event).x,
                          CGEventGetLocation(event).y,
                          CGEventGetIntegerValueField(event, kCGMouseEventDeltaX),
                          CGEventGetIntegerValueField(event, kCGMouseEventDeltaY));
            ++callback_log_count;
        }
        const auto source = CGEventGetIntegerValueField(event, kCGEventSourceUnixProcessID);
        if (source == 0x4c4b56) return event;

        switch (type) {
            case kCGEventMouseMoved: converted.kind = InputKind::mouse_move; break;
            case kCGEventLeftMouseDown: case kCGEventLeftMouseDragged: converted.kind = type == kCGEventLeftMouseDragged ? InputKind::mouse_move : InputKind::mouse_button_down; converted.button = 0; break;
            case kCGEventLeftMouseUp: converted.kind = InputKind::mouse_button_up; converted.button = 0; break;
            case kCGEventRightMouseDown: case kCGEventRightMouseDragged: converted.kind = type == kCGEventRightMouseDragged ? InputKind::mouse_move : InputKind::mouse_button_down; converted.button = 1; break;
            case kCGEventRightMouseUp: converted.kind = InputKind::mouse_button_up; converted.button = 1; break;
            case kCGEventOtherMouseDown: case kCGEventOtherMouseDragged: converted.kind = type == kCGEventOtherMouseDragged ? InputKind::mouse_move : InputKind::mouse_button_down; converted.button = CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber); break;
            case kCGEventOtherMouseUp: converted.kind = InputKind::mouse_button_up; converted.button = CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber); break;
            case kCGEventScrollWheel: converted.kind = InputKind::mouse_wheel; converted.wheel_y = CGEventGetIntegerValueField(event, kCGScrollWheelEventDeltaAxis1); converted.wheel_x = CGEventGetIntegerValueField(event, kCGScrollWheelEventDeltaAxis2); break;
            case kCGEventKeyDown: converted.kind = InputKind::key_down; converted.key = CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode); break;
            case kCGEventKeyUp: converted.kind = InputKind::key_up; converted.key = CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode); break;
            default: return event;
        }
        converted.sequence = ++self->sequence_;
        if (converted.kind == InputKind::key_down) self->pressed_.insert(converted.key);
        if (converted.kind == InputKind::key_up) self->pressed_.erase(converted.key);
        const bool consume = self->handler_ ? self->handler_(converted) : false;
        return consume ? nullptr : event;
    }

    EventHandler handler_;

    CFMachPortRef tap_ = nullptr;
    CFRunLoopRef run_loop_ = nullptr;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::mutex mutex_;
    std::set<CGKeyCode> pressed_;
    uint64_t sequence_ = 0;
};

std::unique_ptr<InputPlatform> create_input_platform() { return std::make_unique<MacInputPlatform>(); }

} // namespace lan_kvm

#endif
