#include "lan_kvm/frame.hpp"

#include <algorithm>
#include <cstring>

namespace lan_kvm {

namespace {
void put_be16(std::vector<uint8_t>& data, uint16_t value) {
    data.push_back(static_cast<uint8_t>(value >> 8));
    data.push_back(static_cast<uint8_t>(value));
}

void put_be32(std::vector<uint8_t>& data, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        data.push_back(static_cast<uint8_t>(value >> shift));
    }
}

void put_be64(std::vector<uint8_t>& data, uint64_t value) {
    for (int shift = 56; shift >= 0; shift -= 8) {
        data.push_back(static_cast<uint8_t>(value >> shift));
    }
}
}

void ByteWriter::u8(uint8_t value) { data_.push_back(value); }
void ByteWriter::u16(uint16_t value) { put_be16(data_, value); }
void ByteWriter::u32(uint32_t value) { put_be32(data_, value); }
void ByteWriter::u64(uint64_t value) { put_be64(data_, value); }
void ByteWriter::i32(int32_t value) { u32(static_cast<uint32_t>(value)); }
void ByteWriter::boolean(bool value) { u8(value ? 1 : 0); }

void ByteWriter::string(const std::string& value) {
    u32(static_cast<uint32_t>(value.size()));
    raw(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(value.data()), value.size()));
}

void ByteWriter::bytes(std::span<const uint8_t> value) {
    u32(static_cast<uint32_t>(value.size()));
    raw(value);
}

void ByteWriter::raw(std::span<const uint8_t> value) {
    data_.insert(data_.end(), value.begin(), value.end());
}

bool ByteReader::u8(uint8_t& value) {
    if (remaining() < 1) return false;
    value = data_[offset_++];
    return true;
}

bool ByteReader::u16(uint16_t& value) {
    if (remaining() < 2) return false;
    value = static_cast<uint16_t>(data_[offset_] << 8 | data_[offset_ + 1]);
    offset_ += 2;
    return true;
}

bool ByteReader::u32(uint32_t& value) {
    if (remaining() < 4) return false;
    value = (static_cast<uint32_t>(data_[offset_]) << 24) |
            (static_cast<uint32_t>(data_[offset_ + 1]) << 16) |
            (static_cast<uint32_t>(data_[offset_ + 2]) << 8) |
            static_cast<uint32_t>(data_[offset_ + 3]);
    offset_ += 4;
    return true;
}

bool ByteReader::u64(uint64_t& value) {
    if (remaining() < 8) return false;
    value = 0;
    for (int i = 0; i < 8; ++i) value = (value << 8) | data_[offset_ + i];
    offset_ += 8;
    return true;
}

bool ByteReader::i32(int32_t& value) {
    uint32_t raw_value = 0;
    if (!u32(raw_value)) return false;
    value = static_cast<int32_t>(raw_value);
    return true;
}

bool ByteReader::boolean(bool& value) {
    uint8_t raw_value = 0;
    if (!u8(raw_value)) return false;
    value = raw_value != 0;
    return true;
}

bool ByteReader::string(std::string& value) {
    std::vector<uint8_t> raw_value;
    if (!bytes(raw_value)) return false;
    value.assign(reinterpret_cast<const char*>(raw_value.data()), raw_value.size());
    return true;
}

bool ByteReader::bytes(std::vector<uint8_t>& value) {
    uint32_t size = 0;
    if (!u32(size) || size > kMaxFrameBytes || remaining() < size) return false;
    value.assign(data_.begin() + static_cast<std::ptrdiff_t>(offset_),
                 data_.begin() + static_cast<std::ptrdiff_t>(offset_ + size));
    offset_ += size;
    return true;
}

bool ByteReader::raw(size_t count, std::span<const uint8_t>& value) {
    if (remaining() < count) return false;
    value = data_.subspan(offset_, count);
    offset_ += count;
    return true;
}

std::vector<uint8_t> FrameCodec::encode(const Frame& frame) {
    ByteWriter writer;
    writer.u32(kProtocolMagic);
    writer.u16(kProtocolVersion);
    writer.u16(static_cast<uint16_t>(frame.type));
    writer.u32(static_cast<uint32_t>(frame.payload.size()));
    writer.raw(frame.payload);
    return writer.data();
}

bool FrameCodec::decode(std::span<const uint8_t> bytes, Frame& frame, std::string& error) {
    ByteReader reader(bytes);
    uint32_t magic = 0;
    uint16_t version = 0;
    uint16_t type = 0;
    uint32_t size = 0;
    std::span<const uint8_t> payload;
    if (!reader.u32(magic) || !reader.u16(version) || !reader.u16(type) || !reader.u32(size)) {
        error = "truncated frame header";
        return false;
    }
    if (magic != kProtocolMagic || version != kProtocolVersion) {
        error = "unsupported frame version";
        return false;
    }
    if (size > kMaxFrameBytes || !reader.raw(size, payload) || reader.remaining() != 0) {
        error = "invalid frame payload size";
        return false;
    }
    frame.type = static_cast<MessageType>(type);
    frame.payload.assign(payload.begin(), payload.end());
    return true;
}

Frame make_hello_frame(const Hello& hello, MessageType type) {
    ByteWriter writer;
    writer.string(hello.device_id);
    writer.string(hello.display_name);
    writer.u8(static_cast<uint8_t>(hello.platform));
    writer.string(hello.pairing_id);
    writer.string(hello.auth_proof);
    writer.u32(static_cast<uint32_t>(hello.screens.size()));
    for (const auto& screen : hello.screens) {
        writer.string(screen.id);
        writer.i32(screen.x); writer.i32(screen.y);
        writer.i32(screen.width); writer.i32(screen.height);
        writer.u32(static_cast<uint32_t>(screen.scale * 100.0f));
        writer.boolean(screen.primary);
    }
    return {type, writer.data()};
}

bool parse_hello_frame(const Frame& frame, Hello& hello, std::string& error) {
    if (frame.type != MessageType::hello && frame.type != MessageType::hello_ack) {
        error = "not a hello frame";
        return false;
    }
    ByteReader reader(frame.payload);
    uint8_t platform = 0;
    uint32_t count = 0;
    if (!reader.string(hello.device_id) || !reader.string(hello.display_name) || !reader.u8(platform) ||
        !reader.string(hello.pairing_id) || !reader.string(hello.auth_proof) || !reader.u32(count) || count > 32) {
        error = "invalid hello payload";
        return false;
    }
    hello.platform = static_cast<Platform>(platform);
    hello.screens.clear();
    for (uint32_t i = 0; i < count; ++i) {
        ScreenInfo screen;
        uint32_t scale = 100;
        if (!reader.string(screen.id) || !reader.i32(screen.x) || !reader.i32(screen.y) ||
            !reader.i32(screen.width) || !reader.i32(screen.height) || !reader.u32(scale) ||
            !reader.boolean(screen.primary)) {
            error = "invalid hello screen";
            return false;
        }
        screen.scale = static_cast<float>(scale) / 100.0f;
        hello.screens.push_back(std::move(screen));
    }
    return reader.remaining() == 0;
}

Frame make_input_frame(const InputEvent& event) {
    ByteWriter writer;
    writer.u8(static_cast<uint8_t>(event.kind));
    writer.u64(event.sequence); writer.u64(event.timestamp_us);
    writer.i32(event.x); writer.i32(event.y); writer.i32(event.dx); writer.i32(event.dy);
    writer.i32(event.wheel_x); writer.i32(event.wheel_y);
    writer.u16(event.button); writer.u16(event.key); writer.u32(event.modifiers);
    writer.boolean(event.injected); writer.u8(static_cast<uint8_t>(event.source_platform));
    return {MessageType::input_event, writer.data()};
}

bool parse_input_frame(const Frame& frame, InputEvent& event, std::string& error) {
    if (frame.type != MessageType::input_event) { error = "not an input frame"; return false; }
    ByteReader reader(frame.payload);
    uint8_t kind = 0;
    if (!reader.u8(kind) || !reader.u64(event.sequence) || !reader.u64(event.timestamp_us) ||
        !reader.i32(event.x) || !reader.i32(event.y) || !reader.i32(event.dx) || !reader.i32(event.dy) ||
        !reader.i32(event.wheel_x) || !reader.i32(event.wheel_y) || !reader.u16(event.button) ||
        !reader.u16(event.key) || !reader.u32(event.modifiers) || !reader.boolean(event.injected)) {
        error = "invalid input payload";
        return false;
    }
    uint8_t source_platform = 0;
    if (!reader.u8(source_platform)) { error = "invalid input source platform"; return false; }
    event.kind = static_cast<InputKind>(kind);
    event.source_platform = static_cast<Platform>(source_platform);
    return reader.remaining() == 0;
}

Frame make_clipboard_offer_frame(const ClipboardOffer& offer) {
    ByteWriter writer;
    writer.u64(offer.id); writer.u8(static_cast<uint8_t>(offer.kind)); writer.u64(offer.size);
    writer.string(offer.sha256); writer.string(offer.name);
    return {MessageType::clipboard_offer, writer.data()};
}

bool parse_clipboard_offer_frame(const Frame& frame, ClipboardOffer& offer, std::string& error) {
    if (frame.type != MessageType::clipboard_offer) { error = "not a clipboard offer"; return false; }
    ByteReader reader(frame.payload);
    uint8_t kind = 0;
    if (!reader.u64(offer.id) || !reader.u8(kind) || !reader.u64(offer.size) ||
        !reader.string(offer.sha256) || !reader.string(offer.name) || offer.size > kMaxClipboardBytes) {
        error = "invalid clipboard offer";
        return false;
    }
    offer.kind = static_cast<ClipboardKind>(kind);
    return reader.remaining() == 0;
}

Frame make_clipboard_chunk_frame(const ClipboardChunk& chunk) {
    ByteWriter writer;
    writer.u64(chunk.id); writer.u64(chunk.offset); writer.bytes(chunk.data);
    return {MessageType::clipboard_chunk, writer.data()};
}

bool parse_clipboard_chunk_frame(const Frame& frame, ClipboardChunk& chunk, std::string& error) {
    if (frame.type != MessageType::clipboard_chunk) { error = "not a clipboard chunk"; return false; }
    ByteReader reader(frame.payload);
    if (!reader.u64(chunk.id) || !reader.u64(chunk.offset) || !reader.bytes(chunk.data) ||
        chunk.data.size() > 1024 * 1024) {
        error = "invalid clipboard chunk";
        return false;
    }
    return reader.remaining() == 0;
}

} // namespace lan_kvm
