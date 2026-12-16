#pragma once

#include <cstdint>

#include "config_store.hpp"

namespace noise {

enum class LightState : uint8_t {
    Green = 0,
    Yellow = 1,
    Red = 2,
};

struct TrafficUpdateResult {
    LightState state = LightState::Green;
    bool state_changed = false;
    bool entered_red = false;
    bool should_chime = false;
};

// Balanced anti-flicker traffic light state machine.
// - Ignores brief spikes (< 0.6 s)
// - Escalates after 1.2 s sustained noise (or 0.6 s if >= red_th + 8 dB)
// - Holds Yellow/Red for at least 2.5 s before stepping down
// - Requires 1.5 s below (threshold - 3 dB) to step down
// - Plays warning chime on Red entry and repeats every 10 s while Red (unless muted)
class TrafficStateMachine {
public:
    static constexpr uint32_t kEscalationMs = 1200;
    static constexpr uint32_t kFastRedEscalationMs = 600;
    static constexpr float kFastRedMarginDb = 8.0f;
    static constexpr uint32_t kMinHoldMs = 2500;
    static constexpr uint32_t kStepDownMs = 1500;
    static constexpr float kHysteresisDb = 3.0f;
    static constexpr uint32_t kRedRepeatChimeMs = 10000;
    static constexpr uint32_t kChimeCooldownMs = kRedRepeatChimeMs;

    void reset(uint32_t now_ms = 0);

    TrafficUpdateResult update(float dba,
                               ThresholdPair thresholds,
                               bool chime_muted,
                               uint32_t now_ms);

    LightState state() const { return state_; }
    uint32_t timeInStateMs() const { return time_in_state_ms_; }

private:
    LightState state_ = LightState::Green;
    bool initialized_ = false;
    uint32_t last_now_ms_ = 0;
    uint32_t time_in_state_ms_ = 0;

    uint32_t above_yellow_ms_ = 0;
    uint32_t above_red_ms_ = 0;
    uint32_t above_fast_red_ms_ = 0;
    uint32_t below_stepdown_ms_ = 0;

    bool has_chimed_ = false;
    uint32_t last_chime_ms_ = 0;
};

}  // namespace noise
