#include <unity.h>
#include <cstring>
#if __has_include(<sys/mman.h>)
#include <sys/mman.h>
#include <unistd.h>
#endif
#include "netmgr/core/validation.h"

using namespace netmgr;

static Ipv4 ip4(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    Ipv4 r;
    r.octet[0] = a; r.octet[1] = b; r.octet[2] = c; r.octet[3] = d;
    return r;
}

static IpSettings valid_static() {
    IpSettings s;
    s.mode = IpMode::Static;
    s.ip = ip4(192, 168, 1, 50);
    s.netmask = ip4(255, 255, 255, 0);
    s.gateway = ip4(192, 168, 1, 1);
    s.dns = ip4(192, 168, 1, 1);
    return s;
}

void setUp() {}
void tearDown() {}

void test_parse_ipv4_valid() {
    Ipv4 ip;
    TEST_ASSERT_TRUE(parse_ipv4("192.168.1.50", ip));
    TEST_ASSERT_TRUE(ip == ip4(192, 168, 1, 50));
    TEST_ASSERT_TRUE(parse_ipv4("0.0.0.0", ip));
    TEST_ASSERT_TRUE(ip.is_zero());
}

void test_parse_ipv4_rejects() {
    const char* bad[] = {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "01.2.3.4",
                         " 1.2.3.4", "1.2.3.4 ", "a.b.c.d", "1..2.3", "1.2.3.", "1.2.3.4444"};
    for (const char* s : bad) {
        Ipv4 ip;
        TEST_ASSERT_FALSE_MESSAGE(parse_ipv4(s, ip), s);
    }
    { Ipv4 ip; TEST_ASSERT_FALSE(parse_ipv4(nullptr, ip)); }
}

void test_format_ipv4_roundtrip() {
    Ipv4 ip;
    TEST_ASSERT_TRUE(parse_ipv4("10.0.0.255", ip));
    char buf[16];
    format_ipv4(ip, buf);
    TEST_ASSERT_EQUAL_STRING("10.0.0.255", buf);
}

void test_dhcp_ignores_fields() {
    IpSettings s;
    s.mode = IpMode::Dhcp;
    s.ip = ip4(0, 0, 0, 0);
    s.netmask = ip4(1, 2, 3, 4);
    s.gateway = ip4(9, 9, 9, 9);
    TEST_ASSERT_EQUAL(FieldError::None, validate_ip_settings(s));
}

void test_static_ip_ok() {
    IpSettings s = valid_static();
    TEST_ASSERT_EQUAL(FieldError::None, validate_ip_settings(s));
    s.gateway = Ipv4();
    s.dns = Ipv4();
    TEST_ASSERT_EQUAL(FieldError::None, validate_ip_settings(s));
}

void test_static_ip_rejects_zero_ip() {
    IpSettings s = valid_static();
    s.ip = Ipv4();
    TEST_ASSERT_EQUAL(FieldError::Ip, validate_ip_settings(s));
}

void test_static_ip_rejects_noncontiguous_mask() {
    IpSettings s = valid_static();
    s.netmask = ip4(255, 0, 255, 0);
    TEST_ASSERT_EQUAL(FieldError::Netmask, validate_ip_settings(s));
    s.netmask = Ipv4();
    TEST_ASSERT_EQUAL(FieldError::Netmask, validate_ip_settings(s));
}

void test_static_ip_rejects_network_and_broadcast() {
    IpSettings s = valid_static();
    s.ip = ip4(192, 168, 1, 0);
    TEST_ASSERT_EQUAL(FieldError::Ip, validate_ip_settings(s));
    s.ip = ip4(192, 168, 1, 255);
    TEST_ASSERT_EQUAL(FieldError::Ip, validate_ip_settings(s));
}

void test_static_ip_rejects_gateway_outside_subnet() {
    IpSettings s = valid_static();
    s.gateway = ip4(192, 168, 2, 1);
    TEST_ASSERT_EQUAL(FieldError::Gateway, validate_ip_settings(s));
}

void test_ssid_utf8_32_bytes_ok() {
    WifiSettings w;
    for (int i = 0; i < 16; i++) std::memcpy(w.ssid + i * 2, "\xC3\xA4", 2);
    TEST_ASSERT_EQUAL(32, std::strlen(w.ssid));
    TEST_ASSERT_EQUAL(FieldError::None, validate_wifi(w));
    w.ssid[0] = '\0';
    TEST_ASSERT_EQUAL(FieldError::Ssid, validate_wifi(w));
}

void test_ssid_unterminated_rejected() {
    WifiSettings w;
    std::memset(w.ssid, 'a', sizeof(w.ssid));
    TEST_ASSERT_EQUAL(FieldError::Ssid, validate_wifi(w));
}

void test_password_lengths() {
    WifiSettings w;
    std::strcpy(w.ssid, "net");
    TEST_ASSERT_EQUAL(FieldError::None, validate_wifi(w));
    std::memset(w.password, 'p', 7); w.password[7] = '\0';
    TEST_ASSERT_EQUAL(FieldError::Password, validate_wifi(w));
    std::memset(w.password, 'p', 8); w.password[8] = '\0';
    TEST_ASSERT_EQUAL(FieldError::None, validate_wifi(w));
    std::memset(w.password, 'p', 63); w.password[63] = '\0';
    TEST_ASSERT_EQUAL(FieldError::None, validate_wifi(w));
    std::memset(w.password, 'p', 64);
    TEST_ASSERT_EQUAL(FieldError::Password, validate_wifi(w));
}

void test_hostname_rules() {
    TEST_ASSERT_EQUAL(FieldError::None, validate_hostname("netmgr-3fa2"));
    const char* bad[] = {"-a", "a-", "", "a_b", "a b"};
    for (const char* s : bad) TEST_ASSERT_EQUAL_MESSAGE(FieldError::Hostname, validate_hostname(s), s);
    TEST_ASSERT_EQUAL(FieldError::Hostname, validate_hostname("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    TEST_ASSERT_EQUAL(FieldError::None, validate_hostname("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
}

void test_hostname_unterminated_buffer_rejected() {
#if __has_include(<sys/mman.h>)
    // Buffer ends flush against an inaccessible page: any over-read faults.
    const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    void* mem = mmap(nullptr, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    TEST_ASSERT_TRUE(mem != MAP_FAILED);
    char* base = static_cast<char*>(mem);
    TEST_ASSERT_EQUAL(0, mprotect(base + page, page, PROT_NONE));
    char* name = base + page - 33;
#else
    char storage[33];
    char* name = storage;
#endif
    std::memset(name, 'a', 33);
    TEST_ASSERT_EQUAL(FieldError::Hostname, validate_hostname(name));
#if __has_include(<sys/mman.h>)
    munmap(mem, 2 * page);
#endif
}

void test_field_names() {
    TEST_ASSERT_EQUAL_STRING("gateway", field_name(FieldError::Gateway));
    TEST_ASSERT_EQUAL_STRING("", field_name(FieldError::None));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_ipv4_valid);
    RUN_TEST(test_parse_ipv4_rejects);
    RUN_TEST(test_format_ipv4_roundtrip);
    RUN_TEST(test_dhcp_ignores_fields);
    RUN_TEST(test_static_ip_ok);
    RUN_TEST(test_static_ip_rejects_zero_ip);
    RUN_TEST(test_static_ip_rejects_noncontiguous_mask);
    RUN_TEST(test_static_ip_rejects_network_and_broadcast);
    RUN_TEST(test_static_ip_rejects_gateway_outside_subnet);
    RUN_TEST(test_ssid_utf8_32_bytes_ok);
    RUN_TEST(test_ssid_unterminated_rejected);
    RUN_TEST(test_password_lengths);
    RUN_TEST(test_hostname_rules);
    RUN_TEST(test_hostname_unterminated_buffer_rejected);
    RUN_TEST(test_field_names);
    return UNITY_END();
}
