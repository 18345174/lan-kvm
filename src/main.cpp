#include "lan_kvm/discovery.hpp"
#include "lan_kvm/session.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {
struct Options {
    lan_kvm::SessionConfig config;
    std::string peer;
    bool help = false;
};

void print_usage() {
    std::cout << "lan-kvm-agent --role controller|target --secret <pairing-secret> [options]\n"
              << "  --peer <ip>          connect directly as controller\n"
              << "  --port <port>        agent TCP port (default 24800)\n"
              << "  --name <name>        display name\n"
              << "  --no-clipboard       disable clipboard synchronization\n"
              << "  --no-edge            disable edge switching\n";
}

bool take_value(int& index, int argc, char** argv, std::string& value) {
    if (index + 1 >= argc) return false;
    value = argv[++index];
    return true;
}

Options parse(int argc, char** argv) {
    Options options;
    const char* hostname = std::getenv("COMPUTERNAME");
    if (!hostname) hostname = std::getenv("HOSTNAME");
    options.config.device_id = hostname ? hostname : "lan-kvm-device";
    options.config.display_name = options.config.device_id;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        std::string value;
        if (argument == "--help" || argument == "-h") options.help = true;
        else if (argument == "--role" && take_value(index, argc, argv, value)) {
            options.config.role = value == "target" ? lan_kvm::SessionConfig::Role::target : lan_kvm::SessionConfig::Role::controller;
        } else if (argument == "--secret" && take_value(index, argc, argv, value)) options.config.pairing_secret = value;
        else if (argument == "--peer" && take_value(index, argc, argv, value)) options.peer = value;
        else if (argument == "--port" && take_value(index, argc, argv, value)) options.config.listen_port = static_cast<uint16_t>(std::stoi(value));
        else if (argument == "--name" && take_value(index, argc, argv, value)) options.config.display_name = value;
        else if (argument == "--no-clipboard") options.config.allow_clipboard = false;
        else if (argument == "--no-edge") options.config.edge.enabled = false;
    }
    return options;
}

int listen_for_peer(uint16_t port, std::string& error) {
#ifdef _WIN32
    WSADATA data{}; WSAStartup(MAKEWORD(2, 2), &data);
#endif
    const int socket_fd = static_cast<int>(::socket(AF_INET, SOCK_STREAM, 0));
    if (socket_fd < 0) { error = "could not create listening socket"; return -1; }
    int reuse = 1;
    setsockopt(socket_fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_ANY); address.sin_port = htons(port);
    if (::bind(socket_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0 || ::listen(socket_fd, 1) < 0) {
        error = "could not bind/listen on agent port";
        return -1;
    }
    const int accepted = static_cast<int>(::accept(socket_fd, nullptr, nullptr));
#ifdef _WIN32
    closesocket(socket_fd);
#else
    close(socket_fd);
#endif
    return accepted;
}
}

int main(int argc, char** argv) {
    auto options = parse(argc, argv);
    if (options.help || options.config.pairing_secret.empty()) { print_usage(); return options.help ? 0 : 2; }
    lan_kvm::Session session(options.config);
    std::string error;
    lan_kvm::Hello discovery_hello;
    discovery_hello.device_id = options.config.device_id;
    discovery_hello.display_name = options.config.display_name;
#ifdef _WIN32
    discovery_hello.platform = lan_kvm::Platform::windows;
#else
    discovery_hello.platform = lan_kvm::Platform::macos;
#endif
    lan_kvm::Discovery discovery;
    std::mutex peer_mutex;
    std::condition_variable peer_ready;
    std::optional<lan_kvm::DiscoveredPeer> discovered_peer;
    if (!discovery.start(options.config.listen_port, discovery_hello,
                         [&](const lan_kvm::DiscoveredPeer& peer) {
                             std::lock_guard lock(peer_mutex);
                             if (!discovered_peer.has_value()) {
                                 discovered_peer = peer;
                                 peer_ready.notify_one();
                             }
                         }, error)) {
        std::cerr << "lan-kvm discovery: " << error << "\n";
        return 1;
    }
    bool connected = false;
    if (options.config.role == lan_kvm::SessionConfig::Role::controller && !options.peer.empty()) {
        connected = session.connect(options.peer, options.config.listen_port, error);
    } else if (options.config.role == lan_kvm::SessionConfig::Role::controller) {
        std::unique_lock lock(peer_mutex);
        peer_ready.wait(lock, [&] { return discovered_peer.has_value(); });
        const auto peer = *discovered_peer;
        lock.unlock();
        connected = session.connect(peer.address, peer.port, error);
    } else {
        const int accepted = listen_for_peer(options.config.listen_port, error);
        if (accepted >= 0) connected = session.accept(static_cast<uintptr_t>(accepted), error);
    }
    if (!connected) { std::cerr << "lan-kvm: " << error << "\n"; return 1; }
    std::cout << "lan-kvm connected; desktop frames are never transmitted\n";
    for (;;) std::this_thread::sleep_for(std::chrono::hours(24));
}
