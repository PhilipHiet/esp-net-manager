#include "netmgr/core/sta_reconnect.h"

namespace netmgr {

bool StaReconnect::due(uint32_t now_ms, bool ap_has_clients) const {
    if (ap_has_clients) return false;
    if (!attempted_) return true;
    return elapsed(now_ms, last_attempt_ms_, wait_ms_);
}

void StaReconnect::on_attempt(uint32_t now_ms) {
    attempted_ = true;
    last_attempt_ms_ = now_ms;
    wait_ms_ = next_delay_ms_;
    uint64_t doubled = static_cast<uint64_t>(next_delay_ms_) * 2;
    next_delay_ms_ = doubled > kMaxMs ? kMaxMs : static_cast<uint32_t>(doubled);
}

void StaReconnect::on_connected() {
    attempted_ = false;
    next_delay_ms_ = kInitialMs;
}

}  // namespace netmgr
