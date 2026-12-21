#include "netmgr/core/apply_job.h"

namespace netmgr {

StartResult ApplyJob::start(ApplyKind kind, uint32_t now_ms, const IpSettings& candidate,
                            bool untested, bool link_up) {
    if (state_ == ApplyState::Testing) return StartResult::Busy;
    const bool skip_test = untested && kind == ApplyKind::Eth;
    if (kind == ApplyKind::Eth && !skip_test && !link_up) return StartResult::LinkDown;

    kind_ = kind;
    untested_ = skip_test;
    static_ip_ = candidate.mode == IpMode::Static;
    needs_gateway_ = static_ip_ && !candidate.gateway.is_zero();
    applied_ = false;
    saw_ip_ = false;
    checked_ = false;
    started_ms_ = now_ms;
    last_check_ms_ = 0;
    reason_ = ApplyReason::None;
    state_ = ApplyState::Testing;
    return StartResult::Started;
}

uint32_t ApplyJob::timeout_ms() const {
    if (kind_ == ApplyKind::Wifi) return timings_.wifi_timeout_ms;
    return static_ip_ ? timings_.eth_gateway_timeout_ms : timings_.eth_dhcp_timeout_ms;
}

ApplyCommand ApplyJob::fail(ApplyReason r) {
    reason_ = r;
    state_ = ApplyState::Failed;
    return ApplyCommand::RestorePrevious;
}

ApplyCommand ApplyJob::update(uint32_t now_ms, const ApplyObservation& obs) {
    if (state_ != ApplyState::Testing) return ApplyCommand::None;
    if (!applied_) {
        applied_ = true;
        return ApplyCommand::ApplyCandidate;
    }
    if (untested_) {
        state_ = ApplyState::Succeeded;
        return ApplyCommand::PersistCandidate;
    }

    if (kind_ == ApplyKind::Eth && !obs.link_up) return fail(ApplyReason::LinkDown);
    if (kind_ == ApplyKind::Wifi && obs.wifi_failure != WifiFailure::None) {
        return fail(obs.wifi_failure == WifiFailure::AuthFailed ? ApplyReason::AuthFailed
                                                                : ApplyReason::NoApFound);
    }

    if (obs.has_ip) saw_ip_ = true;
    if (obs.has_ip && (!needs_gateway_ || obs.gateway_reachable)) {
        state_ = ApplyState::Succeeded;
        return ApplyCommand::PersistCandidate;
    }

    if (elapsed(now_ms, started_ms_, timeout_ms())) {
        return fail(saw_ip_ ? ApplyReason::GatewayUnreachable : ApplyReason::NoIp);
    }

    if (obs.has_ip && needs_gateway_ &&
        (!checked_ || elapsed(now_ms, last_check_ms_, timings_.gateway_check_interval_ms))) {
        checked_ = true;
        last_check_ms_ = now_ms;
        return ApplyCommand::CheckGateway;
    }
    return ApplyCommand::None;
}

}  // namespace netmgr
