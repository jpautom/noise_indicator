#include "power_mgr.hpp"

#include <algorithm>
#include <cmath>

#ifdef ESP_PLATFORM
#include <M5Unified.h>
#include "esp_log.h"
#endif

namespace noise {

namespace {
#ifdef ESP_PLATFORM
constexpr const char* kTag = "power_mgr";
#endif
}  // namespace

uint8_t computeAdaptiveBrightness(LightState state,
                                  bool in_settings,
                                  bool on_usb,
                                  float red_pulse_01) {
    const float p = std::max(0.0f, std::min(red_pulse_01, 1.0f));
    if (in_settings) {
        return on_usb ? 204 : 166;  // ~80% on USB-C, ~65% on battery
    }
    switch (state) {
        case LightState::Green:
            return on_usb ? 96 : 64;    // Very low backlight (2.70 V on battery for AXP192 & AXP2101 — safely above LED cutoff)
        case LightState::Yellow:
            return on_usb ? 230 : 192;  // ~90% on USB-C, ~75% on battery
        case LightState::Red: {
            const float lo = on_usb ? 191.0f : 178.0f;  // 75% on USB-C, 70% on battery
            const float hi = 255.0f;                    // 100% peak
            return static_cast<uint8_t>(std::lround(lo + p * (hi - lo)));
        }
    }
    return 128;
}

void PowerMgr::init(uint32_t now_ms) {
    last_activity_ms_ = now_ms;
    last_battery_poll_ms_ = now_ms;
    has_polled_battery_ = false;
    last_set_brightness_ = -1;
    pollHardwareBattery();
    has_polled_battery_ = true;
}

void PowerMgr::notifyActivity(uint32_t now_ms) {
    last_activity_ms_ = now_ms;
    status_.countdown_active = false;
    status_.countdown_sec = 0;
    status_.should_power_off = false;
}

PowerStatus PowerMgr::update(LightState state,
                             bool in_settings,
                             AutoOffOption auto_off,
                             float red_pulse_01,
                             uint32_t now_ms) {
    // 1. Poll battery telemetry every 5 s
    if (!has_polled_battery_ || (now_ms - last_battery_poll_ms_) >= kBatteryPollIntervalMs) {
        pollHardwareBattery();
        last_battery_poll_ms_ = now_ms;
        has_polled_battery_ = true;
    }

    // 2. Activity tracking: Yellow/Red or open Settings menu resets quiet auto-off timer
    if (state != LightState::Green || in_settings) {
        notifyActivity(now_ms);
    }

    // 3. Auto-power-off evaluation
    const uint32_t timeout_ms = autoOffDurationMs(auto_off);
    if (timeout_ms == 0) {
        status_.countdown_active = false;
        status_.countdown_sec = 0;
        status_.should_power_off = false;
    } else {
        const uint32_t quiet_ms = now_ms - last_activity_ms_;
        if (quiet_ms >= timeout_ms) {
            const uint32_t over_ms = quiet_ms - timeout_ms;
            if (over_ms >= kAutoOffCountdownMs) {
                status_.countdown_active = true;
                status_.countdown_sec = 0;
                status_.should_power_off = true;
            } else {
                const uint32_t rem_ms = kAutoOffCountdownMs - over_ms;
                status_.countdown_active = true;
                status_.countdown_sec = static_cast<uint8_t>((rem_ms + 999u) / 1000u);
                status_.should_power_off = false;
            }
        } else {
            status_.countdown_active = false;
            status_.countdown_sec = 0;
            status_.should_power_off = false;
        }
    }

    // 4. Adaptive backlight (boost briefly during countdown so warning is clearly visible)
    const bool bright_overlay = in_settings || status_.countdown_active;
    const uint8_t target_brightness =
        computeAdaptiveBrightness(state, bright_overlay, status_.on_usb, red_pulse_01);
    status_.applied_brightness = target_brightness;
    applyHardwareBrightness(target_brightness);

    return status_;
}

void PowerMgr::pollHardwareBattery() {
#ifdef ESP_PLATFORM
    int32_t pct = M5.Power.getBatteryLevel();
    if (pct > 100) {
        pct = 100;
    }
    // Compatible with both M5Unified 0.2.x (is_charging_t::is_charging == 1) and 0.3.x (bool true == 1)
    const bool charging = (static_cast<int>(M5.Power.isCharging()) == 1);
    const int16_t vbus_mv = M5.Power.getVBUSVoltage();
    const bool usb_present = charging || (vbus_mv >= kUsbVbusThresholdMv);

    status_.battery_pct = pct;
    status_.is_charging = charging;
    status_.on_usb = usb_present;
    status_.low_battery = (pct >= 0 && pct < kLowBatteryThresholdPct && !charging && !usb_present);
#endif
}

void PowerMgr::applyHardwareBrightness(uint8_t level) {
#ifdef ESP_PLATFORM
    if (last_set_brightness_ != static_cast<int>(level)) {
        M5.Display.setBrightness(level);
        last_set_brightness_ = static_cast<int>(level);
    }
#else
    last_set_brightness_ = static_cast<int>(level);
#endif
}

void PowerMgr::executePowerOff() {
#ifdef ESP_PLATFORM
    ESP_LOGI(kTag, "Executing auto-power-off via M5.Power.powerOff()");
    M5.Display.setBrightness(0);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Power.powerOff();
#endif
}

}  // namespace noise
