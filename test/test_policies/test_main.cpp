#include <unity.h>
#include <cstddef>
#include "netmgr/core/ap_policy.h"
#include "netmgr/core/phy_speed_policy.h"

using namespace netmgr;

void setUp() {}
void tearDown() {}

static void test_ap_not_started_before_delay() {
    ApPolicy p;
    TEST_ASSERT_EQUAL(ApAction::None, p.update(1000, false, false, false));
    TEST_ASSERT_EQUAL(ApAction::None, p.update(60999, false, false, false));
    TEST_ASSERT_FALSE(p.active());
}

static void test_ap_starts_once_at_delay() {
    ApPolicy p;
    p.update(1000, false, false, false);
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(61000, false, false, false));
    TEST_ASSERT_TRUE(p.active());
    TEST_ASSERT_EQUAL(ApAction::None, p.update(62000, false, false, false));
}

static void test_ap_never_starts_with_ip() {
    ApPolicy p;
    p.update(0, true, false, false);
    TEST_ASSERT_EQUAL(ApAction::None, p.update(500000, true, false, false));
    TEST_ASSERT_FALSE(p.active());
}

static void test_ap_stops_once_when_ip_arrives() {
    ApPolicy p;
    p.update(0, false, false, false);
    p.update(60000, false, false, false);
    TEST_ASSERT_EQUAL(ApAction::Stop, p.update(70000, true, false, false));
    TEST_ASSERT_FALSE(p.active());
    TEST_ASSERT_EQUAL(ApAction::None, p.update(71000, true, false, false));
}

static void test_ap_timer_restarts_on_ip_loss() {
    ApPolicy p;
    p.update(0, true, false, false);
    p.update(100000, true, false, false);
    // cable pulled at t=100000 -> AP due at 160000, not at 60000
    TEST_ASSERT_EQUAL(ApAction::None, p.update(100001, false, false, false));
    TEST_ASSERT_EQUAL(ApAction::None, p.update(159999, false, false, false));
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(160001, false, false, false));
}

static void test_ap_millis_wraparound() {
    ApPolicy p;
    const uint32_t near_wrap = 0xFFFFFFFFu - 30000u;
    p.update(near_wrap, false, false, false);
    // 30001 ms later the counter has wrapped to 0
    TEST_ASSERT_EQUAL(ApAction::None, p.update(0, false, false, false));
    // 60000 ms after near_wrap
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(near_wrap + 60000u, false, false, false));
}

static void test_ap_retries_after_failed_start() {
    ApPolicy p;
    p.update(0, false, false, false);
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(60000, false, false, false));
    p.on_start_failed(60000);
    TEST_ASSERT_FALSE(p.active());
    TEST_ASSERT_EQUAL(ApAction::None, p.update(61000, false, false, false));
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(120000, false, false, false));
}

static void test_ap_stops_on_link_up_without_ip() {
    ApPolicy p;
    p.update(0, false, false, false);
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(60000, false, false, false));
    TEST_ASSERT_TRUE(p.active());
    // link up, still no IP: AP stops immediately (errata: AP clock disturbs eth)
    TEST_ASSERT_EQUAL(ApAction::Stop, p.update(70000, false, true, false));
    TEST_ASSERT_FALSE(p.active());
    TEST_ASSERT_EQUAL(ApAction::None, p.update(70001, false, true, false));
}

static void test_ap_restarts_15s_after_link_up_without_ip() {
    ApPolicy p;
    p.update(0, false, false, false);
    p.update(60000, false, false, false);      // boot timeout: AP on
    p.update(70000, false, true, false);       // link up: AP off, backoff armed
    TEST_ASSERT_EQUAL(ApAction::None, p.update(70000 + 15000 - 1, false, true, false));
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(70000 + 15000, false, true, false));
    TEST_ASSERT_TRUE(p.active());
}

static void test_ap_link_backoff_doubles() {
    ApPolicy p;
    uint32_t t = 0;
    p.update(t, false, true, false);  // link up from boot, no IP
    // waits: 15 s, then 30 s, then 60 s (each Start doubles the next wait)
    const uint32_t waits[] = {15000, 30000, 60000};
    for (size_t i = 0; i < 3; ++i) {
        TEST_ASSERT_EQUAL(ApAction::None, p.update(t + waits[i] - 1, false, true, false));
        TEST_ASSERT_EQUAL(ApAction::Start, p.update(t + waits[i], false, true, false));
        t += waits[i];
        p.on_start_failed(t);  // AP start failed: retry after the doubled wait
    }
}

static void test_ap_link_backoff_caps_at_4h() {
    ApPolicy p;
    constexpr uint32_t kCap = 4u * 3600u * 1000u;
    uint32_t t = 0;
    uint32_t wait = 15000;
    p.update(t, false, true, false);
    for (int i = 0; i < 12; ++i) {
        t += wait;
        TEST_ASSERT_EQUAL(ApAction::Start, p.update(t, false, true, false));
        p.on_start_failed(t);
        TEST_ASSERT_TRUE(wait <= kCap);
        wait = (wait <= kCap / 2) ? wait * 2 : kCap;
    }
    // wait has saturated at the cap: two more full-cap spaced restarts
    t += kCap;
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(t, false, true, false));
    p.on_start_failed(t);
    t += kCap;
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(t, false, true, false));
}

static void test_ap_link_up_resets_backoff() {
    ApPolicy p;
    uint32_t t = 0;
    p.update(t, false, true, false);
    t += 15000;
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(t, false, true, false));  // backoff now 30 s
    p.on_start_failed(t);
    // fresh link down/up cycle resets the backoff to 15 s (not 30 s)
    p.update(t + 5000, false, false, false);
    p.update(t + 6000, false, true, false);
    TEST_ASSERT_EQUAL(ApAction::None, p.update(t + 6000 + 15000 - 1, false, true, false));
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(t + 6000 + 15000, false, true, false));
}

static void test_phy_stays_auto_without_wireless() {
    PhySpeedPolicy p;
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(false, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(false, true));
}

static void test_phy_forces_10m_when_wireless_starts() {
    PhySpeedPolicy p;
    TEST_ASSERT_EQUAL(PhySpeedAction::Force10M, p.update(true, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(true, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(true, true));
}

static void test_phy_restores_after_wireless_off_with_ip() {
    PhySpeedPolicy p;
    TEST_ASSERT_EQUAL(PhySpeedAction::Force10M, p.update(true, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::RestoreAuto, p.update(false, true));
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(false, true));
}

static void test_phy_keeps_10m_until_ip_returns() {
    PhySpeedPolicy p;
    TEST_ASSERT_EQUAL(PhySpeedAction::Force10M, p.update(true, false));
    // Wireless is off, but DHCP has not reacquired an address yet: stay at 10M
    // instead of renegotiating the link a second time.
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(false, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(false, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::RestoreAuto, p.update(false, true));
}

static void test_phy_retries_force_after_failure() {
    PhySpeedPolicy p;
    TEST_ASSERT_EQUAL(PhySpeedAction::Force10M, p.update(true, false));
    p.on_action_failed(PhySpeedAction::Force10M);
    TEST_ASSERT_EQUAL(PhySpeedAction::Force10M, p.update(true, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(true, false));
}

static void test_phy_retries_restore_after_failure() {
    PhySpeedPolicy p;
    TEST_ASSERT_EQUAL(PhySpeedAction::Force10M, p.update(true, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::RestoreAuto, p.update(false, true));
    p.on_action_failed(PhySpeedAction::RestoreAuto);
    TEST_ASSERT_EQUAL(PhySpeedAction::RestoreAuto, p.update(false, true));
    TEST_ASSERT_EQUAL(PhySpeedAction::None, p.update(false, true));
}

static void test_phy_second_wireless_cycle_forces_again() {
    PhySpeedPolicy p;
    TEST_ASSERT_EQUAL(PhySpeedAction::Force10M, p.update(true, false));
    TEST_ASSERT_EQUAL(PhySpeedAction::RestoreAuto, p.update(false, true));
    TEST_ASSERT_EQUAL(PhySpeedAction::Force10M, p.update(true, true));
}


static void test_ap_opens_immediately_when_nothing_to_wait_for() {
    ApPolicy p;
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(0, false, false, true));
    TEST_ASSERT_TRUE(p.active());
}

static void test_ap_stops_on_wifi_ip() {
    ApPolicy p;
    p.update(0, false, false, false);
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(60000, false, false, false));
    TEST_ASSERT_EQUAL(ApAction::Stop, p.update(61000, true, false, false));
    TEST_ASSERT_FALSE(p.active());
}

static void test_ap_linger_keeps_open_then_stops() {
    ApPolicy p;
    p.update(0, false, false, true);
    p.hold_open(100000);
    TEST_ASSERT_EQUAL(ApAction::None, p.update(100001, true, false, false));
    TEST_ASSERT_TRUE(p.active());
    TEST_ASSERT_EQUAL(ApAction::None, p.update(159999, true, false, false));
    TEST_ASSERT_EQUAL(ApAction::Stop, p.update(160000, true, false, false));
    TEST_ASSERT_FALSE(p.active());
}

static void test_ap_hold_open_ignored_while_inactive() {
    ApPolicy p;
    p.update(0, false, false, false);
    p.hold_open(50000);
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(60000, false, false, false));
    TEST_ASSERT_EQUAL(ApAction::Stop, p.update(61000, true, false, false));
}

static void test_ap_start_failed_clears_linger() {
    ApPolicy p;
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(0, false, false, true));
    p.hold_open(10);
    p.on_start_failed(10);
    TEST_ASSERT_EQUAL(ApAction::Start, p.update(20, false, false, true));
    TEST_ASSERT_EQUAL(ApAction::Stop, p.update(30, true, false, false));
}

static void test_ap_link_rise_stops_even_during_linger() {
    ApPolicy p;
    p.update(0, false, false, true);
    p.hold_open(100000);
    TEST_ASSERT_EQUAL(ApAction::None, p.update(100001, true, false, false));
    TEST_ASSERT_EQUAL(ApAction::Stop, p.update(100002, true, true, false));
    TEST_ASSERT_FALSE(p.active());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_ap_not_started_before_delay);
    RUN_TEST(test_ap_starts_once_at_delay);
    RUN_TEST(test_ap_never_starts_with_ip);
    RUN_TEST(test_ap_stops_once_when_ip_arrives);
    RUN_TEST(test_ap_timer_restarts_on_ip_loss);
    RUN_TEST(test_ap_millis_wraparound);
    RUN_TEST(test_ap_retries_after_failed_start);
    RUN_TEST(test_ap_stops_on_link_up_without_ip);
    RUN_TEST(test_ap_restarts_15s_after_link_up_without_ip);
    RUN_TEST(test_ap_link_backoff_doubles);
    RUN_TEST(test_ap_link_backoff_caps_at_4h);
    RUN_TEST(test_ap_link_up_resets_backoff);
    RUN_TEST(test_phy_stays_auto_without_wireless);
    RUN_TEST(test_phy_forces_10m_when_wireless_starts);
    RUN_TEST(test_phy_restores_after_wireless_off_with_ip);
    RUN_TEST(test_phy_keeps_10m_until_ip_returns);
    RUN_TEST(test_phy_retries_force_after_failure);
    RUN_TEST(test_phy_retries_restore_after_failure);
    RUN_TEST(test_phy_second_wireless_cycle_forces_again);
    RUN_TEST(test_ap_opens_immediately_when_nothing_to_wait_for);
    RUN_TEST(test_ap_stops_on_wifi_ip);
    RUN_TEST(test_ap_linger_keeps_open_then_stops);
    RUN_TEST(test_ap_link_rise_stops_even_during_linger);
    RUN_TEST(test_ap_hold_open_ignored_while_inactive);
    RUN_TEST(test_ap_start_failed_clears_linger);
    return UNITY_END();
}
