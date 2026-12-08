#pragma once

#include "lan_kvm/discovery.hpp"
#include "lan_kvm/settings.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace lan_kvm {

enum class AppState : uint8_t {
    stopped,
    discovering,
    waiting,
    connecting,
    connected,
    error,
};

class AppController {
public:
    using StateHandler = std::function<void(AppState, const std::string&)>;
    using PeerHandler = std::function<void(const DiscoveredPeer&)>;

    explicit AppController(AppSettings settings);
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    void set_state_handler(StateHandler handler);
    void set_peer_handler(PeerHandler handler);
    bool start(std::string& error);
    void connect_now();
    void disconnect();
    void apply_settings(AppSettings settings);
    AppSettings settings() const;
    AppState state() const;
    std::string status_message() const;

private:
    void discovery_loop();
    void listen_loop();
    void connect_to_peer(DiscoveredPeer peer);
    void on_peer(const DiscoveredPeer& peer);
    void set_state(AppState state, std::string message);
    static uintptr_t create_listener(uint16_t port, std::string& error);

    mutable std::mutex mutex_;
    AppSettings settings_;
    AppState state_ = AppState::stopped;
    std::string status_message_;
    StateHandler state_handler_;
    PeerHandler peer_handler_;
    std::unique_ptr<Discovery> discovery_;
    std::unique_ptr<Session> session_;
    std::thread discovery_thread_;
    std::thread session_thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
};

} // namespace lan_kvm
