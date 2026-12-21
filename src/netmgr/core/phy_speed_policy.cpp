#include "netmgr/core/phy_speed_policy.h"

namespace netmgr {

PhySpeedAction PhySpeedPolicy::update(bool radio_active, bool eth_has_ip) {
    if (radio_active) {
        if (!forced_10m_) {
            forced_10m_ = true;
            return PhySpeedAction::Force10M;
        }
        return PhySpeedAction::None;
    }

    if (forced_10m_ && eth_has_ip) {
        forced_10m_ = false;
        return PhySpeedAction::RestoreAuto;
    }
    return PhySpeedAction::None;
}

void PhySpeedPolicy::on_action_failed(PhySpeedAction action) {
    if (action == PhySpeedAction::Force10M) {
        forced_10m_ = false;
    } else if (action == PhySpeedAction::RestoreAuto) {
        forced_10m_ = true;
    }
}

}  // namespace netmgr
