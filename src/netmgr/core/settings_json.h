#pragma once
#include <ArduinoJson.h>
#include <cstddef>
#include "netmgr/core/types.h"
#include "netmgr/core/validation.h"

namespace netmgr {

// API view, never contains a password.
void write_config_json(const Settings& s, bool eth_present, JsonObject out);

// A missing "password" keeps current.password only when the ssid is unchanged.
// A missing "ip" means DHCP; an "ip" object requires "mode".
// `out` is written only on success.
FieldError parse_wifi_request(JsonVariantConst body, const WifiSettings& current, WifiSettings& out);
FieldError parse_eth_request(JsonVariantConst body, IpSettings& out, bool& untested);
FieldError parse_hostname_request(JsonVariantConst body, char (&out)[33]);

// Storage blob, includes the password. Returns bytes written (without NUL),
// 0 if cap is too small or the document ran out of memory.
size_t serialize_settings(const Settings& s, char* buf, size_t cap);
size_t serialize_settings(const Settings& s, char* buf, size_t cap, ArduinoJson::Allocator* allocator);
// Returns false and sets out = Settings{} for unparseable JSON or a wrong or
// missing "v". Otherwise returns true; hostname, wifi and eth each fall back
// to their defaults on their own when missing or invalid.
bool deserialize_settings(const char* buf, size_t len, Settings& out);

}  // namespace netmgr
