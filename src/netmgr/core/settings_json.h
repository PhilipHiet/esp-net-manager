#pragma once
#include <ArduinoJson.h>
#include <cstddef>
#include "netmgr/core/types.h"
#include "netmgr/core/validation.h"

namespace netmgr {

// API view, never contains a password.
void write_config_json(const Settings& s, bool eth_present, JsonObject out);

// A missing "password" keeps current.password only when the ssid is unchanged.
// A missing "ip" means DHCP. `out` is written only on success.
FieldError parse_wifi_request(JsonVariantConst body, const WifiSettings& current, WifiSettings& out);
FieldError parse_eth_request(JsonVariantConst body, IpSettings& out, bool& untested);
FieldError parse_hostname_request(JsonVariantConst body, char (&out)[33]);

// Storage blob, includes the password. Returns bytes written (without NUL), 0 if cap is too small.
size_t serialize_settings(const Settings& s, char* buf, size_t cap);
// On any failure returns false and sets out = Settings{}.
bool deserialize_settings(const char* buf, size_t len, Settings& out);

}  // namespace netmgr
