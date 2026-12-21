#pragma once
#include <cstdint>
#include "netmgr/core/clock.h"
#include "netmgr/core/types.h"

namespace netmgr {

enum class ApplyKind : uint8_t { Wifi, Eth };
enum class ApplyState : uint8_t { Idle, Testing, Succeeded, Failed };
enum class ApplyReason : uint8_t { None, AuthFailed, NoApFound, NoIp, GatewayUnreachable, LinkDown };
enum class StartResult : uint8_t { Started, Busy, LinkDown };
enum class WifiFailure : uint8_t { None, AuthFailed, NoApFound };
enum class ApplyCommand : uint8_t { None, ApplyCandidate, CheckGateway, PersistCandidate, RestorePrevious };

struct ApplyTimings {
    uint32_t wifi_timeout_ms = 20000;
    uint32_t eth_dhcp_timeout_ms = 20000;
    uint32_t eth_gateway_timeout_ms = 15000;
    uint32_t gateway_check_interval_ms = 1000;
};

// has_ip, gateway_reachable and wifi_failure must reflect only events seen
// AFTER the ApplyCandidate command was executed: the Manager clears its
// cached flags when it executes ApplyCandidate. A disconnect caused by
// tearing down the old link (e.g. ASSOC_LEAVE) must not map to wifi_failure.
struct ApplyObservation {
    bool link_up = false;
    bool has_ip = false;
    bool gateway_reachable = false;
    WifiFailure wifi_failure = WifiFailure::None;
};

// Test-then-save job. Holds no settings: the caller executes the returned
// commands and feeds observations back.
class ApplyJob {
public:
    explicit ApplyJob(const ApplyTimings& t = {}) : timings_(t) {}

    StartResult start(ApplyKind kind, uint32_t now_ms, const IpSettings& candidate,
                      bool untested, bool link_up);
    ApplyCommand update(uint32_t now_ms, const ApplyObservation& obs);

    ApplyState state() const { return state_; }
    ApplyReason reason() const { return reason_; }
    ApplyKind kind() const { return kind_; }

private:
    uint32_t timeout_ms() const;
    ApplyCommand fail(ApplyReason r);

    ApplyTimings timings_;
    ApplyState state_ = ApplyState::Idle;
    ApplyReason reason_ = ApplyReason::None;
    ApplyKind kind_ = ApplyKind::Wifi;
    bool untested_ = false;
    bool static_ip_ = false;
    bool needs_gateway_ = false;
    bool applied_ = false;
    bool saw_ip_ = false;
    bool checked_ = false;
    uint32_t started_ms_ = 0;
    uint32_t last_check_ms_ = 0;
};

}  // namespace netmgr
