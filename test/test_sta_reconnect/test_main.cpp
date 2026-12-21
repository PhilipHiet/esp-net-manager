#include <unity.h>
#include <cstdint>
#include "netmgr/core/sta_reconnect.h"

using namespace netmgr;

void setUp() {}
void tearDown() {}

static void test_first_attempt_due_immediately() {
    StaReconnect r;
    TEST_ASSERT_TRUE(r.due(0, false));
    TEST_ASSERT_TRUE(r.due(12345, false));
}

static void test_backoff_doubles_to_cap() {
    StaReconnect r;
    const uint32_t expected[] = {1000, 2000, 4000, 8000, 16000, 32000, 60000, 60000, 60000};
    uint32_t t = 500;
    for (uint32_t delay : expected) {
        TEST_ASSERT_TRUE(r.due(t, false));
        r.on_attempt(t);
        TEST_ASSERT_FALSE(r.due(t + delay - 1, false));
        TEST_ASSERT_TRUE(r.due(t + delay, false));
        t += delay;
    }
}

static void test_paused_while_ap_has_clients() {
    StaReconnect r;
    r.on_attempt(0);
    TEST_ASSERT_FALSE(r.due(StaReconnect::kInitialMs, true));
    TEST_ASSERT_FALSE(r.due(10 * StaReconnect::kMaxMs, true));
    TEST_ASSERT_TRUE(r.due(StaReconnect::kInitialMs, false));
    StaReconnect fresh;
    TEST_ASSERT_FALSE(fresh.due(0, true));
}

static void test_connected_resets() {
    StaReconnect r;
    r.on_attempt(0);
    r.on_attempt(1000);
    r.on_attempt(3000);
    TEST_ASSERT_FALSE(r.due(3000 + 4000 - 1, false));
    r.on_connected();
    TEST_ASSERT_TRUE(r.due(3001, false));
    r.on_attempt(3001);
    TEST_ASSERT_FALSE(r.due(3001 + StaReconnect::kInitialMs - 1, false));
    TEST_ASSERT_TRUE(r.due(3001 + StaReconnect::kInitialMs, false));
}

static void test_backoff_wraparound() {
    StaReconnect r;
    const uint32_t t = 0xFFFFFF00u;
    TEST_ASSERT_TRUE(static_cast<uint32_t>(t + 1000u) < t);
    r.on_attempt(t);
    TEST_ASSERT_FALSE(r.due(t + 999, false));
    TEST_ASSERT_TRUE(r.due(t + 1000, false));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_first_attempt_due_immediately);
    RUN_TEST(test_backoff_doubles_to_cap);
    RUN_TEST(test_paused_while_ap_has_clients);
    RUN_TEST(test_connected_resets);
    RUN_TEST(test_backoff_wraparound);
    return UNITY_END();
}
