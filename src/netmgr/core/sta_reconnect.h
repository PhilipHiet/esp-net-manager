#pragma once
#include <cstdint>

namespace netmgr {

// Decides when the next WiFi STA connect attempt may start. Exponential
// backoff with a wrapping clock; paused while a client sits on the setup AP.
class StaReconnect {
public:
    static constexpr uint32_t kInitialMs = 1000;
    static constexpr uint32_t kMaxMs = 60000;

    bool due(uint32_t now_ms, bool ap_has_clients) const;
    void on_attempt(uint32_t now_ms);
    void on_connected();

private:
    static bool elapsed(uint32_t now, uint32_t since, uint32_t duration) {
        return static_cast<uint32_t>(now - since) >= duration;
    }

    uint32_t next_delay_ms_ = kInitialMs;
    uint32_t wait_ms_ = kInitialMs;
    uint32_t last_attempt_ms_ = 0;
    bool attempted_ = false;
};

}  // namespace netmgr
