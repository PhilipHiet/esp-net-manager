#pragma once
#include "netmgr/core/types.h"

namespace netmgr {

enum class FieldError : uint8_t { None, Ssid, Password, Hostname, Mode, Ip, Netmask, Gateway, Dns };

bool parse_ipv4(const char* text, Ipv4& out);
void format_ipv4(const Ipv4& ip, char (&out)[16]);
FieldError validate_ip_settings(const IpSettings& s);
FieldError validate_wifi(const WifiSettings& w);
FieldError validate_hostname(const char* name);
const char* field_name(FieldError e);

}  // namespace netmgr
