#pragma once

#include "lan_kvm/platform.hpp"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace lan_kvm {

enum class ControlMode : uint8_t {
    local,
    remote,
};

struct EdgeConfig {
    int32_t margin_px = 2;
    int32_t hysteresis_px = 12;
    bool enabled = true;
    bool right_edge_enters = true;
    bool left_edge_leaves = true;
};

class InputRouter {
public:
    using SendHandler = std::function<bool(const InputEvent&, std::string&)>;
    using ModeHandler = std::function<void(ControlMode)>;
    using EnterHandler = std::function<bool(std::string&)>;
    using LeaveHandler = std::function<void()>;

    explicit InputRouter(InputPlatform& platform);
    void set_edge_config(EdgeConfig config);
    void set_send_handler(SendHandler handler);
    void set_mode_handler(ModeHandler handler);
    void set_enter_handler(EnterHandler handler);
    void set_leave_handler(LeaveHandler handler);
    void set_remote_target(bool target);
    bool start(std::string& error);
    void stop();
    void set_mode(ControlMode mode);
    ControlMode mode() const;
    void handle_remote(const InputEvent& event, std::string& error);
    void release_remote_keys();

private:
    void handle_local(const InputEvent& event);
    void handle_remote_local_event(const InputEvent& event);
    bool should_enter(const InputEvent& event) const;
    bool should_leave(const InputEvent& event) const;

    InputPlatform& platform_;
    EdgeConfig edge_;
    SendHandler send_;
    ModeHandler mode_handler_;
    EnterHandler enter_handler_;
    LeaveHandler leave_handler_;
    mutable std::mutex mutex_;
    ControlMode mode_ = ControlMode::local;
    bool edge_armed_ = true;
    bool remote_target_ = false;
    int32_t left_edge_ = 0;
    int32_t right_edge_ = 0;
    uint64_t last_sequence_ = 0;
};

} // namespace lan_kvm
