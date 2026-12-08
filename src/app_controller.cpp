#include "lan_kvm/app_controller.hpp"

#include <chrono>
#include <cstdarg>
#include <cstring>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace lan_kvm {

namespace {
void controller_log(const char* format, ...) {
    FILE* file = std::fopen("/tmp/lan-kvm-input.log", "a");
    if (!file) return;
    va_list args;
    va_start(args, format);
    std::vfprintf(file, format, args);
    va_end(args);
    std::fputc('\n', file);
    std::fclose(file);
}

void close_socket(uintptr_t socket_fd) {
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(socket_fd));
#else
    close(static_cast<int>(socket_fd));
#endif
}
}

AppController::AppController(AppSettings settings) : settings_(std::move(settings)) {}

AppController::~AppController() { disconnect(); }

void AppController::set_state_handler(StateHandler handler) { std::lock_guard lock(mutex_); state_handler_ = std::move(handler); }
void AppController::set_peer_handler(PeerHandler handler) { std::lock_guard lock(mutex_); peer_handler_ = std::move(handler); }

bool AppController::start(std::string& error) {
    if (running_.exchange(true)) return true;
    stop_requested_.store(false);
    discovery_.reset();
    Hello hello;
    hello.device_id = settings_.device_name;
    hello.display_name = settings_.device_name;
#ifdef _WIN32
    hello.platform = Platform::windows;
#else
    hello.platform = Platform::macos;
#endif
    if (settings_.auto_discover) {
        discovery_ = std::make_unique<Discovery>();
        if (!discovery_->start(settings_.port, hello, [this](const DiscoveredPeer& peer) { on_peer(peer); }, error)) {
            running_.store(false);
            discovery_.reset();
            return false;
        }
    }
    set_state(settings_.role == SessionConfig::Role::target ? AppState::waiting : AppState::discovering,
              settings_.role == SessionConfig::Role::target ? "等待 Windows/Mac 控制端连接" : "正在发现局域网设备");
    if (discovery_) {
        discovery_thread_ = std::thread([this] { discovery_loop(); });
    }
    if (settings_.role == SessionConfig::Role::target) {
        session_thread_ = std::thread([this] { listen_loop(); });
    } else if (!settings_.peer_address.empty() && settings_.auto_connect) {
        connect_now();
    }
    return true;
}

void AppController::connect_now() {
    if (!running_.load() || settings_.role != SessionConfig::Role::controller) return;
    std::string address;
    {
        std::lock_guard lock(mutex_);
        address = settings_.peer_address;
    }
    if (address.empty()) {
        set_state(AppState::error, "请先填写目标电脑地址，或等待发现设备");
        return;
    }
    if (session_thread_.joinable()) session_thread_.join();
    session_thread_ = std::thread([this, address] { connect_to_peer({{}, {}, address, settings_.port, Platform::windows}); });
}

void AppController::disconnect() {
    if (!running_.exchange(false)) return;
    stop_requested_.store(true);
    if (discovery_) discovery_->stop();
    if (session_) session_->stop();
    if (session_thread_.joinable()) session_thread_.join();
    if (discovery_thread_.joinable()) discovery_thread_.join();
    session_.reset();
    discovery_.reset();
    set_state(AppState::stopped, "已停止");
}

void AppController::apply_settings(AppSettings settings) {
    const bool was_running = running_.load();
    if (was_running) disconnect();
    {
        std::lock_guard lock(mutex_);
        settings_ = std::move(settings);
    }
    if (was_running) {
        std::string error;
        if (!start(error)) set_state(AppState::error, error);
    }
}

AppSettings AppController::settings() const { std::lock_guard lock(mutex_); return settings_; }
AppState AppController::state() const { std::lock_guard lock(mutex_); return state_; }
std::string AppController::status_message() const { std::lock_guard lock(mutex_); return status_message_; }

void AppController::discovery_loop() {
    while (running_.load()) {
        if (discovery_) discovery_->announce();
        std::this_thread::sleep_for(std::chrono::seconds(3));
    }
}

void AppController::listen_loop() {
    std::string error;
    const uintptr_t listener = create_listener(settings_.port, error);
    if (listener == 0) {
        set_state(AppState::error, "Windows 监听失败：TCP " + std::to_string(settings_.port) + "，" + error);
        return;
    }
    set_state(AppState::waiting, "正在监听 TCP " + std::to_string(settings_.port) + "，等待 Mac 控制端");
    const auto native_listener = static_cast<decltype(::socket(AF_INET, SOCK_STREAM, 0))>(listener);
    while (!stop_requested_.load()) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(native_listener, &readable);
        timeval timeout{0, 250000};
        const int ready =
#ifdef _WIN32
            select(0, &readable, nullptr, nullptr, &timeout);
#else
            select(native_listener + 1, &readable, nullptr, nullptr, &timeout);
#endif
        if (ready <= 0) continue;
        const auto accepted = accept(native_listener, nullptr, nullptr);
#ifdef _WIN32
        if (accepted == INVALID_SOCKET) continue;
#else
        if (accepted < 0) continue;
#endif
        close_socket(listener);
        session_ = std::make_unique<Session>(settings_.to_session_config());
        set_state(AppState::connecting, "正在验证连接");
        if (!session_->accept(static_cast<uintptr_t>(accepted), error)) {
            set_state(AppState::error, error);
            session_.reset();
            return;
        }
        set_state(AppState::connected, "已连接");
        while (running_.load() && !stop_requested_.load()) std::this_thread::sleep_for(std::chrono::milliseconds(250));
        return;
    }
    close_socket(listener);
}

void AppController::connect_to_peer(DiscoveredPeer peer) {
    controller_log("connecting peer address=%s port=%u", peer.address.c_str(), peer.port);
    set_state(AppState::connecting, "正在连接 " + peer.address);
    auto session = std::make_unique<Session>(settings_.to_session_config());
    std::string error;
    if (!session->connect(peer.address, peer.port, error)) {
        controller_log("session connect failed: %s", error.c_str());
        set_state(AppState::error, "连接 Windows 失败：" + peer.address + ":" + std::to_string(peer.port) + "，" + error);
        return;
    }
    session_ = std::move(session);
    controller_log("session connect returned successfully");
    set_state(AppState::connected, "已连接到 " + peer.address);
}

void AppController::on_peer(const DiscoveredPeer& peer) {
    PeerHandler handler;
    bool should_connect = false;
    {
        std::lock_guard lock(mutex_);
        handler = peer_handler_;
        should_connect = settings_.role == SessionConfig::Role::controller && settings_.auto_connect && !session_;
        if (should_connect) settings_.peer_address = peer.address;
    }
    if (handler) handler(peer);
    if (should_connect) connect_now();
}

void AppController::set_state(AppState state, std::string message) {
    StateHandler handler;
    std::string callback_message;
    {
        std::lock_guard lock(mutex_);
        state_ = state;
        status_message_ = std::move(message);
        handler = state_handler_;
        callback_message = status_message_;
    }
    if (handler) handler(state, callback_message);
}

uintptr_t AppController::create_listener(uint16_t port, std::string& error) {
    const auto socket_fd = ::socket(AF_INET, SOCK_STREAM, 0);
#ifdef _WIN32
    if (socket_fd == INVALID_SOCKET) { error = "无法创建监听端口"; return 0; }
#else
    if (socket_fd < 0) { error = "无法创建监听端口"; return 0; }
#endif
    int reuse = 1;
    setsockopt(socket_fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (::bind(socket_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0 || ::listen(socket_fd, 1) < 0) {
        close_socket(socket_fd);
        error = "无法监听 TCP 端口 " + std::to_string(port);
        return -1;
    }
    return static_cast<uintptr_t>(socket_fd);
}

} // namespace lan_kvm
