#include <unity.h>
#include <cstdint>
#include "netmgr/core/apply_job.h"

using namespace netmgr;

void setUp() {}
void tearDown() {}

static IpSettings dhcp() { return IpSettings{}; }

static IpSettings static_gw(bool with_gateway) {
    IpSettings s;
    s.mode = IpMode::Static;
    s.ip = {{192, 168, 1, 50}};
    s.netmask = {{255, 255, 255, 0}};
    if (with_gateway) s.gateway = {{192, 168, 1, 1}};
    return s;
}

static ApplyObservation obs(bool link, bool ip, bool gw = false,
                            WifiFailure f = WifiFailure::None) {
    return ApplyObservation{link, ip, gw, f};
}

static void test_start_busy_while_testing() {
    ApplyJob j;
    TEST_ASSERT_EQUAL(StartResult::Started, j.start(ApplyKind::Wifi, 0, dhcp(), false, false));
    TEST_ASSERT_EQUAL(StartResult::Busy, j.start(ApplyKind::Eth, 5, dhcp(), false, true));
    TEST_ASSERT_EQUAL(ApplyKind::Wifi, j.kind());
    TEST_ASSERT_EQUAL(ApplyState::Testing, j.state());
}

static void test_eth_link_down_rejected_unless_untested() {
    ApplyJob j;
    TEST_ASSERT_EQUAL(StartResult::LinkDown, j.start(ApplyKind::Eth, 0, dhcp(), false, false));
    TEST_ASSERT_EQUAL(ApplyState::Idle, j.state());
    TEST_ASSERT_EQUAL(StartResult::Started, j.start(ApplyKind::Eth, 0, dhcp(), true, false));
    TEST_ASSERT_EQUAL(ApplyState::Testing, j.state());
}

static void test_untested_eth_applies_then_persists() {
    ApplyJob j;
    j.start(ApplyKind::Eth, 0, dhcp(), true, false);
    TEST_ASSERT_EQUAL(ApplyCommand::ApplyCandidate, j.update(10, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyCommand::PersistCandidate, j.update(20, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyState::Succeeded, j.state());
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(30, obs(false, false)));
}

static void test_untested_ignored_for_wifi() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 0, dhcp(), true, false);
    j.update(0, obs(false, false));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(10, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyCommand::PersistCandidate, j.update(20, obs(false, true)));
}

static void test_wifi_dhcp_success() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 100, dhcp(), false, false);
    TEST_ASSERT_EQUAL(ApplyCommand::ApplyCandidate, j.update(100, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(200, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyCommand::PersistCandidate, j.update(300, obs(false, true)));
    TEST_ASSERT_EQUAL(ApplyState::Succeeded, j.state());
    TEST_ASSERT_EQUAL(ApplyReason::None, j.reason());
}

static void test_first_update_ignores_observation() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 0, dhcp(), false, false);
    TEST_ASSERT_EQUAL(ApplyCommand::ApplyCandidate, j.update(0, obs(false, true)));
    TEST_ASSERT_EQUAL(ApplyState::Testing, j.state());
}

static void test_wifi_auth_failed_restores() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 0, dhcp(), false, false);
    j.update(0, obs(false, false));
    TEST_ASSERT_EQUAL(ApplyCommand::RestorePrevious,
                      j.update(100, obs(false, false, false, WifiFailure::AuthFailed)));
    TEST_ASSERT_EQUAL(ApplyState::Failed, j.state());
    TEST_ASSERT_EQUAL(ApplyReason::AuthFailed, j.reason());
}

static void test_wifi_no_ap_found_restores() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 0, dhcp(), false, false);
    j.update(0, obs(false, false));
    TEST_ASSERT_EQUAL(ApplyCommand::RestorePrevious,
                      j.update(100, obs(false, false, false, WifiFailure::NoApFound)));
    TEST_ASSERT_EQUAL(ApplyReason::NoApFound, j.reason());
}

static void test_wifi_timeout_no_ip() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 1000, dhcp(), false, false);
    j.update(1000, obs(false, false));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(20999, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyCommand::RestorePrevious, j.update(21000, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyState::Failed, j.state());
    TEST_ASSERT_EQUAL(ApplyReason::NoIp, j.reason());
}

static void test_success_on_timeout_tick_wins() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 0, dhcp(), false, false);
    j.update(0, obs(false, false));
    TEST_ASSERT_EQUAL(ApplyCommand::PersistCandidate, j.update(20000, obs(false, true)));
}

static void test_static_gateway_checked_then_persisted() {
    ApplyJob j;
    j.start(ApplyKind::Eth, 0, static_gw(true), false, true);
    j.update(0, obs(true, false));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(100, obs(true, false)));
    TEST_ASSERT_EQUAL(ApplyCommand::CheckGateway, j.update(200, obs(true, true)));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(1199, obs(true, true)));
    TEST_ASSERT_EQUAL(ApplyCommand::CheckGateway, j.update(1200, obs(true, true)));
    TEST_ASSERT_EQUAL(ApplyCommand::PersistCandidate, j.update(1300, obs(true, true, true)));
    TEST_ASSERT_EQUAL(ApplyState::Succeeded, j.state());
}

static void test_static_gateway_unreachable_eth_15s() {
    ApplyJob j;
    j.start(ApplyKind::Eth, 0, static_gw(true), false, true);
    j.update(0, obs(true, false));
    TEST_ASSERT_EQUAL(ApplyCommand::CheckGateway, j.update(100, obs(true, true)));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(1099, obs(true, true)));
    TEST_ASSERT_EQUAL(ApplyCommand::CheckGateway, j.update(1100, obs(true, true)));
    j.update(14999, obs(true, true));
    TEST_ASSERT_EQUAL(ApplyState::Testing, j.state());
    TEST_ASSERT_EQUAL(ApplyCommand::RestorePrevious, j.update(15000, obs(true, true)));
    TEST_ASSERT_EQUAL(ApplyReason::GatewayUnreachable, j.reason());
}

static void test_static_without_gateway_success_on_ip() {
    ApplyJob j;
    j.start(ApplyKind::Eth, 0, static_gw(false), false, true);
    j.update(0, obs(true, false));
    TEST_ASSERT_EQUAL(ApplyCommand::PersistCandidate, j.update(100, obs(true, true)));
}

static void test_eth_static_no_gateway_times_out_15s() {
    ApplyJob j;
    j.start(ApplyKind::Eth, 0, static_gw(false), false, true);
    j.update(0, obs(true, false));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(14999, obs(true, false)));
    TEST_ASSERT_EQUAL(ApplyCommand::RestorePrevious, j.update(15000, obs(true, false)));
    TEST_ASSERT_EQUAL(ApplyReason::NoIp, j.reason());
}

static void test_eth_dhcp_timeout_20s() {
    ApplyJob j;
    j.start(ApplyKind::Eth, 0, dhcp(), false, true);
    j.update(0, obs(true, false));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(19999, obs(true, false)));
    TEST_ASSERT_EQUAL(ApplyCommand::RestorePrevious, j.update(20000, obs(true, false)));
}

static void test_eth_link_lost_during_test_fails_link_down() {
    ApplyJob j;
    j.start(ApplyKind::Eth, 0, dhcp(), false, true);
    j.update(0, obs(true, false));
    TEST_ASSERT_EQUAL(ApplyCommand::RestorePrevious, j.update(500, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyState::Failed, j.state());
    TEST_ASSERT_EQUAL(ApplyReason::LinkDown, j.reason());
}

static void test_eth_untested_ignores_link_loss() {
    ApplyJob j;
    j.start(ApplyKind::Eth, 0, dhcp(), true, true);
    j.update(0, obs(true, false));
    TEST_ASSERT_EQUAL(ApplyCommand::PersistCandidate, j.update(10, obs(false, false)));
}

static void test_apply_timeout_across_wrap() {
    ApplyJob j;
    const uint32_t t0 = 0xFFFFF000u;
    j.start(ApplyKind::Wifi, t0, dhcp(), false, false);
    j.update(t0, obs(false, false));
    TEST_ASSERT_EQUAL(ApplyCommand::None, j.update(t0 + 19999u, obs(false, false)));
    TEST_ASSERT_TRUE(t0 + 20000u < t0);
    TEST_ASSERT_EQUAL(ApplyCommand::RestorePrevious, j.update(t0 + 20000u, obs(false, false)));
    TEST_ASSERT_EQUAL(ApplyReason::NoIp, j.reason());
}

static void test_busy_start_keeps_reason_and_new_start_resets() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 0, dhcp(), false, false);
    j.update(0, obs(false, false));
    j.update(1, obs(false, false, false, WifiFailure::AuthFailed));
    TEST_ASSERT_EQUAL(ApplyReason::AuthFailed, j.reason());
    TEST_ASSERT_EQUAL(StartResult::LinkDown, j.start(ApplyKind::Eth, 5, dhcp(), false, false));
    TEST_ASSERT_EQUAL(ApplyReason::AuthFailed, j.reason());
    TEST_ASSERT_EQUAL(ApplyKind::Wifi, j.kind());
    TEST_ASSERT_EQUAL(ApplyState::Failed, j.state());
    TEST_ASSERT_EQUAL(StartResult::Started, j.start(ApplyKind::Eth, 5, dhcp(), false, true));
    TEST_ASSERT_EQUAL(ApplyReason::None, j.reason());
    TEST_ASSERT_EQUAL(ApplyState::Testing, j.state());
}

static void test_new_job_after_finished() {
    ApplyJob j;
    j.start(ApplyKind::Wifi, 0, dhcp(), false, false);
    j.update(0, obs(false, false));
    j.update(1, obs(false, true));
    TEST_ASSERT_EQUAL(ApplyState::Succeeded, j.state());
    TEST_ASSERT_EQUAL(StartResult::Started, j.start(ApplyKind::Wifi, 10, dhcp(), false, false));
    TEST_ASSERT_EQUAL(ApplyCommand::ApplyCandidate, j.update(10, obs(false, false)));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_start_busy_while_testing);
    RUN_TEST(test_eth_link_down_rejected_unless_untested);
    RUN_TEST(test_untested_eth_applies_then_persists);
    RUN_TEST(test_untested_ignored_for_wifi);
    RUN_TEST(test_wifi_dhcp_success);
    RUN_TEST(test_first_update_ignores_observation);
    RUN_TEST(test_wifi_auth_failed_restores);
    RUN_TEST(test_wifi_no_ap_found_restores);
    RUN_TEST(test_wifi_timeout_no_ip);
    RUN_TEST(test_success_on_timeout_tick_wins);
    RUN_TEST(test_static_gateway_checked_then_persisted);
    RUN_TEST(test_static_gateway_unreachable_eth_15s);
    RUN_TEST(test_static_without_gateway_success_on_ip);
    RUN_TEST(test_eth_static_no_gateway_times_out_15s);
    RUN_TEST(test_eth_dhcp_timeout_20s);
    RUN_TEST(test_eth_link_lost_during_test_fails_link_down);
    RUN_TEST(test_eth_untested_ignores_link_loss);
    RUN_TEST(test_apply_timeout_across_wrap);
    RUN_TEST(test_busy_start_keeps_reason_and_new_start_resets);
    RUN_TEST(test_new_job_after_finished);
    return UNITY_END();
}
