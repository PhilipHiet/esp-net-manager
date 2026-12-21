#include "netmgr/core/settings_json.h"
#include <cstring>

namespace netmgr {

namespace {

constexpr int kStorageVersion = 1;

JsonString copied(const char* s) { return JsonString(s, false); }

void write_address(JsonObject out, const char* key, const Ipv4& ip) {
    if (ip.is_zero()) {
        out[key] = "";
        return;
    }
    char text[16];
    format_ipv4(ip, text);
    out[key] = copied(text);
}

void write_ip(JsonObject out, const IpSettings& s) {
    out["mode"] = s.mode == IpMode::Static ? "static" : "dhcp";
    write_address(out, "ip", s.ip);
    write_address(out, "netmask", s.netmask);
    write_address(out, "gateway", s.gateway);
    write_address(out, "dns", s.dns);
}

// Copies a JSON string into a fixed buffer; fails on wrong type or length >= cap.
bool copy_string(JsonVariantConst v, char* dst, size_t cap) {
    if (!v.is<const char*>()) return false;
    const char* src = v.as<const char*>();
    const size_t len = strlen(src);
    if (len >= cap) return false;
    memcpy(dst, src, len + 1);
    return true;
}

// Missing or "" -> zero address (allowed). Present but malformed -> false.
bool read_address(JsonVariantConst v, Ipv4& out) {
    out = Ipv4{};
    if (v.isNull()) return true;
    if (!v.is<const char*>()) return false;
    const char* text = v.as<const char*>();
    if (text[0] == '\0') return true;
    return parse_ipv4(text, out);
}

FieldError read_ip(JsonVariantConst v, IpSettings& out) {
    IpSettings result;
    if (!v.isNull()) {
        if (!v.is<JsonObjectConst>()) return FieldError::Mode;
        JsonVariantConst mode = v["mode"];
        if (!mode.isNull()) {
            if (!mode.is<const char*>()) return FieldError::Mode;
            const char* m = mode.as<const char*>();
            if (strcmp(m, "static") == 0) result.mode = IpMode::Static;
            else if (strcmp(m, "dhcp") != 0) return FieldError::Mode;
        }
        if (result.mode == IpMode::Static) {
            if (!read_address(v["ip"], result.ip)) return FieldError::Ip;
            if (!read_address(v["netmask"], result.netmask)) return FieldError::Netmask;
            if (!read_address(v["gateway"], result.gateway)) return FieldError::Gateway;
            if (!read_address(v["dns"], result.dns)) return FieldError::Dns;
        }
    }
    const FieldError e = validate_ip_settings(result);
    if (e != FieldError::None) return e;
    out = result;
    return FieldError::None;
}

}  // namespace

void write_config_json(const Settings& s, bool eth_present, JsonObject out) {
    out["hostname"] = copied(s.hostname);
    out["eth_present"] = eth_present;
    JsonObject wifi = out["wifi"].to<JsonObject>();
    wifi["ssid"] = copied(s.wifi.ssid);
    wifi["password_set"] = s.wifi.password[0] != '\0';
    write_ip(wifi["ip"].to<JsonObject>(), s.wifi.ip);
    write_ip(out["eth"]["ip"].to<JsonObject>(), s.eth);
}

FieldError parse_wifi_request(JsonVariantConst body, const WifiSettings& current, WifiSettings& out) {
    WifiSettings result;
    if (!copy_string(body["ssid"], result.ssid, sizeof(result.ssid))) return FieldError::Ssid;
    JsonVariantConst password = body["password"];
    if (password.isNull()) {
        if (strcmp(result.ssid, current.ssid) == 0) {
            memcpy(result.password, current.password, sizeof(result.password));
        }
    } else if (!copy_string(password, result.password, sizeof(result.password))) {
        return FieldError::Password;
    }
    const FieldError ip_error = read_ip(body["ip"], result.ip);
    if (ip_error != FieldError::None) return ip_error;
    const FieldError e = validate_wifi(result);
    if (e != FieldError::None) return e;
    out = result;
    return FieldError::None;
}

FieldError parse_eth_request(JsonVariantConst body, IpSettings& out, bool& untested) {
    IpSettings result;
    const FieldError e = read_ip(body["ip"], result);
    if (e != FieldError::None) return e;
    out = result;
    untested = body["untested"].as<bool>();
    return FieldError::None;
}

FieldError parse_hostname_request(JsonVariantConst body, char (&out)[33]) {
    char name[33] = {};
    if (!copy_string(body["hostname"], name, sizeof(name))) return FieldError::Hostname;
    const FieldError e = validate_hostname(name);
    if (e != FieldError::None) return e;
    memcpy(out, name, sizeof(name));
    return FieldError::None;
}

size_t serialize_settings(const Settings& s, char* buf, size_t cap) {
    JsonDocument doc;
    doc["v"] = kStorageVersion;
    doc["hostname"] = copied(s.hostname);
    JsonObject wifi = doc["wifi"].to<JsonObject>();
    wifi["ssid"] = copied(s.wifi.ssid);
    wifi["password"] = copied(s.wifi.password);
    write_ip(wifi["ip"].to<JsonObject>(), s.wifi.ip);
    write_ip(doc["eth"]["ip"].to<JsonObject>(), s.eth);
    if (measureJson(doc) + 1 > cap) return 0;
    return serializeJson(doc, buf, cap);
}

bool deserialize_settings(const char* buf, size_t len, Settings& out) {
    out = Settings{};
    JsonDocument doc;
    if (deserializeJson(doc, buf, len) != DeserializationError::Ok) return false;
    if (doc["v"].as<int>() != kStorageVersion) return false;

    Settings result;
    JsonVariantConst hostname = doc["hostname"];
    if (!hostname.isNull()) {
        if (!copy_string(hostname, result.hostname, sizeof(result.hostname))) return false;
        if (result.hostname[0] != '\0' && validate_hostname(result.hostname) != FieldError::None) return false;
    }
    JsonVariantConst wifi = doc["wifi"];
    if (!wifi.isNull()) {
        JsonVariantConst ssid = wifi["ssid"];
        JsonVariantConst password = wifi["password"];
        if (!ssid.isNull() && !copy_string(ssid, result.wifi.ssid, sizeof(result.wifi.ssid))) return false;
        if (!password.isNull() &&
            !copy_string(password, result.wifi.password, sizeof(result.wifi.password))) return false;
        if (read_ip(wifi["ip"], result.wifi.ip) != FieldError::None) return false;
        if (result.wifi.configured() && validate_wifi(result.wifi) != FieldError::None) return false;
    }
    if (read_ip(doc["eth"]["ip"], result.eth) != FieldError::None) return false;
    out = result;
    return true;
}

}  // namespace netmgr
