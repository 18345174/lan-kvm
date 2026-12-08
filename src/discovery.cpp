#include "lan_kvm/discovery.hpp"

#include "lan_kvm/frame.hpp"

#include <array>
#include <chrono>
#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace lan_kvm {

namespace {
#ifdef _WIN32
using DiscoverySocket = SOCKET;
constexpr DiscoverySocket kInvalidDiscoverySocket = INVALID_SOCKET;
#else
using DiscoverySocket = int;
constexpr DiscoverySocket kInvalidDiscoverySocket = -1;
#endif

constexpr uint16_t kDiscoveryPort = 24801;
constexpr uint32_t kDiscoveryMagic = 0x4C4B4443; // LKDC
constexpr uint8_t kAnnounce = 1;

void append_u16(std::vector<uint8_t>& output, uint16_t value) {
    output.push_back(static_cast<uint8_t>(value >> 8));
    output.push_back(static_cast<uint8_t>(value));
}

bool read_string(ByteReader& reader, std::string& value) { return reader.string(value); }
}

Discovery::Discovery() = default;
Discovery::~Discovery() { stop(); }

bool Discovery::start(uint16_t agent_port, const Hello& hello, PeerHandler handler, std::string& error) {
    if (running_.load()) return true;
    agent_port_ = agent_port;
    hello_ = hello;
    handler_ = std::move(handler);
#ifdef _WIN32
    WSADATA data{};
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    const DiscoverySocket created_socket = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (created_socket == kInvalidDiscoverySocket) { error = "could not create discovery socket"; return false; }
    socket_ = static_cast<uintptr_t>(created_socket);
    const DiscoverySocket socket = static_cast<DiscoverySocket>(socket_);
    int reuse = 1;
    setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in bind_address{};
    bind_address.sin_family = AF_INET;
    bind_address.sin_addr.s_addr = htonl(INADDR_ANY);
    bind_address.sin_port = htons(kDiscoveryPort);
    if (::bind(socket, reinterpret_cast<sockaddr*>(&bind_address), sizeof(bind_address)) < 0) {
        error = "could not bind discovery socket";
#ifdef _WIN32
        closesocket(socket);
#else
        close(socket);
#endif
        socket_ = 0;
        return false;
    }
    running_.store(true);
    thread_ = std::thread([this] { loop(); });
    announce();
    return true;
}

void Discovery::stop() {
    if (!running_.exchange(false)) return;
#ifdef _WIN32
    closesocket(static_cast<DiscoverySocket>(socket_));
#else
    shutdown(static_cast<DiscoverySocket>(socket_), SHUT_RDWR);
    close(static_cast<DiscoverySocket>(socket_));
#endif
    socket_ = 0;
    if (thread_.joinable()) thread_.join();
}

void Discovery::announce() {
    if (!running_.load()) return;
    ByteWriter writer;
    writer.u32(kDiscoveryMagic); writer.u8(kAnnounce); writer.u16(agent_port_);
    writer.u8(static_cast<uint8_t>(hello_.platform));
    writer.string(hello_.device_id); writer.string(hello_.display_name);
    const auto& payload = writer.data();
    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(kDiscoveryPort);
    target.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    int enabled = 1;
    const DiscoverySocket socket = static_cast<DiscoverySocket>(socket_);
    setsockopt(socket, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&enabled), sizeof(enabled));
    ::sendto(socket, reinterpret_cast<const char*>(payload.data()), static_cast<int>(payload.size()), 0,
             reinterpret_cast<sockaddr*>(&target), sizeof(target));
}

void Discovery::loop() {
    std::array<uint8_t, 2048> buffer{};
    while (running_.load()) {
        sockaddr_in source{};
#ifdef _WIN32
        int source_length = sizeof(source);
#else
        socklen_t source_length = sizeof(source);
#endif
        const DiscoverySocket socket = static_cast<DiscoverySocket>(socket_);
        const int received = ::recvfrom(socket, reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0,
                                        reinterpret_cast<sockaddr*>(&source), &source_length);
        if (received <= 0 || !running_.load()) continue;
        ByteReader reader(std::span<const uint8_t>(buffer.data(), static_cast<size_t>(received)));
        uint32_t magic = 0; uint8_t type = 0; uint16_t port = 0; uint8_t platform = 0;
        DiscoveredPeer peer;
        if (!reader.u32(magic) || !reader.u8(type) || !reader.u16(port) || !reader.u8(platform) ||
            magic != kDiscoveryMagic || type != kAnnounce || !read_string(reader, peer.device_id) ||
            !read_string(reader, peer.display_name) || reader.remaining() != 0) continue;
        char address[INET_ADDRSTRLEN]{};
        inet_ntop(AF_INET, &source.sin_addr, address, sizeof(address));
        peer.address = address; peer.port = port; peer.platform = static_cast<Platform>(platform);
        if (peer.device_id == hello_.device_id) continue;
        if (handler_) handler_(peer);
    }
}

} // namespace lan_kvm
