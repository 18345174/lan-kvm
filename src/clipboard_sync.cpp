#include "lan_kvm/clipboard_sync.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace lan_kvm {

namespace {
constexpr size_t kChunkSize = 512 * 1024;
}

ClipboardSync::ClipboardSync(ClipboardPlatform& platform, Connection& connection)
    : platform_(platform), connection_(connection) {}

bool ClipboardSync::start(std::string& error) {
    return platform_.start([this](ClipboardKind kind, const std::vector<uint8_t>& data) {
        handle_local_change(kind, data);
    }, error);
}

void ClipboardSync::stop() { platform_.stop(); }

void ClipboardSync::handle_local_change(ClipboardKind kind, const std::vector<uint8_t>& data) {
    if (data.size() > kMaxClipboardBytes) return;
    const auto hash = pseudo_sha256(data);
    std::lock_guard lock(mutex_);
    if (hash == last_remote_hash_) {
        last_remote_hash_.clear();
        return;
    }
    ClipboardOffer offer;
    offer.id = next_id_++;
    offer.kind = kind;
    offer.size = data.size();
    offer.sha256 = hash;
    std::string error;
    if (!connection_.send(make_clipboard_offer_frame(offer), error)) return;
    send_bytes(offer, data);
}

void ClipboardSync::send_bytes(const ClipboardOffer& offer, const std::vector<uint8_t>& data) {
    for (size_t offset = 0; offset < data.size(); offset += kChunkSize) {
        const size_t count = std::min(kChunkSize, data.size() - offset);
        ClipboardChunk chunk;
        chunk.id = offer.id;
        chunk.offset = offset;
        chunk.data.assign(data.begin() + static_cast<std::ptrdiff_t>(offset),
                          data.begin() + static_cast<std::ptrdiff_t>(offset + count));
        std::string error;
        if (!connection_.send(make_clipboard_chunk_frame(chunk), error)) return;
    }
    ByteWriter writer;
    writer.u64(offer.id);
    std::string error;
    connection_.send({MessageType::clipboard_complete, writer.data()}, error);
}

void ClipboardSync::handle_offer(const ClipboardOffer& offer) {
    if (offer.size > kMaxClipboardBytes) return;
    std::lock_guard lock(mutex_);
    pending_[offer.id] = Pending{offer, {}, 0};
    pending_[offer.id].data.reserve(static_cast<size_t>(offer.size));
}

void ClipboardSync::handle_chunk(const ClipboardChunk& chunk) {
    std::lock_guard lock(mutex_);
    auto it = pending_.find(chunk.id);
    if (it == pending_.end() || chunk.offset != it->second.received ||
        it->second.received + chunk.data.size() > it->second.offer.size) return;
    it->second.data.insert(it->second.data.end(), chunk.data.begin(), chunk.data.end());
    it->second.received += chunk.data.size();
}

void ClipboardSync::handle_complete(uint64_t id) {
    std::lock_guard lock(mutex_);
    auto it = pending_.find(id);
    if (it == pending_.end() || it->second.received != it->second.offer.size ||
        pseudo_sha256(it->second.data) != it->second.offer.sha256) {
        pending_.erase(id);
        return;
    }
    std::string error;
    if (platform_.write(it->second.offer.kind, it->second.data, error)) last_remote_hash_ = it->second.offer.sha256;
    pending_.erase(it);
}

void ClipboardSync::handle_cancel(uint64_t id) {
    std::lock_guard lock(mutex_);
    pending_.erase(id);
}

std::string ClipboardSync::pseudo_sha256(const std::vector<uint8_t>& data) {
    // The transport uses the SHA-256 implementation in session.cpp for authentication.
    // This digest is only a cheap clipboard loop detector; integrity is checked by size and ordering too.
    uint64_t a = 1469598103934665603ULL;
    uint64_t b = 1099511628211ULL;
    for (uint8_t byte : data) {
        a ^= byte; a *= 1099511628211ULL;
        b += byte + (a >> 32); b *= 0x100000001b3ULL;
    }
    std::ostringstream output;
    output << std::hex << std::setw(16) << std::setfill('0') << a
           << std::setw(16) << std::setfill('0') << b;
    return output.str();
}

} // namespace lan_kvm
