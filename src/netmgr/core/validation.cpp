#include "netmgr/core/validation.h"
#include <cstdio>
#include <cstring>

namespace netmgr {

namespace {

uint32_t to_u32(const Ipv4& a) {
    return (uint32_t(a.octet[0]) << 24) | (uint32_t(a.octet[1]) << 16) |
           (uint32_t(a.octet[2]) << 8) | uint32_t(a.octet[3]);
}

bool is_contiguous_mask(uint32_t mask) {
    uint32_t inverse_plus_one = ~mask + 1u;
    return mask != 0 && (inverse_plus_one & (inverse_plus_one - 1u)) == 0;
}

bool is_alnum(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

}  // namespace

bool parse_ipv4(const char* text, Ipv4& out) {
    if (!text) return false;
    Ipv4 result;
    const char* p = text;
    for (int i = 0; i < 4; i++) {
        if (*p < '0' || *p > '9') return false;
        if (*p == '0' && p[1] >= '0' && p[1] <= '9') return false;
        unsigned value = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9') {
            value = value * 10 + unsigned(*p - '0');
            if (++digits > 3 || value > 255) return false;
            p++;
        }
        result.octet[i] = uint8_t(value);
        if (i < 3) {
            if (*p != '.') return false;
            p++;
        }
    }
    if (*p != '\0') return false;
    out = result;
    return true;
}

void format_ipv4(const Ipv4& ip, char (&out)[16]) {
    std::snprintf(out, sizeof(out), "%u.%u.%u.%u", ip.octet[0], ip.octet[1], ip.octet[2], ip.octet[3]);
}

FieldError validate_ip_settings(const IpSettings& s) {
    if (s.mode == IpMode::Dhcp) return FieldError::None;
    const uint32_t ip = to_u32(s.ip);
    const uint32_t mask = to_u32(s.netmask);
    if (s.ip.is_zero()) return FieldError::Ip;
    if (!is_contiguous_mask(mask)) return FieldError::Netmask;
    const bool point_to_point = mask >= 0xFFFFFFFEu;
    if (!point_to_point && ((ip & mask) == ip || (ip | ~mask) == ip)) return FieldError::Ip;
    if (!s.gateway.is_zero() && (to_u32(s.gateway) & mask) != (ip & mask)) return FieldError::Gateway;
    return FieldError::None;
}

FieldError validate_wifi(const WifiSettings& w) {
    const size_t ssid_len = strnlen(w.ssid, sizeof(w.ssid));
    if (ssid_len == 0 || ssid_len == sizeof(w.ssid)) return FieldError::Ssid;
    const size_t pw_len = strnlen(w.password, sizeof(w.password));
    if (pw_len == sizeof(w.password) || (pw_len != 0 && pw_len < 8)) return FieldError::Password;
    return validate_ip_settings(w.ip);
}

FieldError validate_hostname(const char* name) {
    if (!name) return FieldError::Hostname;
    const size_t len = strnlen(name, 33);
    if (len == 0 || len > 32) return FieldError::Hostname;
    if (name[0] == '-' || name[len - 1] == '-') return FieldError::Hostname;
    for (size_t i = 0; i < len; i++) {
        if (!is_alnum(name[i]) && name[i] != '-') return FieldError::Hostname;
    }
    return FieldError::None;
}

const char* field_name(FieldError e) {
    switch (e) {
        case FieldError::Ssid: return "ssid";
        case FieldError::Password: return "password";
        case FieldError::Hostname: return "hostname";
        case FieldError::Mode: return "mode";
        case FieldError::Ip: return "ip";
        case FieldError::Netmask: return "netmask";
        case FieldError::Gateway: return "gateway";
        case FieldError::Dns: return "dns";
        case FieldError::None: break;
    }
    return "";
}

}  // namespace netmgr
