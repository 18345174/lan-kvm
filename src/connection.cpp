#include "lan_kvm/connection.hpp"

#include <array>
#include <cerrno>
#include <cstring>
#include <sstream>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace lan_kvm {

namespace {
#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kInvalidSocket = INVALID_SOCKET;
void close_socket(Socket socket) { closesocket(socket); }
int last_error() { return WSAGetLastError(); }
#else
using Socket = int;
constexpr Socket kInvalidSocket = -1;
void close_socket(Socket socket) { ::close(socket); }
int last_error() { return errno; }
#endif

Socket as_socket(uintptr_t value) { return static_cast<Socket>(value); }
uintptr_t as_native(Socket value) { return static_cast<uintptr_t>(value); }

bool send_all(Socket socket, const uint8_t* data, size_t size, std::string& error) {
    while (size > 0) {
#ifdef _WIN32
        const int sent = ::send(socket, reinterpret_cast<const char*>(data), static_cast<int>(size), 0);
#else
        const ssize_t sent = ::send(socket, data, size, MSG_NOSIGNAL);
#endif
        if (sent <= 0) { error = "socket send failed: " + std::to_string(last_error()); return false; }
        data += sent;
        size -= static_cast<size_t>(sent);
    }
    return true;
}

bool receive_all(Socket socket, uint8_t* data, size_t size, std::string& error) {
    while (size > 0) {
#ifdef _WIN32
        const int received = ::recv(socket, reinterpret_cast<char*>(data), static_cast<int>(size), 0);
#else
        const ssize_t received = ::recv(socket, data, size, 0);
#endif
        if (received <= 0) { error = "socket receive failed: " + std::to_string(last_error()); return false; }
        data += received;
        size -= static_cast<size_t>(received);
    }
    return true;
}
}

Connection::Connection() {
#ifdef _WIN32
    WSADATA data{};
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
}

Connection::~Connection() { close();
#ifdef _WIN32
    WSACleanup();
#endif
}

bool Connection::connect_to(const std::string& host, uint16_t port, std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* results = nullptr;
    const auto service = std::to_string(port);
    if (::getaddrinfo(host.c_str(), service.c_str(), &hints, &results) != 0) {
        error = "could not resolve peer";
        return false;
    }
    Socket connected = kInvalidSocket;
    for (addrinfo* item = results; item != nullptr; item = item->ai_next) {
        Socket candidate = static_cast<Socket>(::socket(item->ai_family, item->ai_socktype, item->ai_protocol));
        if (candidate == kInvalidSocket) continue;
        if (::connect(candidate, item->ai_addr, static_cast<int>(item->ai_addrlen)) == 0) {
            connected = candidate;
            break;
        }
        close_socket(candidate);
    }
    freeaddrinfo(results);
    if (connected == kInvalidSocket) { error = "could not connect to peer"; return false; }
    socket_ = as_native(connected);
    connected_.store(true);
    return true;
}

bool Connection::adopt_socket(uintptr_t native_socket, std::string& error) {
    if (native_socket == 0) { error = "invalid accepted socket"; return false; }
    socket_ = native_socket;
    connected_.store(true);
    return true;
}

bool Connection::send(const Frame& frame, std::string& error) {
    if (!connected_.load()) { error = "connection is closed"; return false; }
    const auto encoded = FrameCodec::encode(frame);
    if (encoded.size() > kMaxFrameBytes + 12) { error = "frame is too large"; return false; }
    std::lock_guard lock(write_mutex_);
    return send_all(as_socket(socket_), encoded.data(), encoded.size(), error);
}

bool Connection::send_async(const Frame& frame, std::string& error) {
    if (!connected_.load()) { error = "connection is closed"; return false; }
    auto encoded = FrameCodec::encode(frame);
    if (encoded.size() > kMaxFrameBytes + 12) { error = "frame is too large"; return false; }
    constexpr size_t kMaxQueuedBytes = 4 * 1024 * 1024;
    {
        std::lock_guard lock(queue_mutex_);
        if (!connected_.load()) { error = "connection is closed"; return false; }
        if (queued_bytes_ + encoded.size() > kMaxQueuedBytes) {
            error = "connection output queue is full";
            return false;
        }
        queued_bytes_ += encoded.size();
        write_queue_.push_back(std::move(encoded));
    }
    queue_condition_.notify_one();
    return true;
}

bool Connection::send_control(const Frame& frame, std::string& error) {
    if (!connected_.load()) { error = "connection is closed"; return false; }
    auto encoded = FrameCodec::encode(frame);
    if (encoded.size() > kMaxFrameBytes + 12) { error = "frame is too large"; return false; }
    {
        std::lock_guard lock(queue_mutex_);
        write_queue_.clear();
        queued_bytes_ = 0;
    }
    std::lock_guard write_lock(write_mutex_);
    if (!connected_.load()) { error = "connection is closed"; return false; }
    return send_all(as_socket(socket_), encoded.data(), encoded.size(), error);
}

void Connection::run(FrameHandler on_frame, ErrorHandler on_error) {
    if (reader_thread_.joinable()) reader_thread_.join();
    writer_thread_ = std::thread([this] { writer_loop(); });
    reader_thread_ = std::thread([this, on_frame = std::move(on_frame), on_error = std::move(on_error)] {
        reader_loop(on_frame, on_error);
    });
}

void Connection::writer_loop() {
    while (connected_.load()) {
        std::vector<uint8_t> encoded;
        {
            std::unique_lock lock(queue_mutex_);
            queue_condition_.wait(lock, [this] {
                return !connected_.load() || !write_queue_.empty();
            });
            if (!connected_.load()) break;
            encoded = std::move(write_queue_.front());
            write_queue_.pop_front();
            queued_bytes_ -= encoded.size();
        }
        std::string error;
        std::lock_guard write_lock(write_mutex_);
        if (!send_all(as_socket(socket_), encoded.data(), encoded.size(), error)) {
            connected_.store(false);
            queue_condition_.notify_all();
            break;
        }
    }
}

void Connection::reader_loop(FrameHandler on_frame, ErrorHandler on_error) {
    std::string error;
    while (connected_.load()) {
        std::array<uint8_t, 12> header{};
        if (!receive_all(as_socket(socket_), header.data(), header.size(), error)) break;
        ByteReader reader(header);
        uint32_t magic = 0, size = 0;
        uint16_t version = 0, type = 0;
        if (!reader.u32(magic) || !reader.u16(version) || !reader.u16(type) || !reader.u32(size) ||
            magic != kProtocolMagic || version != kProtocolVersion || size > kMaxFrameBytes) {
            error = "invalid frame header";
            break;
        }
        std::vector<uint8_t> full(header.begin(), header.end());
        std::vector<uint8_t> payload(size);
        if (!receive_all(as_socket(socket_), payload.data(), payload.size(), error)) break;
        full.insert(full.end(), payload.begin(), payload.end());
        Frame frame;
        if (!FrameCodec::decode(full, frame, error)) break;
        if (on_frame) on_frame(frame);
    }
    const bool was_connected = connected_.exchange(false);
    if (was_connected && on_error) on_error(error.empty() ? "peer disconnected" : error);
}

void Connection::close() {
    connected_.store(false);
    queue_condition_.notify_all();
    Socket socket = as_socket(socket_);
    socket_ = 0;
    if (socket != kInvalidSocket && socket != 0) {
#ifdef _WIN32
        shutdown(socket, SD_BOTH);
#else
        shutdown(socket, SHUT_RDWR);
#endif
        close_socket(socket);
    }
    if (writer_thread_.joinable() && writer_thread_.get_id() != std::this_thread::get_id()) writer_thread_.join();
    if (reader_thread_.joinable() && reader_thread_.get_id() != std::this_thread::get_id()) reader_thread_.join();
}

} // namespace lan_kvm
