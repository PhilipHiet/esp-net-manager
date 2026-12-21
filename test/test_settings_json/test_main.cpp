#include <unity.h>
#include <cstdlib>
#include <cstring>
#include <string>
#include "netmgr/core/settings_json.h"

using namespace netmgr;

static Ipv4 ip4(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    Ipv4 r;
    r.octet[0] = a; r.octet[1] = b; r.octet[2] = c; r.octet[3] = d;
    return r;
}

static bool same_ip(const IpSettings& a, const IpSettings& b) {
    return a.mode == b.mode && a.ip == b.ip && a.netmask == b.netmask &&
           a.gateway == b.gateway && a.dns == b.dns;
}

static bool same_settings(const Settings& a, const Settings& b) {
    return strcmp(a.hostname, b.hostname) == 0 && strcmp(a.wifi.ssid, b.wifi.ssid) == 0 &&
           strcmp(a.wifi.password, b.wifi.password) == 0 && same_ip(a.wifi.ip, b.wifi.ip) &&
           same_ip(a.eth, b.eth);
}

static IpSettings static_ip() {
    IpSettings s;
    s.mode = IpMode::Static;
    s.ip = ip4(192, 168, 1, 50);
    s.netmask = ip4(255, 255, 255, 0);
    s.gateway = ip4(192, 168, 1, 1);
    s.dns = ip4(8, 8, 8, 8);
    return s;
}

static Settings full_settings() {
    Settings s;
    strcpy(s.hostname, "hems-1");
    strcpy(s.wifi.ssid, "home-net");
    strcpy(s.wifi.password, "secret-pass");
    s.wifi.ip = static_ip();
    s.eth = static_ip();
    s.eth.ip = ip4(10, 0, 0, 5);
    s.eth.netmask = ip4(255, 0, 0, 0);
    s.eth.gateway = ip4(10, 0, 0, 1);
    return s;
}

static FieldError wifi_req(const char* json, const WifiSettings& cur, WifiSettings& out) {
    JsonDocument doc;
    TEST_ASSERT_TRUE(deserializeJson(doc, json) == DeserializationError::Ok);
    return parse_wifi_request(doc.as<JsonVariantConst>(), cur, out);
}

void setUp() {}
void tearDown() {}

void test_config_json_hides_password() {
    Settings s = full_settings();
    JsonDocument doc;
    write_config_json(s, true, doc.to<JsonObject>());
    std::string text;
    serializeJson(doc, text);
    TEST_ASSERT_TRUE(text.find("secret-pass") == std::string::npos);
    TEST_ASSERT_FALSE(doc["wifi"]["password"].is<const char*>());
    TEST_ASSERT_TRUE(doc["wifi"]["password_set"].as<bool>());
    TEST_ASSERT_TRUE(doc["eth_present"].as<bool>());
    TEST_ASSERT_EQUAL_STRING("hems-1", doc["hostname"].as<const char*>());
    TEST_ASSERT_EQUAL_STRING("static", doc["wifi"]["ip"]["mode"].as<const char*>());
    TEST_ASSERT_EQUAL_STRING("192.168.1.50", doc["wifi"]["ip"]["ip"].as<const char*>());
    TEST_ASSERT_EQUAL_STRING("10.0.0.5", doc["eth"]["ip"]["ip"].as<const char*>());
}

void test_config_json_zero_addresses_empty() {
    Settings s;
    JsonDocument doc;
    write_config_json(s, false, doc.to<JsonObject>());
    TEST_ASSERT_FALSE(doc["eth_present"].as<bool>());
    TEST_ASSERT_FALSE(doc["wifi"]["password_set"].as<bool>());
    JsonObject ip = doc["wifi"]["ip"];
    TEST_ASSERT_EQUAL_STRING("dhcp", ip["mode"].as<const char*>());
    TEST_ASSERT_EQUAL_STRING("", ip["ip"].as<const char*>());
    TEST_ASSERT_EQUAL_STRING("", ip["netmask"].as<const char*>());
    TEST_ASSERT_EQUAL_STRING("", ip["gateway"].as<const char*>());
    TEST_ASSERT_EQUAL_STRING("", ip["dns"].as<const char*>());
}

void test_wifi_request_keeps_password_same_ssid() {
    WifiSettings cur;
    strcpy(cur.ssid, "home");
    strcpy(cur.password, "hunter2hunter2");
    WifiSettings out;
    TEST_ASSERT_EQUAL(FieldError::None, wifi_req("{\"ssid\":\"home\"}", cur, out));
    TEST_ASSERT_EQUAL_STRING("hunter2hunter2", out.password);
    TEST_ASSERT_TRUE(out.ip.mode == IpMode::Dhcp);
}

void test_wifi_request_drops_password_new_ssid() {
    WifiSettings cur;
    strcpy(cur.ssid, "home");
    strcpy(cur.password, "hunter2hunter2");
    WifiSettings out;
    TEST_ASSERT_EQUAL(FieldError::None, wifi_req("{\"ssid\":\"other\"}", cur, out));
    TEST_ASSERT_EQUAL_STRING("other", out.ssid);
    TEST_ASSERT_EQUAL_STRING("", out.password);
}

void test_wifi_request_ssid_33_bytes_rejected() {
    std::string json = "{\"ssid\":\"" + std::string(33, 'x') + "\"}";
    WifiSettings cur, out;
    TEST_ASSERT_EQUAL(FieldError::Ssid, wifi_req(json.c_str(), cur, out));
}

void test_wifi_request_ssid_with_quotes_roundtrip() {
    WifiSettings cur, out;
    TEST_ASSERT_EQUAL(FieldError::None, wifi_req("{\"ssid\":\"a\\\"b\\\\c\"}", cur, out));
    TEST_ASSERT_EQUAL_STRING("a\"b\\c", out.ssid);
    Settings s;
    s.wifi = out;
    char buf[512];
    size_t n = serialize_settings(s, buf, sizeof(buf));
    TEST_ASSERT_GREATER_THAN(0, n);
    Settings back;
    TEST_ASSERT_TRUE(deserialize_settings(buf, n, back));
    TEST_ASSERT_EQUAL_STRING("a\"b\\c", back.wifi.ssid);
}

void test_wifi_request_bad_static_ip() {
    WifiSettings cur, out;
    TEST_ASSERT_EQUAL(FieldError::Ip,
        wifi_req("{\"ssid\":\"x\",\"ip\":{\"mode\":\"static\",\"ip\":\"1.2.3\"}}", cur, out));
    TEST_ASSERT_EQUAL(FieldError::Ip,
        wifi_req("{\"ssid\":\"x\",\"ip\":{\"mode\":\"static\",\"ip\":\"\",\"netmask\":\"255.255.255.0\"}}", cur, out));
    TEST_ASSERT_EQUAL(FieldError::Netmask,
        wifi_req("{\"ssid\":\"x\",\"ip\":{\"mode\":\"static\",\"ip\":\"10.0.0.2\",\"netmask\":\"\"}}", cur, out));
}

void test_wifi_request_bad_mode() {
    WifiSettings cur, out;
    TEST_ASSERT_EQUAL(FieldError::Mode,
        wifi_req("{\"ssid\":\"x\",\"ip\":{\"mode\":\"auto\"}}", cur, out));
}

void test_ip_object_without_mode_rejected() {
    JsonDocument doc;
    IpSettings out;
    bool untested = false;
    deserializeJson(doc, "{\"ip\":{\"ip\":\"10.0.0.2\",\"netmask\":\"255.255.255.0\"}}");
    TEST_ASSERT_EQUAL(FieldError::Mode, parse_eth_request(doc.as<JsonVariantConst>(), out, untested));
    deserializeJson(doc, "{\"ip\":{}}");
    TEST_ASSERT_EQUAL(FieldError::Mode, parse_eth_request(doc.as<JsonVariantConst>(), out, untested));
    WifiSettings cur, wout;
    TEST_ASSERT_EQUAL(FieldError::Mode,
        wifi_req("{\"ssid\":\"x\",\"ip\":{\"ip\":\"10.0.0.2\",\"netmask\":\"255.255.255.0\"}}", cur, wout));
}

void test_wifi_request_static_ok_with_empty_gateway_dns() {
    WifiSettings cur, out;
    TEST_ASSERT_EQUAL(FieldError::None, wifi_req(
        "{\"ssid\":\"x\",\"password\":\"longenough\",\"ip\":{\"mode\":\"static\","
        "\"ip\":\"10.0.0.2\",\"netmask\":\"255.255.255.0\",\"gateway\":\"\",\"extra\":1}}", cur, out));
    TEST_ASSERT_TRUE(out.ip.mode == IpMode::Static);
    TEST_ASSERT_TRUE(out.ip.gateway.is_zero());
    TEST_ASSERT_TRUE(out.ip.dns.is_zero());
    TEST_ASSERT_EQUAL_STRING("longenough", out.password);
}

void test_eth_request_untested_flag() {
    JsonDocument doc;
    IpSettings out;
    bool untested = false;
    deserializeJson(doc, "{\"ip\":{\"mode\":\"static\",\"ip\":\"10.0.0.2\",\"netmask\":\"255.255.255.0\"},\"untested\":true}");
    TEST_ASSERT_EQUAL(FieldError::None, parse_eth_request(doc.as<JsonVariantConst>(), out, untested));
    TEST_ASSERT_TRUE(untested);
    TEST_ASSERT_TRUE(out.mode == IpMode::Static);
    deserializeJson(doc, "{\"ip\":{\"mode\":\"dhcp\"}}");
    untested = true;
    TEST_ASSERT_EQUAL(FieldError::None, parse_eth_request(doc.as<JsonVariantConst>(), out, untested));
    TEST_ASSERT_FALSE(untested);
}

void test_hostname_request_invalid() {
    JsonDocument doc;
    char out[33] = "keep";
    deserializeJson(doc, "{\"hostname\":\"a_b\"}");
    TEST_ASSERT_EQUAL(FieldError::Hostname, parse_hostname_request(doc.as<JsonVariantConst>(), out));
    deserializeJson(doc, "{}");
    TEST_ASSERT_EQUAL(FieldError::Hostname, parse_hostname_request(doc.as<JsonVariantConst>(), out));
    deserializeJson(doc, "{\"hostname\":\"hems-1\"}");
    TEST_ASSERT_EQUAL(FieldError::None, parse_hostname_request(doc.as<JsonVariantConst>(), out));
    TEST_ASSERT_EQUAL_STRING("hems-1", out);
}

void test_storage_roundtrip() {
    Settings s = full_settings();
    char buf[1024];
    size_t n = serialize_settings(s, buf, sizeof(buf));
    TEST_ASSERT_GREATER_THAN(0, n);
    TEST_ASSERT_EQUAL(strlen(buf), n);
    Settings back;
    TEST_ASSERT_TRUE(deserialize_settings(buf, n, back));
    TEST_ASSERT_TRUE(same_settings(s, back));
}

void test_serialize_cap_too_small_returns_zero() {
    Settings s = full_settings();
    char buf[16];
    TEST_ASSERT_EQUAL(0, serialize_settings(s, buf, sizeof(buf)));
}

// Fails every allocation after the first `budget` ones.
class BudgetAllocator : public ArduinoJson::Allocator {
public:
    explicit BudgetAllocator(int budget) : budget_(budget) {}
    void* allocate(size_t size) override { return take() ? malloc(size) : nullptr; }
    void deallocate(void* ptr) override { free(ptr); }
    void* reallocate(void* ptr, size_t new_size) override {
        return take() ? realloc(ptr, new_size) : nullptr;
    }

private:
    bool take() { return budget_-- > 0; }
    int budget_;
};

void test_serialize_out_of_memory_returns_zero() {
    Settings s = full_settings();
    char buf[1024];
    int zero_results = 0;
    for (int budget = 0; budget < 64; budget++) {
        BudgetAllocator alloc(budget);
        const size_t n = serialize_settings(s, buf, sizeof(buf), &alloc);
        if (n == 0) {
            zero_results++;
            continue;
        }
        Settings back;
        TEST_ASSERT_TRUE(deserialize_settings(buf, n, back));
        TEST_ASSERT_TRUE_MESSAGE(same_settings(s, back), buf);
    }
    TEST_ASSERT_GREATER_THAN(0, zero_results);
    TEST_ASSERT_LESS_THAN(64, zero_results);
}

void test_deserialize_truncated_blob_gives_defaults() {
    Settings s = full_settings();
    char buf[1024];
    size_t n = serialize_settings(s, buf, sizeof(buf));
    Settings out = full_settings();
    TEST_ASSERT_FALSE(deserialize_settings(buf, n / 2, out));
    TEST_ASSERT_TRUE(same_settings(out, Settings{}));
}

void test_deserialize_wrong_version_gives_defaults() {
    const char* blob = "{\"v\":2,\"hostname\":\"hems-1\"}";
    Settings out = full_settings();
    TEST_ASSERT_FALSE(deserialize_settings(blob, strlen(blob), out));
    TEST_ASSERT_TRUE(same_settings(out, Settings{}));
}

void test_deserialize_invalid_hostname_falls_back() {
    const char* blob = "{\"v\":1,\"hostname\":\"a_b\",\"wifi\":{\"ssid\":\"home\"}}";
    Settings out = full_settings();
    TEST_ASSERT_TRUE(deserialize_settings(blob, strlen(blob), out));
    TEST_ASSERT_EQUAL_STRING("", out.hostname);
    TEST_ASSERT_EQUAL_STRING("home", out.wifi.ssid);
}

void test_deserialize_invalid_wifi_falls_back_alone() {
    const char* blob =
        "{\"v\":1,\"hostname\":\"hems-1\","
        "\"wifi\":{\"ssid\":\"home\",\"password\":\"short\",\"ip\":{\"mode\":\"dhcp\"}},"
        "\"eth\":{\"ip\":{\"mode\":\"static\",\"ip\":\"10.0.0.5\",\"netmask\":\"255.0.0.0\","
        "\"gateway\":\"10.0.0.1\"}}}";
    Settings expected = full_settings();
    expected.wifi = WifiSettings{};
    expected.eth.dns = Ipv4{};
    Settings out;
    TEST_ASSERT_TRUE(deserialize_settings(blob, strlen(blob), out));
    TEST_ASSERT_TRUE(same_settings(expected, out));
}

void test_deserialize_invalid_eth_falls_back_alone() {
    const char* blob =
        "{\"v\":1,\"hostname\":\"hems-1\","
        "\"wifi\":{\"ssid\":\"home\",\"password\":\"longenough\",\"ip\":{\"mode\":\"dhcp\"}},"
        "\"eth\":{\"ip\":{\"mode\":\"static\",\"ip\":\"1.2.3\"}}}";
    Settings out = full_settings();
    TEST_ASSERT_TRUE(deserialize_settings(blob, strlen(blob), out));
    TEST_ASSERT_EQUAL_STRING("hems-1", out.hostname);
    TEST_ASSERT_EQUAL_STRING("home", out.wifi.ssid);
    TEST_ASSERT_EQUAL_STRING("longenough", out.wifi.password);
    TEST_ASSERT_TRUE(same_ip(IpSettings{}, out.eth));
}

void test_deserialize_stored_ip_without_mode_falls_back() {
    const char* blob =
        "{\"v\":1,\"wifi\":{\"ssid\":\"home\",\"ip\":{\"ip\":\"10.0.0.2\",\"netmask\":\"255.255.255.0\"}}}";
    Settings out = full_settings();
    TEST_ASSERT_TRUE(deserialize_settings(blob, strlen(blob), out));
    TEST_ASSERT_EQUAL_STRING("", out.wifi.ssid);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_config_json_hides_password);
    RUN_TEST(test_config_json_zero_addresses_empty);
    RUN_TEST(test_wifi_request_keeps_password_same_ssid);
    RUN_TEST(test_wifi_request_drops_password_new_ssid);
    RUN_TEST(test_wifi_request_ssid_33_bytes_rejected);
    RUN_TEST(test_wifi_request_ssid_with_quotes_roundtrip);
    RUN_TEST(test_wifi_request_bad_static_ip);
    RUN_TEST(test_wifi_request_bad_mode);
    RUN_TEST(test_wifi_request_static_ok_with_empty_gateway_dns);
    RUN_TEST(test_eth_request_untested_flag);
    RUN_TEST(test_hostname_request_invalid);
    RUN_TEST(test_storage_roundtrip);
    RUN_TEST(test_serialize_cap_too_small_returns_zero);
    RUN_TEST(test_deserialize_truncated_blob_gives_defaults);
    RUN_TEST(test_deserialize_wrong_version_gives_defaults);
    RUN_TEST(test_deserialize_invalid_hostname_falls_back);
    RUN_TEST(test_deserialize_invalid_wifi_falls_back_alone);
    RUN_TEST(test_deserialize_invalid_eth_falls_back_alone);
    RUN_TEST(test_deserialize_stored_ip_without_mode_falls_back);
    RUN_TEST(test_serialize_out_of_memory_returns_zero);
    RUN_TEST(test_ip_object_without_mode_rejected);
    return UNITY_END();
}
