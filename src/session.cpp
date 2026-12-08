#include "lan_kvm/session.hpp"

#include <openssl/evp.h>
#include <openssl/hmac.h>

#include <chrono>
#include <cstring>
#include <cstdarg>
#include <cstdio>

namespace lan_kvm {

namespace {
void session_log(const char* format, ...) {
    FILE* file = std::fopen("/tmp/lan-kvm-input.log", "a");
    if (!file) return;
    va_list args;
    va_start(args, format);
    std::vfprintf(file, format, args);
    va_end(args);
    std::fputc('\n', file);
    std::fclose(file);
}
}

namespace {
uint64_t now_us() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

std::string hmac_hex(const std::string& secret, const std::string& message) {
    unsigned char digest[EVP_MAX_MD_SIZE]{};
    unsigned int length = 0;
    HMAC(EVP_sha256(), secret.data(), static_cast<int>(secret.size()),
         reinterpret_cast<const unsigned char*>(message.data()), message.size(), digest, &length);
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(length * 2);
    for (unsigned int i = 0; i < length; ++i) {
        result.push_back(hex[digest[i] >> 4]);
        result.push_back(hex[digest[i] & 0xf]);
    }
    return result;
}
}

Session::Session(SessionConfig config) : config_(std::move(config)) {
    input_platform_ = create_input_platform();
    clipboard_platform_ = create_clipboard_platform();
}

Session::~Session() { stop(); }

bool Session::accept(uintptr_t native_socket, std::string& error) {
    connection_ = std::make_unique<Connection>();
    if (!connection_->adopt_socket(native_socket, error)) return false;
    return start_after_connect(error);
}

bool Session::connect(const std::string& host, uint16_t port, std::string& error) {
    connection_ = std::make_unique<Connection>();
    if (!connection_->connect_to(host, port, error)) return false;
    return start_after_connect(error);
}

bool Session::start_after_connect(std::string& error) {
    session_log("session start_after_connect role=%s", config_.role == SessionConfig::Role::target ? "target" : "controller");
    if (!input_platform_ || !clipboard_platform_) { error = "platform adapter unavailable"; return false; }
    input_router_ = std::make_unique<InputRouter>(*input_platform_);
    input_router_->set_edge_config(config_.edge);
    input_router_->set_remote_target(config_.role == SessionConfig::Role::target);
    input_router_->set_send_handler([this](const InputEvent& event, std::string& send_error) {
        return connection_ && connection_->send_async(make_input_frame(event), send_error);
    });
    input_router_->set_mode_handler([this](ControlMode mode) {
        if (mode != ControlMode::local || !input_platform_) return;
        input_platform_->set_cursor_captured(false);
        input_platform_->set_cursor_visible(true);
        if (config_.role == SessionConfig::Role::controller) {
            const auto screens = input_platform_->screens();
            for (const auto& screen : screens) {
                if (screen.primary) {
                    input_platform_->move_cursor_to(
                        screen.x + screen.width - 4,
                        screen.y + screen.height / 2);
                    break;
                }
            }
        }
    });
    input_router_->set_enter_handler([this](std::string& send_error) {
        session_log("controller sending cursor_enter");
        if (!connection_ || !connection_->send_async({MessageType::cursor_enter, {}}, send_error)) return false;
        if (config_.role == SessionConfig::Role::controller && input_platform_) {
            const auto screens = input_platform_->screens();
            for (const auto& screen : screens) {
                if (screen.primary) {
                    input_platform_->move_cursor_to(
                        screen.x + screen.width / 2,
                        screen.y + screen.height / 2);
                    input_platform_->set_cursor_captured(true);
                    input_platform_->set_cursor_visible(false);
                    break;
                }
            }
        }
        return true;
    });
    input_router_->set_leave_handler([this] {
        if (!connection_) return;
        std::string error;
        connection_->send_async({MessageType::cursor_leave, {}}, error);
    });
    if (!input_router_->start(error)) {
        session_log("input platform start failed: %s", error.c_str());
        return false;
    }
    session_log("input platform started");

    clipboard_sync_ = std::make_unique<ClipboardSync>(*clipboard_platform_, *connection_);
    if (config_.allow_clipboard && !clipboard_sync_->start(error)) {
        session_log("clipboard platform start failed: %s", error.c_str());
        return false;
    }

    Hello hello;
    hello.device_id = config_.device_id;
    hello.display_name = config_.display_name;
    hello.platform =
#ifdef _WIN32
        Platform::windows;
#else
        Platform::macos;
#endif
    hello.pairing_id = config_.device_id;
    hello.auth_proof = auth_proof();
    hello.screens = input_platform_->screens();
    if (!connection_->send(make_hello_frame(hello), error)) return false;
    connection_->run([this](const Frame& frame) { handle_frame(frame); },
                     [this](const std::string& message) { handle_error(message); });
    if (config_.role == SessionConfig::Role::target) input_router_->set_mode(ControlMode::remote);
    return true;
}

void Session::stop() {
    if (connection_ && connection_->connected()) {
        std::string error;
        // Send the handoff back before closing. This lets the peer restore its
        // local cursor even when the target user clicks Disconnect.
        connection_->send_control({MessageType::cursor_leave, {}}, error);
        connection_->send_control({MessageType::input_release_all, {}}, error);
    }
    if (input_platform_) {
        input_platform_->set_cursor_captured(false);
        input_platform_->set_cursor_visible(true);
    }
    if (input_router_) {
        input_router_->release_remote_keys();
        input_router_->stop();
    }
    if (clipboard_sync_) clipboard_sync_->stop();
    if (connection_) connection_->close();
}

ControlMode Session::mode() const { return input_router_ ? input_router_->mode() : ControlMode::local; }

void Session::handle_frame(const Frame& frame) {
    std::string error;
    switch (frame.type) {
        case MessageType::hello: {
            Hello peer;
            if (!parse_hello_frame(frame, peer, error) ||
                peer.auth_proof != hmac_hex(config_.pairing_secret, peer.device_id + ":lan-kvm-v1")) {
                handle_error("peer authentication failed");
                if (connection_) connection_->close();
                return;
            }
            connection_->send(make_hello_frame(peer, MessageType::hello_ack), error);
            break;
        }
        case MessageType::hello_ack:
            break;
        case MessageType::cursor_enter:
            session_log("received cursor_enter role=%s", config_.role == SessionConfig::Role::target ? "target" : "controller");
            if (input_router_) {
                const auto screens = input_platform_->screens();
                for (const auto& screen : screens) {
                    if (screen.primary) {
                        input_platform_->move_cursor_to(
                            screen.x + screen.width / 2,
                            screen.y + screen.height / 2);
                        input_router_->set_mode(ControlMode::remote);
                        break;
                    }
                }
            }
            break;
        case MessageType::input_event: {
            InputEvent event;
            if (parse_input_frame(frame, event, error) && input_router_) input_router_->handle_remote(event, error);
            break;
        }
        case MessageType::cursor_leave:
            if (input_router_) input_router_->set_mode(ControlMode::local);
            break;
        case MessageType::input_release_all:
            if (input_router_) input_router_->release_remote_keys();
            break;
        case MessageType::clipboard_offer: {
            ClipboardOffer offer;
            if (clipboard_sync_ && parse_clipboard_offer_frame(frame, offer, error)) clipboard_sync_->handle_offer(offer);
            break;
        }
        case MessageType::clipboard_chunk: {
            ClipboardChunk chunk;
            if (clipboard_sync_ && parse_clipboard_chunk_frame(frame, chunk, error)) clipboard_sync_->handle_chunk(chunk);
            break;
        }
        case MessageType::clipboard_complete: {
            ByteReader reader(frame.payload);
            uint64_t id = 0;
            if (clipboard_sync_ && reader.u64(id)) clipboard_sync_->handle_complete(id);
            break;
        }
        case MessageType::ping:
            connection_->send({MessageType::pong, {}}, error);
            break;
        default:
            break;
    }
}

void Session::handle_error(const std::string&) {
    send_release_all();
    if (input_router_) {
        input_router_->release_remote_keys();
        input_router_->set_mode(ControlMode::local);
    }
}

std::string Session::auth_proof() const {
    return hmac_hex(config_.pairing_secret, config_.device_id + ":lan-kvm-v1");
}

void Session::send_release_all() {
    if (!connection_ || !connection_->connected()) return;
    std::string error;
    connection_->send({MessageType::input_release_all, {}}, error);
}

} // namespace lan_kvm
