#pragma once

#include "lan_kvm/session.hpp"

#include <cstdint>
#include <string>

namespace lan_kvm {

struct AppSettings {
    SessionConfig::Role role = SessionConfig::Role::controller;
    std::string device_name;
    std::string pairing_secret;
    std::string peer_address;
    uint16_t port = 24800;
    bool auto_discover = true;
    bool auto_connect = false;
    bool edge_switching = true;
    bool clipboard_sync = true;
    bool start_at_login = false;

    SessionConfig to_session_config() const;
    static AppSettings load();
    bool save(std::string& error) const;
    static std::string storage_path();
};

} // namespace lan_kvm
