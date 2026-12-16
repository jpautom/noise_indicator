#pragma once

#include <cstdint>

#include "config_store.hpp"
#include "traffic_state.hpp"

namespace noise {

struct PowerStatus {
    int32_t battery_pct = -1;     // 0..100, or -1 if unavailable
    bool is_charging = false;
    bool on_usb = false;
    bool low_battery = false;     // < 15% and not charging / on USB
    bool countdown_active = false;
    uint8_t countdown_sec = 0;    // 5..1 during quiet auto-off countdown
    bool should_power_off = false;
    uint8_t applied_brightness = 128;
};

// Pure helper: computes target LCD backlight level (0..255) for state, power source, and red pulse (0..1).
uint8_t computeAdaptiveBrightness(LightState state,
                                  bool in_settings,
                                  bool on_usb,
                                  float red_pulse_01);

class PowerMgr {
public:
    static constexpr uint32_t kBatteryPollIntervalMs = 5000;
    static constexpr uint32_t kAutoOffCountdownMs = 5000;
    static constexpr int32_t kLowBatteryThresholdPct = 15;
    static constexpr int16_t kUsbVbusThresholdMv = 4200;

    void init(uint32_t now_ms);

    // Call whenever user touches/presses a button, settings is open, or noise enters Yellow/Red.
    void notifyActivity(uint32_t now_ms);

    // Updates battery telemetry (every 5 s), adaptive backlight, and quiet auto-off state.
    PowerStatus update(LightState state,
                       bool in_settings,
                       AutoOffOption auto_off,
                       float red_pulse_01,
                       uint32_t now_ms);

    // Executes clean shutdown via M5.Power.powerOff().
    void executePowerOff();

    const PowerStatus& status() const { return status_; }

private:
    void pollHardwareBattery();
    void applyHardwareBrightness(uint8_t level);

    PowerStatus status_{};
    uint32_t last_battery_poll_ms_ = 0;
    bool has_polled_battery_ = false;
    uint32_t last_activity_ms_ = 0;
    int last_set_brightness_ = -1;
};

}  // namespace noise
