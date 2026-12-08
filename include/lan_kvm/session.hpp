#pragma once

#include "lan_kvm/clipboard_sync.hpp"
#include "lan_kvm/input_router.hpp"

#include <memory>
#include <string>

namespace lan_kvm {

struct SessionConfig {
    enum class Role { controller, target };
    std::string device_id;
    std::string display_name;
    std::string pairing_secret;
    uint16_t listen_port = 24800;
    bool allow_clipboard = true;
    bool allow_files = true;
    bool allow_images = true;
    Role role = Role::controller;
    EdgeConfig edge;
};

class Session {
public:
    explicit Session(SessionConfig config);
    ~Session();

    bool accept(uintptr_t native_socket, std::string& error);
    bool connect(const std::string& host, uint16_t port, std::string& error);
    void stop();
    ControlMode mode() const;

private:
    bool start_after_connect(std::string& error);
    void handle_frame(const Frame& frame);
    void handle_error(const std::string& error);
    std::string auth_proof() const;
    void send_release_all();

    SessionConfig config_;
    std::unique_ptr<InputPlatform> input_platform_;
    std::unique_ptr<ClipboardPlatform> clipboard_platform_;
    std::unique_ptr<Connection> connection_;
    std::unique_ptr<InputRouter> input_router_;
    std::unique_ptr<ClipboardSync> clipboard_sync_;
};

} // namespace lan_kvm
