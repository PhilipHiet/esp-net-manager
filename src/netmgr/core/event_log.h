#pragma once
#include <cstddef>
#include <cstdint>
#include "netmgr/core/types.h"

namespace netmgr {

struct SwitchEvent {
    uint32_t uptime_ms = 0;
    Interface from = Interface::None;
    Interface to = Interface::None;
};

// Fixed-size ring buffer of interface switches; the caller decides what to record.
class EventLog {
public:
    static constexpr size_t kCapacity = 10;

    void record(uint32_t now_ms, Interface from, Interface to);
    size_t size() const { return size_; }
    // 0 = newest. Out of range clamps to the oldest entry; on an empty log
    // it returns a zeroed event.
    const SwitchEvent& at(size_t i) const;

private:
    SwitchEvent events_[kCapacity];
    size_t next_ = 0;
    size_t size_ = 0;
};

}  // namespace netmgr
