#pragma once
#include <cstdint>

namespace netmgr {

struct Ipv4 {
    uint8_t octet[4] = {0, 0, 0, 0};
    bool is_zero() const { return (octet[0] | octet[1] | octet[2] | octet[3]) == 0; }
    bool operator==(const Ipv4& o) const {
        return octet[0] == o.octet[0] && octet[1] == o.octet[1] &&
               octet[2] == o.octet[2] && octet[3] == o.octet[3];
    }
};

enum class IpMode : uint8_t { Dhcp, Static };

struct IpSettings {
    IpMode mode = IpMode::Dhcp;
    Ipv4 ip, netmask, gateway, dns;
};

struct WifiSettings {
    char ssid[33] = {};
    char password[64] = {};
    IpSettings ip;
    bool configured() const { return ssid[0] != '\0'; }
};

struct Settings {
    char hostname[33] = {};
    WifiSettings wifi;
    IpSettings eth;
};

enum class Interface : uint8_t { None, Eth, Wifi };

}  // namespace netmgr
