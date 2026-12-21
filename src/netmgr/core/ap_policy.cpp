#include "netmgr/core/ap_policy.h"
#include "netmgr/core/clock.h"

namespace netmgr {

ApAction ApPolicy::stop() {
    ap_active_ = false;
    holding_ = false;
    return ApAction::Stop;
}

ApAction ApPolicy::start(bool for_link) {
    ap_active_ = true;
    holding_ = false;
    last_start_was_link_ = for_link;
    return ApAction::Start;
}

void ApPolicy::hold_open(uint32_t now_ms) {
    if (!ap_active_) return;
    holding_ = true;
    hold_since_ms_ = now_ms;
}

ApAction ApPolicy::update(uint32_t now_ms, bool any_ip, bool eth_link_up, bool nothing_to_wait_for) {
    if (!initialized_ || (had_ip_ && !any_ip)) {
        no_ip_since_ms_ = now_ms;  // start (or restart) the countdown
    }
    initialized_ = true;
    const bool link_rose = eth_link_up && !prev_link_up_;
    prev_link_up_ = eth_link_up;
    had_ip_ = any_ip;

    if (link_rose) {
        // Fresh link: stop the AP at once and give DHCP a short, fixed
        // patience; the backoff restarts here.
        link_up_since_ms_ = now_ms;
        link_backoff_ms_ = t_.link_backoff_initial_ms;
        if (ap_active_) {
            return stop();
        }
    }

    if (any_ip) {
        link_backoff_ms_ = t_.link_backoff_initial_ms;
        if (!ap_active_) {
            return ApAction::None;
        }
        if (holding_ && !elapsed(now_ms, hold_since_ms_, t_.linger_ms)) {
            return ApAction::None;
        }
        return stop();
    }

    if (eth_link_up) {
        // Link up but no IP yet: restart the AP once the backoff expires.
        // Each Start doubles the wait (cap), so repeated AP-start failures
        // back off; a fresh link-up resets it above.
        if (!ap_active_ && elapsed(now_ms, link_up_since_ms_, link_backoff_ms_)) {
            link_up_since_ms_ = now_ms;
            link_backoff_ms_ = (link_backoff_ms_ <= t_.link_backoff_max_ms / 2)
                                   ? link_backoff_ms_ * 2
                                   : t_.link_backoff_max_ms;
            return start(true);
        }
        return ApAction::None;
    }

    if (!ap_active_ && (nothing_to_wait_for || elapsed(now_ms, no_ip_since_ms_, t_.open_delay_ms))) {
        return start(false);
    }
    return ApAction::None;
}

void ApPolicy::on_start_failed(uint32_t now_ms) {
    ap_active_ = false;
    holding_ = false;
    if (last_start_was_link_) {
        link_up_since_ms_ = now_ms;  // retry after the (doubled) backoff
    } else {
        no_ip_since_ms_ = now_ms;  // unchanged boot-delay retry
    }
}

}  // namespace netmgr
