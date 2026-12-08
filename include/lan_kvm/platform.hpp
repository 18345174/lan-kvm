#pragma once

#include "lan_kvm/protocol.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lan_kvm {

class InputPlatform {
public:
    // Return true when the native event must be consumed by the local OS.
    using EventHandler = std::function<bool(const InputEvent&)>;
    virtual ~InputPlatform() = default;

    virtual bool start(EventHandler handler, std::string& error) = 0;
    virtual void stop() = 0;
    virtual bool inject(const InputEvent& event, std::string& error) = 0;
    virtual void move_cursor_to(int32_t x, int32_t y) = 0;
    virtual void set_cursor_visible(bool visible) = 0;
    virtual void set_cursor_captured(bool captured) = 0;
    virtual void release_all() = 0;
    virtual std::vector<ScreenInfo> screens() const = 0;
};

class ClipboardPlatform {
public:
    using ChangeHandler = std::function<void(ClipboardKind kind, const std::vector<uint8_t>& data)>;
    virtual ~ClipboardPlatform() = default;

    virtual bool start(ChangeHandler handler, std::string& error) = 0;
    virtual void stop() = 0;
    virtual bool read(ClipboardKind kind, std::vector<uint8_t>& data, std::string& error) = 0;
    virtual bool write(ClipboardKind kind, const std::vector<uint8_t>& data, std::string& error) = 0;
};

std::unique_ptr<InputPlatform> create_input_platform();
std::unique_ptr<ClipboardPlatform> create_clipboard_platform();

} // namespace lan_kvm
