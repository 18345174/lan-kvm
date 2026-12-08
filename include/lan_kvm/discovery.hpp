#pragma once

#include "lan_kvm/protocol.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <atomic>

namespace lan_kvm {

struct DiscoveredPeer {
    std::string device_id;
    std::string display_name;
    std::string address;
    uint16_t port = 0;
    Platform platform = Platform::macos;
};

class Discovery {
public:
    using PeerHandler = std::function<void(const DiscoveredPeer&)>;

    Discovery();
    ~Discovery();
    bool start(uint16_t agent_port, const Hello& hello, PeerHandler handler, std::string& error);
    void stop();
    void announce();

private:
    void loop();
    uint16_t agent_port_ = 0;
    Hello hello_;
    PeerHandler handler_;
    uintptr_t socket_ = 0;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

} // namespace lan_kvm
