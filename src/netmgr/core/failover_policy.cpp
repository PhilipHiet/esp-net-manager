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
}

void FailoverPolicy::track_eth_edges(const FailoverInput& in) {
    if (in.eth_has_ip && !prev_eth_ip_) {
        eth_ip_since_ms_ = in.now_ms;
        eth_seen_ip_ = true;
        loss_flap_counted_ = false;
    } else if (!in.eth_has_ip && prev_eth_ip_) {
        no_ip_since_ms_ = in.now_ms;
        bool in_settle = settling_ && !elapsed(in.now_ms, settle_since_ms_, t_.settle_ms);
        if (!in_settle && !sta_wanted_ && has_returned_ &&
            !elapsed(in.now_ms, last_return_ms_, t_.flap_window_ms)) {
            count_flap();
        }
    }
    prev_eth_ip_ = in.eth_has_ip;
}

bool FailoverPolicy::update(const FailoverInput& in) {
    if (!initialized_) {
        initialized_ = true;
        no_ip_since_ms_ = in.now_ms;
        eth_ip_since_ms_ = in.now_ms;
        prev_eth_ip_ = in.eth_has_ip;
        eth_seen_ip_ = in.eth_has_ip;
    }

    if (!in.eth_present) {
        sta_wanted_ = in.wifi_configured;
        update_active(in);
        return sta_wanted_;
    }

    track_eth_edges(in);

    if (!in.wifi_configured) {
        sta_wanted_ = false;
        update_active(in);
        return false;
    }

    if (settling_ && elapsed(in.now_ms, settle_since_ms_, t_.settle_ms)) {
        settling_ = false;
        if (!in.eth_has_ip && !sta_wanted_) {
            sta_wanted_ = true;
            if (!loss_flap_counted_) count_flap();
        }
    }

    if (in.eth_has_ip && elapsed(in.now_ms, eth_ip_since_ms_, t_.stable_reset_ms)) {
        holdoff_ms_ = t_.return_holdoff_ms;
    }

    if (sta_wanted_) {
        if (in.eth_has_ip && elapsed(in.now_ms, eth_ip_since_ms_, holdoff_ms_)) {
            sta_wanted_ = false;
            has_returned_ = true;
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
    bool wifi_side = sta_wanted_ || !in.eth_present;
    if (wifi_side) {
        active_ = in.wifi_has_ip ? Interface::Wifi : Interface::None;
    } else {
        active_ = in.eth_has_ip ? Interface::Eth : Interface::None;
    }
}

}  // namespace netmgr
