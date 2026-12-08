#include "lan_kvm/settings.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifndef _WIN32
#include <sys/stat.h>
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace lan_kvm {

namespace {
std::string default_device_name() {
    const char* value = std::getenv("COMPUTERNAME");
    if (!value) value = std::getenv("HOSTNAME");
    return value ? value : "LAN-KVM Device";
}

bool parse_bool(const std::string& value, bool fallback) {
    if (value == "1" || value == "true") return true;
    if (value == "0" || value == "false") return false;
    return fallback;
}

std::string value_for(const std::string& line) {
    const auto separator = line.find('=');
    return separator == std::string::npos ? std::string{} : line.substr(separator + 1);
}
}

SessionConfig AppSettings::to_session_config() const {
    SessionConfig config;
    config.device_id = default_device_name();
    config.display_name = device_name.empty() ? config.device_id : device_name;
    config.pairing_secret = pairing_secret;
    config.listen_port = port;
    config.allow_clipboard = clipboard_sync;
    config.allow_files = clipboard_sync;
    config.allow_images = clipboard_sync;
    config.role = role;
    config.edge.enabled = edge_switching;
    return config;
}

std::string AppSettings::storage_path() {
#ifdef _WIN32
    const char* app_data = std::getenv("APPDATA");
    const std::filesystem::path root = app_data ? app_data : ".";
    return (root / "LanKvm" / "settings.conf").string();
#else
    const char* home = std::getenv("HOME");
    const std::filesystem::path root = home ? home : ".";
    return (root / "Library" / "Application Support" / "LanKvm" / "settings.conf").string();
#endif
}

AppSettings AppSettings::load() {
    AppSettings settings;
    settings.device_name = default_device_name();
    std::ifstream input(storage_path());
    std::string line;
    while (std::getline(input, line)) {
        if (line.rfind("role=", 0) == 0) settings.role = value_for(line) == "target" ? SessionConfig::Role::target : SessionConfig::Role::controller;
        else if (line.rfind("device_name=", 0) == 0) settings.device_name = value_for(line);
        else if (line.rfind("pairing_secret=", 0) == 0) settings.pairing_secret = value_for(line);
        else if (line.rfind("peer_address=", 0) == 0) settings.peer_address = value_for(line);
        else if (line.rfind("port=", 0) == 0) settings.port = static_cast<uint16_t>(std::stoi(value_for(line)));
        else if (line.rfind("auto_discover=", 0) == 0) settings.auto_discover = parse_bool(value_for(line), settings.auto_discover);
        else if (line.rfind("auto_connect=", 0) == 0) settings.auto_connect = parse_bool(value_for(line), settings.auto_connect);
        else if (line.rfind("edge_switching=", 0) == 0) settings.edge_switching = parse_bool(value_for(line), settings.edge_switching);
        else if (line.rfind("clipboard_sync=", 0) == 0) settings.clipboard_sync = parse_bool(value_for(line), settings.clipboard_sync);
        else if (line.rfind("start_at_login=", 0) == 0) settings.start_at_login = parse_bool(value_for(line), settings.start_at_login);
    }
    return settings;
}

bool AppSettings::save(std::string& error) const {
    try {
        const std::filesystem::path path(storage_path());
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::trunc);
        if (!output) { error = "could not open settings file"; return false; }
        output << "role=" << (role == SessionConfig::Role::target ? "target" : "controller") << '\n'
               << "device_name=" << device_name << '\n'
               << "pairing_secret=" << pairing_secret << '\n'
               << "peer_address=" << peer_address << '\n'
               << "port=" << port << '\n'
               << "auto_discover=" << (auto_discover ? 1 : 0) << '\n'
               << "auto_connect=" << (auto_connect ? 1 : 0) << '\n'
               << "edge_switching=" << (edge_switching ? 1 : 0) << '\n'
               << "clipboard_sync=" << (clipboard_sync ? 1 : 0) << '\n'
               << "start_at_login=" << (start_at_login ? 1 : 0) << '\n';
        output.close();
#ifndef _WIN32
        chmod(path.c_str(), S_IRUSR | S_IWUSR);
#endif
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

} // namespace lan_kvm
