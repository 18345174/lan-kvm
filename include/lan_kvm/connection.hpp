#pragma once

#include "lan_kvm/frame.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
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
    bool send_control(const Frame& frame, std::string& error);
    // Queue a frame without blocking the caller. Native input hooks use this
    // path because they must return to the OS quickly.
    bool send_async(const Frame& frame, std::string& error);
    void run(FrameHandler on_frame, ErrorHandler on_error);
    void close();
    bool connected() const { return connected_.load(); }

private:
    void writer_loop();
    void reader_loop(FrameHandler on_frame, ErrorHandler on_error);

    uintptr_t socket_ = 0;
    std::atomic<bool> connected_{false};
    std::mutex write_mutex_;
    std::mutex queue_mutex_;
    std::condition_variable queue_condition_;
    std::deque<std::vector<uint8_t>> write_queue_;
    size_t queued_bytes_ = 0;
    std::thread writer_thread_;
    std::thread reader_thread_;
};

} // namespace lan_kvm
