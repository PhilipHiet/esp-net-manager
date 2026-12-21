#pragma once
#include <cstdint>

namespace netmgr {

enum class ApAction : uint8_t { None, Start, Stop };

struct ApTimings {
    uint32_t open_delay_ms = 60000;
    uint32_t link_backoff_initial_ms = 15000;
    uint32_t link_backoff_max_ms = 4u * 3600u * 1000u;
    uint32_t linger_ms = 60000;
};

// Decides when to start/stop the setup access point.
// Pure logic: the caller passes a monotonic millisecond clock (may wrap).
// Link-aware: a rising Ethernet link always stops the AP (its clock output
// disturbs the PHY per errata) and restarts it if no IP follows within a
// backoff wait (doubling, capped). A fresh link-up resets the backoff.
class ApPolicy {
public:
    explicit ApPolicy(const ApTimings& t = {}) : t_(t), link_backoff_ms_(t.link_backoff_initial_ms) {}

    // any_ip: Ethernet or WiFi STA holds an IP. Ethernet "has IP" = link up
    // AND IPv4 address assigned.
    // nothing_to_wait_for: no Ethernet hardware and no stored WiFi -> open at once.
    ApAction update(uint32_t now_ms, bool any_ip, bool eth_link_up, bool nothing_to_wait_for);

    // Keeps an active AP open: no Stop caused by any_ip for linger_ms.
    // No-op while the AP is inactive. For a WiFi apply job started while the
    // AP is active, the Manager calls this at job start and again on success
    // (the STA IP reaches any_ip before the job succeeds).
    void hold_open(uint32_t now_ms);

    // Call after a Start action that could not be carried out.
    void on_start_failed(uint32_t now_ms);

    bool active() const { return ap_active_; }

private:
    ApAction start(bool for_link);
    ApAction stop();

    ApTimings t_;
    uint32_t no_ip_since_ms_ = 0;
    uint32_t link_up_since_ms_ = 0;
    uint32_t link_backoff_ms_;
    uint32_t hold_since_ms_ = 0;
    bool initialized_ = false;
    bool had_ip_ = false;
    bool prev_link_up_ = false;
    bool last_start_was_link_ = false;
    bool ap_active_ = false;
    bool holding_ = false;
};

}  // namespace netmgr
