#if defined(__APPLE__)

#include "lan_kvm/platform.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>

#include <atomic>
#include <mutex>
#include <set>
#include <thread>

namespace lan_kvm {

class MacInputPlatform final : public InputPlatform {
public:
    ~MacInputPlatform() override { stop(); }

    bool start(EventHandler handler, std::string& error) override {
        if (!AXIsProcessTrusted()) {
            error = "macOS Accessibility permission is required";
            return false;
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
            cg_event = CGEventCreateKeyboardEvent(nullptr, static_cast<CGKeyCode>(windows_vk_to_mac_key(event.key)),
                                                   event.kind == InputKind::key_down);
            CGEventFlags flags = 0;
            if (event.modifiers & modifier_command) flags |= kCGEventFlagMaskCommand;
            if (event.modifiers & modifier_shift) flags |= kCGEventFlagMaskShift;
            if (event.modifiers & modifier_control) flags |= kCGEventFlagMaskControl;
            if (event.modifiers & modifier_alt) flags |= kCGEventFlagMaskAlternate;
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
        uint32_t display_count = 0;
        if (CGGetActiveDisplayList(0, nullptr, &display_count) != kCGErrorSuccess) return result;
        std::vector<CGDirectDisplayID> display_ids(display_count);
        if (CGGetActiveDisplayList(display_count, display_ids.data(), &display_count) != kCGErrorSuccess) return result;
        const CGDirectDisplayID primary_id = CGMainDisplayID();
        for (CGDirectDisplayID display_id : display_ids) {
            const CGRect frame = CGDisplayBounds(display_id);
            ScreenInfo info;
            info.id = "display-" + std::to_string(display_id);
            info.x = static_cast<int32_t>(frame.origin.x);
            info.y = static_cast<int32_t>(frame.origin.y);
            info.width = static_cast<int32_t>(frame.size.width);
            info.height = static_cast<int32_t>(frame.size.height);
            info.scale = 1.0f;
            info.primary = display_id == primary_id;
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

    static uint16_t windows_vk_to_mac_key(uint16_t vk) {
        static const uint16_t letters[] = {0, 1, 2, 3, 4, 5, 11, 6, 7, 38, 40, 37, 46, 45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 16, 6, 10};
        if (vk >= 'A' && vk <= 'Z') return letters[vk - 'A'];
        if (vk >= '0' && vk <= '9') {
            static const uint16_t digits[] = {29, 18, 19, 20, 21, 23, 22, 26, 28, 25};
            return digits[vk - '0'];
        }
        switch (vk) {
            case 0x0D: return 36; // VK_RETURN
            case 0x09: return 48; // VK_TAB
            case 0x20: return 49; // VK_SPACE
            case 0x08: return 51; // VK_BACK
            case 0x1B: return 53; // VK_ESCAPE
            case 0x10: return 56; // VK_SHIFT
            case 0x11: return 59; // VK_CONTROL
            case 0x12: return 58; // VK_MENU
            case 0x5B: case 0x5C: return 55; // VK_LWIN/VK_RWIN
            case 0x25: return 123; // VK_LEFT
            case 0x27: return 124; // VK_RIGHT
            case 0x28: return 125; // VK_DOWN
            case 0x26: return 126; // VK_UP
            case 0x2E: return 117; // VK_DELETE
            case 0x24: return 115; // VK_HOME
            case 0x23: return 119; // VK_END
            default: return vk;
        }
    }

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
