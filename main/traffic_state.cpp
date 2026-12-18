#include "traffic_state.hpp"

namespace noise {

void TrafficStateMachine::reset(uint32_t now_ms) {
    state_ = LightState::Green;
    initialized_ = true;
    last_now_ms_ = now_ms;
    time_in_state_ms_ = 0;
    above_yellow_ms_ = 0;
    above_red_ms_ = 0;
    above_fast_red_ms_ = 0;
    below_stepdown_ms_ = 0;
    has_chimed_ = false;
    last_chime_ms_ = 0;
    red_chime_level_ = 0;
}

TrafficUpdateResult TrafficStateMachine::update(float dba,
                                                ThresholdPair thresholds,
                                                bool chime_muted,
                                                uint32_t now_ms) {
    TrafficUpdateResult res{};
    res.state = state_;

    if (!initialized_) {
        initialized_ = true;
        last_now_ms_ = now_ms;
        return res;
    }

    const uint32_t dt_ms = now_ms - last_now_ms_;
    last_now_ms_ = now_ms;

    // Guard against stale jumps if paused (e.g., > 5 s gap)
    const uint32_t clamped_dt = (dt_ms > 5000u) ? 5000u : dt_ms;
    const uint32_t prev_time_in_state_ms = time_in_state_ms_;
    time_in_state_ms_ += clamped_dt;

    const float yellow_th = thresholds.yellow_db;
    const float red_th = thresholds.red_db;
    const float fast_red_th = red_th + kFastRedMarginDb;

    // Update escalation accumulators continuously
    if (dba >= yellow_th) {
        above_yellow_ms_ += clamped_dt;
    } else {
        above_yellow_ms_ = 0;
    }

    if (dba >= red_th) {
        above_red_ms_ += clamped_dt;
    } else {
        above_red_ms_ = 0;
    }

    if (dba >= fast_red_th) {
        above_fast_red_ms_ += clamped_dt;
    } else {
        above_fast_red_ms_ = 0;
    }

    const LightState prev_state = state_;
    const uint32_t post_hold_dt =
        (time_in_state_ms_ > kMinHoldMs)
            ? ((prev_time_in_state_ms >= kMinHoldMs) ? clamped_dt : (time_in_state_ms_ - kMinHoldMs))
            : 0u;

    switch (state_) {
        case LightState::Green: {
            if (above_red_ms_ >= kEscalationMs || above_fast_red_ms_ >= kFastRedEscalationMs) {
                state_ = LightState::Red;
                time_in_state_ms_ = 0;
                above_yellow_ms_ = 0;
                above_red_ms_ = 0;
                above_fast_red_ms_ = 0;
                below_stepdown_ms_ = 0;
            } else if (above_yellow_ms_ >= kEscalationMs) {
                state_ = LightState::Yellow;
                time_in_state_ms_ = 0;
                above_yellow_ms_ = 0;
                below_stepdown_ms_ = 0;
            }
            break;
        }

        case LightState::Yellow: {
            if (above_red_ms_ >= kEscalationMs || above_fast_red_ms_ >= kFastRedEscalationMs) {
                state_ = LightState::Red;
                time_in_state_ms_ = 0;
                above_yellow_ms_ = 0;
                above_red_ms_ = 0;
                above_fast_red_ms_ = 0;
                below_stepdown_ms_ = 0;
            } else if (post_hold_dt > 0u) {
                if (dba < (yellow_th - kHysteresisDb)) {
                    below_stepdown_ms_ += post_hold_dt;
                    if (below_stepdown_ms_ >= kStepDownMs) {
                        state_ = LightState::Green;
                        time_in_state_ms_ = 0;
                        above_yellow_ms_ = 0;
                        above_red_ms_ = 0;
                        above_fast_red_ms_ = 0;
                        below_stepdown_ms_ = 0;
                    }
                } else {
                    below_stepdown_ms_ = 0;
                }
            } else {
                below_stepdown_ms_ = 0;
            }
            break;
        }

        case LightState::Red: {
            if (post_hold_dt > 0u) {
                if (dba < (red_th - kHysteresisDb)) {
                    below_stepdown_ms_ += post_hold_dt;
                    if (below_stepdown_ms_ >= kStepDownMs) {
                        state_ = LightState::Yellow;
                        time_in_state_ms_ = 0;
                        above_yellow_ms_ = 0;
                        above_red_ms_ = 0;
                        above_fast_red_ms_ = 0;
                        below_stepdown_ms_ = 0;
                    }
                } else {
                    below_stepdown_ms_ = 0;
                }
            } else {
                below_stepdown_ms_ = 0;
            }
            break;
        }
    }

    res.state = state_;
    res.state_changed = (state_ != prev_state);
    res.entered_red = (state_ == LightState::Red && prev_state != LightState::Red);

    if (state_ != LightState::Red) {
        red_chime_level_ = 0;
    } else if (!chime_muted) {
        if (!has_chimed_ || (now_ms - last_chime_ms_) >= kRedRepeatChimeMs) {
            res.should_chime = true;
            res.chime_level = red_chime_level_;
            has_chimed_ = true;
            last_chime_ms_ = now_ms;
            if (red_chime_level_ < kMaxChimeLevel) {
                ++red_chime_level_;
            }
        }
    }

    return res;
}

}  // namespace noise
