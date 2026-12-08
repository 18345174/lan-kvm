#pragma once

#include "lan_kvm/connection.hpp"
#include "lan_kvm/platform.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace lan_kvm {

class ClipboardSync {
public:
    ClipboardSync(ClipboardPlatform& platform, Connection& connection);
    bool start(std::string& error);
    void stop();
    void handle_offer(const ClipboardOffer& offer);
    void handle_chunk(const ClipboardChunk& chunk);
    void handle_complete(uint64_t id);
    void handle_cancel(uint64_t id);

private:
    struct Pending {
        ClipboardOffer offer;
        std::vector<uint8_t> data;
        uint64_t received = 0;
    };

    void handle_local_change(ClipboardKind kind, const std::vector<uint8_t>& data);
    void send_bytes(const ClipboardOffer& offer, const std::vector<uint8_t>& data);
    static std::string pseudo_sha256(const std::vector<uint8_t>& data);

    ClipboardPlatform& platform_;
    Connection& connection_;
    std::mutex mutex_;
    std::map<uint64_t, Pending> pending_;
    std::string last_remote_hash_;
    uint64_t next_id_ = 1;
};

} // namespace lan_kvm
