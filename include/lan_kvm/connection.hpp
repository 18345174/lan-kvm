#pragma once

#include "lan_kvm/frame.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace lan_kvm {

class Connection {
public:
    using FrameHandler = std::function<void(const Frame&)>;
    using ErrorHandler = std::function<void(const std::string&)>;

    Connection();
    ~Connection();

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    bool connect_to(const std::string& host, uint16_t port, std::string& error);
    bool adopt_socket(uintptr_t native_socket, std::string& error);
    bool send(const Frame& frame, std::string& error);
    void run(FrameHandler on_frame, ErrorHandler on_error);
    void close();
    bool connected() const { return connected_.load(); }

private:
    void reader_loop(FrameHandler on_frame, ErrorHandler on_error);

    uintptr_t socket_ = 0;
    std::atomic<bool> connected_{false};
    std::mutex write_mutex_;
    std::thread reader_thread_;
};

} // namespace lan_kvm
