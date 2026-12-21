#pragma once
#include <cstdint>
#include "netmgr/core/clock.h"
#include "netmgr/core/types.h"

namespace netmgr {

struct FailoverTimings {
    uint32_t eth_to_wifi_ms = 30000;
    uint32_t boot_wifi_delay_ms = 30000;
    uint32_t return_holdoff_ms = 10000;
    uint32_t return_holdoff_max_ms = 600000;
    uint32_t settle_ms = 60000;
    uint32_t flap_window_ms = 300000;
    uint32_t stable_reset_ms = 1800000;
};

struct FailoverInput {
    uint32_t now_ms = 0;
    bool eth_present = false;
    bool eth_has_ip = false;  // Ethernet "has IP" = link up AND IPv4 address assigned
    bool wifi_configured = false;
    bool wifi_has_ip = false;
};

// Ethernet wins, WiFi STA is the fallback. Pure logic with a wrapping clock.
// Return hold-off doubles on each flap: Ethernet lost again within
// flap_window_ms of a return, or still without IP when a settle window that
// followed such a return ends.
class FailoverPolicy {
public:
    explicit FailoverPolicy(const FailoverTimings& t = {})
        : t_(t), holdoff_ms_(t.return_holdoff_ms) {}

    // Returns true while WiFi STA should run. Timers start at the first call.
    bool update(const FailoverInput& in);
    // Eth whenever Ethernet has an IP, unless STA is wanted and WiFi has one.
    Interface active() const { return active_; }

    // Call after ANY PHY speed change (Force10M or RestoreAuto). Starts the
    // settle window: Ethernet IP loss inside it is never a flap. The window
    // ends early when Ethernet gets an IP again.
    void on_phy_reconfigured(uint32_t now_ms);
    // Manager must not call ApPolicy::update while settling() unless the AP
    // is active.
    bool settling(uint32_t now_ms) const {
        return settling_ && !elapsed(now_ms, settle_since_ms_, t_.settle_ms);
    }
    uint32_t current_return_holdoff_ms() const { return holdoff_ms_; }

private:
    void count_flap();
    void track_eth_edges(const FailoverInput& in);
    bool expire_settle(const FailoverInput& in);
    void update_active(const FailoverInput& in);

    FailoverTimings t_;
    uint32_t holdoff_ms_;
    uint32_t eth_ip_since_ms_ = 0;
    uint32_t no_ip_since_ms_ = 0;
    uint32_t last_return_ms_ = 0;
    uint32_t settle_since_ms_ = 0;
    bool initialized_ = false;
    bool prev_eth_ip_ = false;
    bool eth_seen_ip_ = false;
    bool loss_flap_counted_ = false;
    bool returned_recently_ = false;
    bool settling_ = false;
    bool settle_after_return_ = false;
    bool sta_wanted_ = false;
    Interface active_ = Interface::None;
};

}  // namespace netmgr
