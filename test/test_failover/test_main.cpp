#include <unity.h>
#include <cstdint>
#include "netmgr/core/event_log.h"
#include "netmgr/core/failover_policy.h"

using namespace netmgr;

void setUp() {}
void tearDown() {}

static FailoverInput in(uint32_t now, bool eth_present, bool eth_ip, bool configured, bool wifi_ip) {
    return FailoverInput{now, eth_present, eth_ip, configured, wifi_ip};
}

static void test_no_eth_hw_wants_sta_immediately() {
    FailoverPolicy p;
    TEST_ASSERT_TRUE(p.update(in(0, false, false, true, false)));
    TEST_ASSERT_EQUAL(Interface::None, p.active());
    TEST_ASSERT_TRUE(p.update(in(100, false, false, true, true)));
    TEST_ASSERT_EQUAL(Interface::Wifi, p.active());
}

static void test_no_eth_hw_unconfigured_never_wants_sta() {
    FailoverPolicy p;
    TEST_ASSERT_FALSE(p.update(in(0, false, false, false, false)));
    TEST_ASSERT_FALSE(p.update(in(1000000, false, false, false, false)));
    TEST_ASSERT_EQUAL(Interface::None, p.active());
}

static void test_boot_waits_30s_for_eth_ip() {
    FailoverPolicy p;
    TEST_ASSERT_FALSE(p.update(in(1000, true, false, true, false)));
    TEST_ASSERT_FALSE(p.update(in(30999, true, false, true, false)));
    TEST_ASSERT_TRUE(p.update(in(31000, true, false, true, false)));
}

static void test_eth_ip_at_boot_never_starts_sta() {
    FailoverPolicy p;
    for (uint32_t t = 0; t <= 200000; t += 100) {
        TEST_ASSERT_FALSE(p.update(in(t, true, true, true, false)));
    }
    TEST_ASSERT_EQUAL(Interface::Eth, p.active());
}

static void test_short_eth_dropout_no_switch() {
    FailoverPolicy p;
    p.update(in(0, true, true, true, false));
    for (uint32_t t = 1000; t < 30000; t += 1000) {
        TEST_ASSERT_FALSE(p.update(in(t, true, false, true, false)));
    }
    TEST_ASSERT_FALSE(p.update(in(30000, true, true, true, false)));
    TEST_ASSERT_FALSE(p.update(in(70000, true, true, true, false)));
}

static void run_eth_loss_sequence(uint32_t base) {
    FailoverPolicy p;
    TEST_ASSERT_FALSE(p.update(in(base, true, true, true, false)));
    TEST_ASSERT_FALSE(p.update(in(base + 1000, true, false, true, false)));
    TEST_ASSERT_FALSE(p.update(in(base + 30999, true, false, true, false)));
    TEST_ASSERT_TRUE(p.update(in(base + 31000, true, false, true, false)));
}

static void test_eth_loss_starts_sta_after_30s() { run_eth_loss_sequence(0); }

static void test_failover_wraparound() { run_eth_loss_sequence(0xFFFFF000u); }

static FailoverPolicy on_wifi(uint32_t& t) {
    FailoverPolicy p;
    p.update(in(0, true, true, true, false));
    p.update(in(1000, true, false, true, false));
    p.update(in(31000, true, false, true, true));
    t = 40000;
    return p;
}

static void test_return_after_10s_stable_eth() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    TEST_ASSERT_TRUE(p.update(in(t, true, true, true, true)));
    TEST_ASSERT_TRUE(p.update(in(t + 9999, true, true, true, true)));
    TEST_ASSERT_FALSE(p.update(in(t + 10000, true, true, true, true)));
    TEST_ASSERT_EQUAL(Interface::Eth, p.active());
}

static void test_active_stays_wifi_during_holdoff() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    p.update(in(t, true, true, true, true));
    p.update(in(t + 5000, true, true, true, true));
    TEST_ASSERT_EQUAL(Interface::Wifi, p.active());
}

static void test_active_eth_when_wifi_lacks_ip_during_holdoff() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    TEST_ASSERT_TRUE(p.update(in(t, true, false, true, false)));
    TEST_ASSERT_EQUAL(Interface::None, p.active());
    TEST_ASSERT_TRUE(p.update(in(t + 100, true, true, true, false)));
    TEST_ASSERT_EQUAL(Interface::Eth, p.active());
    TEST_ASSERT_TRUE(p.update(in(t + 200, true, true, true, true)));
    TEST_ASSERT_EQUAL(Interface::Wifi, p.active());
}

static void test_settle_ignores_loss_then_falls_back() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    p.update(in(t, true, true, true, true));
    p.update(in(t + 10000, true, true, true, true));  // returned
    uint32_t r = t + 10000;
    p.on_phy_reconfigured(r);
    TEST_ASSERT_FALSE(p.update(in(r + 1, true, false, true, false)));
    TEST_ASSERT_FALSE(p.update(in(r + 59999, true, false, true, false)));
    TEST_ASSERT_TRUE(p.update(in(r + 60000, true, false, true, false)));
    TEST_ASSERT_EQUAL_UINT32(20000, p.current_return_holdoff_ms());
}

static void test_settle_loss_counts_one_flap_only() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    p.update(in(t, true, true, true, true));
    p.update(in(t + 10000, true, true, true, true));
    uint32_t r = t + 10000;
    p.on_phy_reconfigured(r);
    p.update(in(r + 1, true, false, true, false));
    p.update(in(r + 60000, true, false, true, false));
    p.update(in(r + 61000, true, false, true, false));
    TEST_ASSERT_EQUAL_UINT32(20000, p.current_return_holdoff_ms());
}

static void test_settle_loss_recovered_is_ignored() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    p.update(in(t, true, true, true, true));
    p.update(in(t + 10000, true, true, true, true));
    uint32_t r = t + 10000;
    p.on_phy_reconfigured(r);
    p.update(in(r + 1000, true, false, true, false));
    p.update(in(r + 5000, true, true, true, false));
    TEST_ASSERT_FALSE(p.update(in(r + 60000, true, true, true, false)));
    TEST_ASSERT_FALSE(p.update(in(r + 200000, true, true, true, false)));
    TEST_ASSERT_EQUAL_UINT32(10000, p.current_return_holdoff_ms());
}

static uint32_t return_to_eth(FailoverPolicy& p, uint32_t t) {
    p.update(in(t, true, true, true, true));
    TEST_ASSERT_FALSE(p.update(in(t + 10000, true, true, true, true)));
    return t + 10000;
}

static void test_scan_bounce_after_return_is_no_flap() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    uint32_t r = return_to_eth(p, t);
    p.on_phy_reconfigured(r + 1000);  // scan: Force10M
    TEST_ASSERT_FALSE(p.update(in(r + 1500, true, false, true, false)));
    TEST_ASSERT_FALSE(p.update(in(r + 4000, true, true, true, false)));
    TEST_ASSERT_FALSE(p.update(in(r + 70000, true, true, true, false)));
    TEST_ASSERT_EQUAL_UINT32(10000, p.current_return_holdoff_ms());
}

static void test_settle_cleared_early_on_ip_return() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    uint32_t r = return_to_eth(p, t);
    p.on_phy_reconfigured(r);
    TEST_ASSERT_TRUE(p.settling(r));
    p.update(in(r + 1000, true, false, true, false));
    TEST_ASSERT_TRUE(p.settling(r + 1000));
    p.update(in(r + 3000, true, true, true, false));
    TEST_ASSERT_FALSE(p.settling(r + 3000));
    p.update(in(r + 5000, true, false, true, false));  // loss outside settle
    TEST_ASSERT_EQUAL_UINT32(20000, p.current_return_holdoff_ms());
}

static void test_settle_expires_at_window_end() {
    FailoverPolicy p;
    p.update(in(0, true, true, true, false));
    p.on_phy_reconfigured(1000);
    TEST_ASSERT_TRUE(p.settling(60999));
    TEST_ASSERT_FALSE(p.settling(61000));
}

static void test_settle_while_unconfigured_no_spurious_flap() {
    FailoverPolicy p;
    p.update(in(0, true, true, false, false));
    p.on_phy_reconfigured(1000);
    for (uint32_t t = 2000; t <= 70000; t += 1000) {
        TEST_ASSERT_FALSE(p.update(in(t, true, true, false, false)));
    }
    TEST_ASSERT_FALSE(p.settling(70000));
    TEST_ASSERT_FALSE(p.update(in(100000, true, false, true, false)));
    TEST_ASSERT_EQUAL_UINT32(10000, p.current_return_holdoff_ms());
    TEST_ASSERT_FALSE(p.update(in(129999, true, false, true, false)));
    TEST_ASSERT_TRUE(p.update(in(130000, true, false, true, false)));
    TEST_ASSERT_EQUAL_UINT32(10000, p.current_return_holdoff_ms());
}

static void test_non_return_settle_without_ip_wants_sta_no_flap() {
    FailoverPolicy p;
    p.update(in(0, true, true, true, false));
    p.on_phy_reconfigured(1000);  // scan ended: RestoreAuto
    TEST_ASSERT_FALSE(p.update(in(2000, true, false, true, false)));
    TEST_ASSERT_FALSE(p.update(in(60999, true, false, true, false)));
    TEST_ASSERT_TRUE(p.update(in(61000, true, false, true, false)));
    TEST_ASSERT_EQUAL_UINT32(10000, p.current_return_holdoff_ms());
}

static void test_settle_after_counted_flap_doubles_once() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    uint32_t r = return_to_eth(p, t);
    p.update(in(r + 1000, true, false, true, false));  // plain flap
    TEST_ASSERT_EQUAL_UINT32(20000, p.current_return_holdoff_ms());
    p.on_phy_reconfigured(r + 2000);
    TEST_ASSERT_FALSE(p.update(in(r + 61999, true, false, true, false)));
    TEST_ASSERT_TRUE(p.update(in(r + 62000, true, false, true, false)));
    TEST_ASSERT_EQUAL_UINT32(20000, p.current_return_holdoff_ms());
}

static void test_return_expires_after_flap_window_across_wrap() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    uint32_t r = return_to_eth(p, t);
    for (uint64_t d = 0; d < (1ull << 32); d += (1ull << 24)) {
        TEST_ASSERT_FALSE(p.update(in(static_cast<uint32_t>(r + d), true, true, true, false)));
    }
    p.update(in(r, true, false, true, false));  // exactly 2^32 ms after the return
    TEST_ASSERT_EQUAL_UINT32(10000, p.current_return_holdoff_ms());
}

static void test_flap_doubles_holdoff_capped() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    uint32_t expected_holdoff = 10000;
    for (int i = 0; i < 9; i++) {
        TEST_ASSERT_EQUAL_UINT32(expected_holdoff, p.current_return_holdoff_ms());
        p.update(in(t, true, true, true, true));
        t += expected_holdoff;
        TEST_ASSERT_FALSE(p.update(in(t, true, true, true, true)));  // return
        t += 1000;
        p.update(in(t, true, false, true, false));  // flap
        expected_holdoff = expected_holdoff * 2 > 600000 ? 600000 : expected_holdoff * 2;
        t += 30000;
        TEST_ASSERT_TRUE(p.update(in(t, true, false, true, true)));
        t += 1000;
    }
    TEST_ASSERT_EQUAL_UINT32(600000, p.current_return_holdoff_ms());
}

static void test_loss_after_flap_window_is_no_flap() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    p.update(in(t, true, true, true, true));
    p.update(in(t + 10000, true, true, true, true));  // returned
    uint32_t r = t + 10000;
    p.update(in(r + 300000, true, true, true, false));
    p.update(in(r + 300100, true, false, true, false));
    TEST_ASSERT_EQUAL_UINT32(10000, p.current_return_holdoff_ms());
}

static void test_stable_30min_resets_holdoff() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    p.update(in(t, true, true, true, true));
    p.update(in(t + 10000, true, true, true, true));
    uint32_t r = t + 10000;
    p.update(in(r + 1000, true, false, true, false));  // flap
    TEST_ASSERT_EQUAL_UINT32(20000, p.current_return_holdoff_ms());
    p.update(in(r + 2000, true, true, true, false));
    p.update(in(r + 2000 + 1799999, true, true, true, false));
    TEST_ASSERT_EQUAL_UINT32(20000, p.current_return_holdoff_ms());
    p.update(in(r + 2000 + 1800000, true, true, true, false));
    TEST_ASSERT_EQUAL_UINT32(10000, p.current_return_holdoff_ms());
}

static void test_unconfigured_wifi_never_wanted_with_eth_loss() {
    FailoverPolicy p;
    p.update(in(0, true, true, false, false));
    TEST_ASSERT_FALSE(p.update(in(1000, true, false, false, false)));
    TEST_ASSERT_FALSE(p.update(in(500000, true, false, false, false)));
    TEST_ASSERT_EQUAL(Interface::None, p.active());
}

static void test_config_removed_while_wanted_stops_sta() {
    uint32_t t;
    FailoverPolicy p = on_wifi(t);
    TEST_ASSERT_TRUE(p.update(in(t, true, false, true, true)));
    TEST_ASSERT_FALSE(p.update(in(t + 100, true, false, false, true)));
}

static void test_event_log_newest_first_and_capacity() {
    EventLog log;
    TEST_ASSERT_EQUAL(0, log.size());
    for (uint32_t i = 1; i <= 12; i++) {
        log.record(i * 1000, Interface::Eth, Interface::Wifi);
    }
    TEST_ASSERT_EQUAL(10, log.size());
    TEST_ASSERT_EQUAL_UINT32(12000, log.at(0).uptime_ms);
    TEST_ASSERT_EQUAL_UINT32(3000, log.at(9).uptime_ms);
    log.record(13000, Interface::Wifi, Interface::Eth);
    TEST_ASSERT_EQUAL(Interface::Wifi, log.at(0).from);
    TEST_ASSERT_EQUAL(Interface::Eth, log.at(0).to);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_no_eth_hw_wants_sta_immediately);
    RUN_TEST(test_no_eth_hw_unconfigured_never_wants_sta);
    RUN_TEST(test_boot_waits_30s_for_eth_ip);
    RUN_TEST(test_eth_ip_at_boot_never_starts_sta);
    RUN_TEST(test_short_eth_dropout_no_switch);
    RUN_TEST(test_eth_loss_starts_sta_after_30s);
    RUN_TEST(test_return_after_10s_stable_eth);
    RUN_TEST(test_active_stays_wifi_during_holdoff);
    RUN_TEST(test_active_eth_when_wifi_lacks_ip_during_holdoff);
    RUN_TEST(test_scan_bounce_after_return_is_no_flap);
    RUN_TEST(test_settle_cleared_early_on_ip_return);
    RUN_TEST(test_settle_expires_at_window_end);
    RUN_TEST(test_settle_while_unconfigured_no_spurious_flap);
    RUN_TEST(test_non_return_settle_without_ip_wants_sta_no_flap);
    RUN_TEST(test_settle_after_counted_flap_doubles_once);
    RUN_TEST(test_return_expires_after_flap_window_across_wrap);
    RUN_TEST(test_settle_ignores_loss_then_falls_back);
    RUN_TEST(test_settle_loss_counts_one_flap_only);
    RUN_TEST(test_settle_loss_recovered_is_ignored);
    RUN_TEST(test_flap_doubles_holdoff_capped);
    RUN_TEST(test_loss_after_flap_window_is_no_flap);
    RUN_TEST(test_stable_30min_resets_holdoff);
    RUN_TEST(test_unconfigured_wifi_never_wanted_with_eth_loss);
    RUN_TEST(test_config_removed_while_wanted_stops_sta);
    RUN_TEST(test_failover_wraparound);
    RUN_TEST(test_event_log_newest_first_and_capacity);
    return UNITY_END();
}
