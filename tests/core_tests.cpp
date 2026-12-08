#include "lan_kvm/frame.hpp"
#include "lan_kvm/input_router.hpp"
#include "lan_kvm/key_mapping.hpp"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace lan_kvm;

namespace {
class FakeInputPlatform final : public InputPlatform {
public:
    bool start(EventHandler handler, std::string&) override {
        handler_ = std::move(handler);
        return true;
    }

    void stop() override {}

    bool inject(const InputEvent&, std::string&) override { return true; }

    void move_cursor_to(int32_t, int32_t) override {}
    void set_cursor_visible(bool) override {}
    void set_cursor_captured(bool) override {}
    void release_all() override {}

    std::vector<ScreenInfo> screens() const override {
        return {{"primary", 0, 0, 1920, 1080, 1.0f, true}};
    }

    bool emit(const InputEvent& event) { return handler_ && handler_(event); }

private:
    EventHandler handler_;
};
}

int main() {
    InputEvent input;
    input.kind = InputKind::key_down;
    input.sequence = 42;
    input.key = 55;
    input.modifiers = 7;
    const Frame encoded_input = make_input_frame(input);
    const auto wire = FrameCodec::encode(encoded_input);
    Frame decoded_frame;
    std::string error;
    assert(FrameCodec::decode(wire, decoded_frame, error));
    InputEvent decoded_input;
    assert(parse_input_frame(decoded_frame, decoded_input, error));
    assert(decoded_input.sequence == input.sequence);
    assert(decoded_input.key == input.key);
    assert(decoded_input.modifiers == input.modifiers);

    ClipboardOffer offer;
    offer.id = 8; offer.kind = ClipboardKind::text; offer.size = 4; offer.sha256 = "hash"; offer.name = "log.txt";
    const Frame offer_frame = make_clipboard_offer_frame(offer);
    ClipboardOffer decoded_offer;
    assert(parse_clipboard_offer_frame(offer_frame, decoded_offer, error));
    assert(decoded_offer.id == offer.id && decoded_offer.name == offer.name);

    Hello hello;
    hello.device_id = "mac"; hello.display_name = "Mac"; hello.platform = Platform::macos;
    hello.pairing_id = "pair"; hello.auth_proof = "proof";
    hello.screens.push_back({"main", 0, 0, 1920, 1080, 2.0f, true});
    const Frame hello_frame = make_hello_frame(hello);
    Hello decoded_hello;
    assert(parse_hello_frame(hello_frame, decoded_hello, error));
    assert(decoded_hello.device_id == hello.device_id);
    assert(decoded_hello.screens.front().width == 1920);

    FakeInputPlatform platform;
    InputRouter router(platform);
    EdgeConfig edge;
    edge.margin_px = 2;
    router.set_edge_config(edge);
    router.set_remote_target(true);
    bool left_edge_seen = false;
    router.set_leave_handler([&] { left_edge_seen = true; });
    assert(router.start(error));
    router.set_mode(ControlMode::remote);

    // At the Windows desktop boundary, WH_MOUSE_LL may report x=0 and dx=0
    // because the cursor cannot move beyond the edge.
    InputEvent boundary;
    boundary.kind = InputKind::mouse_move;
    boundary.x = 0;
    boundary.y = 540;
    boundary.dx = 0;
    boundary.injected = true;
    assert(platform.emit(boundary));
    assert(left_edge_seen);
    assert(router.mode() == ControlMode::local);

    router.set_mode(ControlMode::remote);
    InputEvent injected_remote_move;
    injected_remote_move.kind = InputKind::mouse_move;
    injected_remote_move.x = 960;
    injected_remote_move.y = 540;
    injected_remote_move.injected = true;
    assert(!platform.emit(injected_remote_move));
    assert(router.mode() == ControlMode::remote);

    InputEvent emergency;
    emergency.kind = InputKind::key_down;
    emergency.key = 0x1B;
    emergency.source_platform = Platform::windows;
    emergency.modifiers = modifier_control | modifier_alt;
    emergency.injected = false;
    assert(platform.emit(emergency));
    assert(router.mode() == ControlMode::local);

    assert(mac_keycode_to_windows_vk(18) == '1');
    assert(mac_keycode_to_windows_vk(19) == '2');
    assert(mac_keycode_to_windows_vk(29) == '0');
    assert(mac_keycode_to_windows_vk(54) == 0x11); // Command -> Ctrl
    assert(mac_keycode_to_windows_vk(103) == 0x7A); // F11
    assert(mac_keycode_to_windows_vk(111) == 0x7B); // F12
    assert(windows_vk_to_mac_keycode('C') == 8);
    assert(windows_vk_to_mac_keycode(0x11, true) == 55); // Ctrl -> Command for shortcuts
    assert(windows_vk_to_mac_keycode(0xA2, true) == 55); // Left Ctrl -> Command
    assert(windows_vk_to_mac_keycode(0xA3, true) == 55); // Right Ctrl -> Command
    assert(windows_vk_to_mac_keycode(0x7A) == 103); // F11
    assert(windows_vk_to_mac_keycode(0x7B) == 111); // F12

    std::cout << "core tests passed\n";
}
