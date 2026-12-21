#pragma once
#include <cstdint>

namespace netmgr {

enum class PhySpeedAction : uint8_t { None, Force10M, RestoreAuto };

// Decides when the Ethernet PHY must be pinned to the 10 Mbit/s workaround
// because the radio is active, and when it can return to auto-negotiation.
//
// The caller applies each returned action and reports failures with
// on_action_failed(), so a failed driver reconfiguration is retried. While the
// radio is off the link stays at 10M until an address is back: renegotiating
// during DHCP would interrupt the very acquisition that makes the link usable.
//
// While an Ethernet apply job is Testing, the Manager does not call update().
// Actions are edge-triggered and fire afterwards, so a RestoreAuto link
// bounce cannot fail the job with LinkDown.
class PhySpeedPolicy {
public:
    // Ethernet "has IP" = link up AND IPv4 address assigned.
    PhySpeedAction update(bool radio_active, bool eth_has_ip);
    void on_action_failed(PhySpeedAction action);

private:
    bool forced_10m_ = false;
};

}  // namespace netmgr
