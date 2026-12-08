#pragma once

#include "lan_kvm/protocol.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lan_kvm {

struct Frame {
    MessageType type = MessageType::error;
    std::vector<uint8_t> payload;
};

class FrameCodec {
public:
    static std::vector<uint8_t> encode(const Frame& frame);
    static bool decode(std::span<const uint8_t> bytes, Frame& frame, std::string& error);
};

class ByteWriter {
public:
    void u8(uint8_t value);
    void u16(uint16_t value);
    void u32(uint32_t value);
    void u64(uint64_t value);
    void i32(int32_t value);
    void boolean(bool value);
    void string(const std::string& value);
    void bytes(std::span<const uint8_t> value);
    void raw(std::span<const uint8_t> value);
    const std::vector<uint8_t>& data() const { return data_; }

private:
    std::vector<uint8_t> data_;
};

class ByteReader {
public:
    explicit ByteReader(std::span<const uint8_t> data) : data_(data) {}

    bool u8(uint8_t& value);
    bool u16(uint16_t& value);
    bool u32(uint32_t& value);
    bool u64(uint64_t& value);
    bool i32(int32_t& value);
    bool boolean(bool& value);
    bool string(std::string& value);
    bool bytes(std::vector<uint8_t>& value);
    bool raw(size_t count, std::span<const uint8_t>& value);
    size_t remaining() const { return data_.size() - offset_; }

private:
    std::span<const uint8_t> data_;
    size_t offset_ = 0;
};

Frame make_hello_frame(const Hello& hello, MessageType type = MessageType::hello);
bool parse_hello_frame(const Frame& frame, Hello& hello, std::string& error);
Frame make_input_frame(const InputEvent& event);
bool parse_input_frame(const Frame& frame, InputEvent& event, std::string& error);
Frame make_clipboard_offer_frame(const ClipboardOffer& offer);
bool parse_clipboard_offer_frame(const Frame& frame, ClipboardOffer& offer, std::string& error);
Frame make_clipboard_chunk_frame(const ClipboardChunk& chunk);
bool parse_clipboard_chunk_frame(const Frame& frame, ClipboardChunk& chunk, std::string& error);

} // namespace lan_kvm
