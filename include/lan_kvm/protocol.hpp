#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lan_kvm {

constexpr uint32_t kProtocolMagic = 0x4C4B5631; // LKV1
constexpr uint16_t kProtocolVersion = 1;
constexpr uint32_t kMaxFrameBytes = 64 * 1024 * 1024;
constexpr uint32_t kMaxClipboardBytes = 32 * 1024 * 1024;

enum class MessageType : uint16_t {
    hello = 1,
    hello_ack = 2,
    ping = 3,
    pong = 4,
    input_event = 10,
    input_release_all = 11,
    cursor_enter = 12,
    cursor_leave = 13,
    clipboard_offer = 20,
    clipboard_request = 21,
    clipboard_chunk = 22,
    clipboard_complete = 23,
    clipboard_cancel = 24,
    layout_update = 30,
    disconnect = 40,
    error = 100,
};

enum class InputKind : uint8_t {
    mouse_move = 1,
    mouse_button_down = 2,
    mouse_button_up = 3,
    mouse_wheel = 4,
    key_down = 5,
    key_up = 6,
    hotkey = 7,
};

enum class ClipboardKind : uint8_t {
    text = 1,
    html = 2,
    rtf = 3,
    png = 4,
    file_list = 5,
};

enum class Platform : uint8_t {
    macos = 1,
    windows = 2,
};

enum InputModifier : uint32_t {
    modifier_shift = 1u << 0,
    modifier_control = 1u << 1,
    modifier_alt = 1u << 2,
    modifier_command = 1u << 3,
};

struct InputEvent {
    InputKind kind = InputKind::mouse_move;
    uint64_t sequence = 0;
    uint64_t timestamp_us = 0;
    int32_t x = 0;
    int32_t y = 0;
    int32_t dx = 0;
    int32_t dy = 0;
    int32_t wheel_x = 0;
    int32_t wheel_y = 0;
    uint16_t button = 0;
    uint16_t key = 0;
    uint32_t modifiers = 0;
    bool injected = false;
    Platform source_platform = Platform::macos;
};

struct ClipboardOffer {
    uint64_t id = 0;
    ClipboardKind kind = ClipboardKind::text;
    uint64_t size = 0;
    std::string sha256;
    std::string name;
};

struct ClipboardChunk {
    uint64_t id = 0;
    uint64_t offset = 0;
    std::vector<uint8_t> data;
};

struct ScreenInfo {
    std::string id;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
    float scale = 1.0f;
    bool primary = false;
};

struct Hello {
    std::string device_id;
    std::string display_name;
    Platform platform = Platform::macos;
    std::string pairing_id;
    std::string auth_proof;
    std::vector<ScreenInfo> screens;
};

} // namespace lan_kvm
