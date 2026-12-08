#include "lan_kvm/input_router.hpp"

#include <algorithm>

namespace lan_kvm {

InputRouter::InputRouter(InputPlatform& platform) : platform_(platform) {}

void InputRouter::set_edge_config(EdgeConfig config) { edge_ = config; }
void InputRouter::set_send_handler(SendHandler handler) { send_ = std::move(handler); }
void InputRouter::set_mode_handler(ModeHandler handler) { mode_handler_ = std::move(handler); }
void InputRouter::set_enter_handler(EnterHandler handler) { enter_handler_ = std::move(handler); }
void InputRouter::set_leave_handler(LeaveHandler handler) { leave_handler_ = std::move(handler); }
void InputRouter::set_remote_target(bool target) { remote_target_ = target; }

bool InputRouter::start(std::string& error) {
    const auto displays = platform_.screens();
    for (const auto& display : displays) {
        if (display.primary) left_edge_ = display.x;
        if (display.primary) right_edge_ = std::max(right_edge_, display.x + display.width);
    }
    if (displays.empty()) return platform_.start([this](const InputEvent&) { return false; }, error);
    if (right_edge_ == 0) {
        left_edge_ = displays.front().x;
        right_edge_ = displays.front().x + displays.front().width;
    }
    return platform_.start([this](const InputEvent& event) {
        std::lock_guard lock(mutex_);
        if (mode_ == ControlMode::local) {
            handle_local(event);
            return false;
        }
        if (remote_target_) {
            if (should_leave(event)) {
                if (leave_handler_) leave_handler_();
                mode_ = ControlMode::local;
                edge_armed_ = false;
                if (mode_handler_) mode_handler_(mode_);
                return true;
            }
            return true;
        }
        handle_remote_local_event(event);
        return true;
    }, error);
}

void InputRouter::stop() { platform_.stop(); }

void InputRouter::set_mode(ControlMode mode) {
    std::lock_guard lock(mutex_);
    if (mode_ == mode) return;
    mode_ = mode;
    edge_armed_ = mode == ControlMode::local;
    if (mode_handler_) mode_handler_(mode_);
}

ControlMode InputRouter::mode() const {
    std::lock_guard lock(mutex_);
    return mode_;
}

void InputRouter::handle_local(const InputEvent& event) {
    if (edge_.enabled && edge_armed_ && should_enter(event) && send_) {
        std::string error;
        if (enter_handler_ && !enter_handler_(error)) return;
        if (send_(event, error)) {
            mode_ = ControlMode::remote;
            edge_armed_ = false;
            if (mode_handler_) mode_handler_(mode_);
        }
        return;
    }
    if (event.kind == InputKind::mouse_move && event.x > edge_.margin_px + edge_.hysteresis_px) edge_armed_ = true;
}

void InputRouter::handle_remote_local_event(const InputEvent& event) {
    if (event.kind == InputKind::mouse_move && send_) {
        std::string error;
        send_(event, error);
    } else if (event.kind != InputKind::mouse_move && send_) {
        std::string error;
        send_(event, error);
    }
}

bool InputRouter::should_enter(const InputEvent& event) const {
    return edge_.right_edge_enters && event.kind == InputKind::mouse_move &&
           event.x >= right_edge_ - edge_.margin_px;
}

bool InputRouter::should_leave(const InputEvent& event) const {
    return edge_.left_edge_leaves && event.kind == InputKind::mouse_move &&
           event.x <= left_edge_ + edge_.margin_px && event.dx < 0;
}

void InputRouter::handle_remote(const InputEvent& event, std::string& error) {
    if (!platform_.inject(event, error)) return;
}

void InputRouter::release_remote_keys() { platform_.release_all(); }

} // namespace lan_kvm
