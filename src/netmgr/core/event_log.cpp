#include "netmgr/core/event_log.h"

namespace netmgr {

void EventLog::record(uint32_t now_ms, Interface from, Interface to) {
    events_[next_] = SwitchEvent{now_ms, from, to};
    next_ = (next_ + 1) % kCapacity;
    if (size_ < kCapacity) size_++;
}

const SwitchEvent& EventLog::at(size_t i) const {
    if (i >= size_) i = size_ == 0 ? 0 : size_ - 1;
    return events_[(next_ + kCapacity - 1 - i) % kCapacity];
}

}  // namespace netmgr
