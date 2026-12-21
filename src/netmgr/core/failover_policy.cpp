#include "netmgr/core/failover_policy.h"

namespace netmgr {

void FailoverPolicy::count_flap() {
    uint64_t doubled = static_cast<uint64_t>(holdoff_ms_) * 2;
    holdoff_ms_ = doubled > t_.return_holdoff_max_ms ? t_.return_holdoff_max_ms
                                                     : static_cast<uint32_t>(doubled);
    loss_flap_counted_ = true;
}

void FailoverPolicy::on_phy_reconfigured(uint32_t now_ms) {
    settling_ = true;
    settle_since_ms_ = now_ms;
    settle_after_return_ =
        returned_recently_ && !elapsed(now_ms, last_return_ms_, t_.flap_window_ms);
}

void FailoverPolicy::track_eth_edges(const FailoverInput& in) {
    if (in.eth_has_ip && !prev_eth_ip_) {
        eth_ip_since_ms_ = in.now_ms;
        eth_seen_ip_ = true;
        loss_flap_counted_ = false;
        settling_ = false;
    } else if (!in.eth_has_ip && prev_eth_ip_) {
        no_ip_since_ms_ = in.now_ms;
        if (!settling(in.now_ms) && !sta_wanted_ && returned_recently_) count_flap();
    }
    prev_eth_ip_ = in.eth_has_ip;
}

bool FailoverPolicy::expire_settle(const FailoverInput& in) {
    if (!settling_ || settling(in.now_ms)) return false;
    settling_ = false;
    return !in.eth_has_ip;
}

bool FailoverPolicy::update(const FailoverInput& in) {
    if (!initialized_) {
        initialized_ = true;
        no_ip_since_ms_ = in.now_ms;
        eth_ip_since_ms_ = in.now_ms;
        prev_eth_ip_ = in.eth_has_ip;
        eth_seen_ip_ = in.eth_has_ip;
    }
    if (returned_recently_ && elapsed(in.now_ms, last_return_ms_, t_.flap_window_ms)) {
        returned_recently_ = false;
    }

    if (in.eth_present) track_eth_edges(in);
    const bool settle_failed = expire_settle(in);

    if (!in.eth_present || !in.wifi_configured) {
        sta_wanted_ = !in.eth_present && in.wifi_configured;
        update_active(in);
        return sta_wanted_;
    }

    if (settle_failed && !sta_wanted_) {
        sta_wanted_ = true;
        if (settle_after_return_ && !loss_flap_counted_) count_flap();
    }

    if (in.eth_has_ip && elapsed(in.now_ms, eth_ip_since_ms_, t_.stable_reset_ms)) {
        holdoff_ms_ = t_.return_holdoff_ms;
    }

    if (sta_wanted_) {
        if (in.eth_has_ip && elapsed(in.now_ms, eth_ip_since_ms_, holdoff_ms_)) {
            sta_wanted_ = false;
            returned_recently_ = true;
            last_return_ms_ = in.now_ms;
        }
    } else if (!in.eth_has_ip && !settling_) {
        uint32_t wait = eth_seen_ip_ ? t_.eth_to_wifi_ms : t_.boot_wifi_delay_ms;
        if (elapsed(in.now_ms, no_ip_since_ms_, wait)) sta_wanted_ = true;
    }

    update_active(in);
    return sta_wanted_;
}

void FailoverPolicy::update_active(const FailoverInput& in) {
    const bool wifi_side = sta_wanted_ || !in.eth_present;
    if (wifi_side && in.wifi_has_ip) {
        active_ = Interface::Wifi;
    } else if (in.eth_present && in.eth_has_ip) {
        active_ = Interface::Eth;
    } else {
        active_ = Interface::None;
    }
}

}  // namespace netmgr
