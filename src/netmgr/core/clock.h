#pragma once
#include <cstdint>

namespace netmgr {

// Wrap-safe: true once `duration` ms have passed since `since`.
constexpr inline bool elapsed(uint32_t now, uint32_t since, uint32_t duration) {
    return static_cast<uint32_t>(now - since) >= duration;
}

}  // namespace netmgr
