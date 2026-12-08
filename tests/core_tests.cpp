#include "lan_kvm/frame.hpp"

#include <cassert>
#include <iostream>

using namespace lan_kvm;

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
    std::cout << "core tests passed\n";
}
