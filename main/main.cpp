#include <M5Unified.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cmath>
#include <cstdint>

#include "audio_meter.hpp"
#include "config_store.hpp"
#include "noise_history.hpp"
#include "power_mgr.hpp"
#include "traffic_state.hpp"
#include "ui_renderer.hpp"

namespace {

constexpr const char* kTag = "noise_main";
constexpr uint32_t kLoopPeriodMs = 50;          // ~20 Hz main UI & control loop
constexpr uint32_t kBtnBLockHoldMs = 1500;      // Hold Btn B 1.5 s to lock/unlock controls
constexpr uint32_t kToastDurationMs = 1400;     // Toast visibility duration
constexpr float kRedPulseFreqHz = 1.2f;         // Gentle 1.2 Hz visual pulse in Red zone
constexpr float kTwoPi = 6.28318530718f;

uint32_t monotonicMs() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000LL);
}

}  // namespace

extern "C" void app_main(void) {
    // 1. Initialize M5Stack Core2 hardware via M5Unified (v1.0 / v1.1 / v1.3 auto-detected)
    auto m5_cfg = M5.config();
    m5_cfg.internal_imu = false;  // Not used — saves power
    m5_cfg.internal_rtc = false;  // Not used — saves power
    m5_cfg.internal_mic = true;
    m5_cfg.internal_spk = true;
    m5_cfg.led_brightness = 0;    // Keep power LED off to save battery
    M5.begin(m5_cfg);

    // Configure Btn B hold threshold for 1.5 s control lock/unlock
    M5.BtnB.setHoldThresh(kBtnBLockHoldMs);

    ESP_LOGI(kTag, "M5Stack Core2 Noise Traffic Light %s starting...", noise::kAppVersion);

    // 2. Load persisted settings from NVS
    // Keep large subsystems (AudioMeter 3.2 KB DMA buffers, NoiseHistory 1.2 KB ring buffer,
    // UiRenderer canvas) in static storage rather than on app_main()'s FreeRTOS task stack.
    static noise::ConfigStore config_store;
    config_store.init();

    noise::AppConfig app_cfg;
    config_store.load(app_cfg);

    // 3. Initialize UI renderer, power manager, state machine, history, and audio task
    static noise::UiRenderer ui;
    if (!ui.init()) {
        ESP_LOGE(kTag, "UI initialization failed");
    }

    const uint32_t boot_ms = monotonicMs();

    static noise::PowerMgr power_mgr;
    power_mgr.init(boot_ms);

    static noise::TrafficStateMachine traffic_sm;
    traffic_sm.reset(boot_ms);

    static noise::NoiseHistory noise_history;
    noise_history.reset(boot_ms);

    static noise::AudioMeter audio_meter;
    audio_meter.setCalibrationOffsetDb(static_cast<float>(app_cfg.calibration_offset_db));
    if (!audio_meter.start()) {
        ESP_LOGE(kTag, "AudioMeter failed to start");
    }

    bool controls_locked = false;
    bool in_settings = false;
    const char* toast_text = nullptr;
    bool toast_is_locked = false;
    uint32_t toast_until_ms = 0;

    auto showToast = [&](const char* msg, bool locked_style, uint32_t now_ms) {
        toast_text = msg;
        toast_is_locked = locked_style;
        toast_until_ms = now_ms + kToastDurationMs;
    };

    // Force initial draw
    bool force_redraw = true;

    // 4. Main UI & control loop (~20 Hz on Core 0)
    while (true) {
        const uint32_t loop_start_ms = monotonicMs();

        M5.update();

        // Read touch & hardware/capacitive buttons
        const auto touch = M5.Touch.getDetail();
        const bool screen_tapped = touch.wasClicked() && touch.y >= 0 && touch.y < noise::UiRenderer::kScreenH;
        const bool btn_a_clicked = M5.BtnA.wasClicked();
        const bool btn_b_hold = M5.BtnB.wasHold();
        const bool btn_b_clicked = M5.BtnB.wasClicked();
        const bool btn_c_clicked = M5.BtnC.wasClicked();
        const bool any_input = screen_tapped || btn_a_clicked || btn_b_hold || btn_b_clicked || btn_c_clicked;

        // If auto-power-off countdown is active, any input cancels it immediately
        if (power_mgr.status().countdown_active && any_input) {
            power_mgr.notifyActivity(loop_start_ms);
            force_redraw = true;
        } else {
            if (any_input) {
                power_mgr.notifyActivity(loop_start_ms);
            }

            // Btn B hold (1.5 s) ALWAYS toggles lock/unlock
            if (btn_b_hold) {
                controls_locked = !controls_locked;
                if (controls_locked && in_settings) {
                    in_settings = false;
                    config_store.saveNow(app_cfg);
                }
                showToast(controls_locked ? "Bloqueado" : "Libre", controls_locked, loop_start_ms);
                force_redraw = true;
            } else if (controls_locked) {
                // Remind user that controls are locked if they press anything else
                if (screen_tapped || btn_a_clicked || btn_b_clicked || btn_c_clicked) {
                    showToast("Bloqueado", true, loop_start_ms);
                }
            } else if (in_settings) {
                // Settings overlay input handling
                if (btn_c_clicked) {
                    in_settings = false;
                    config_store.saveNow(app_cfg);
                    force_redraw = true;
                } else if (screen_tapped) {
                    const auto action = noise::handleSettingsTouch(touch.x, touch.y, app_cfg);
                    if (action == noise::SettingsTouchAction::Close) {
                        in_settings = false;
                        config_store.saveNow(app_cfg);
                        force_redraw = true;
                    } else if (action == noise::SettingsTouchAction::Changed ||
                               action == noise::SettingsTouchAction::VolumeChanged) {
                        audio_meter.setCalibrationOffsetDb(static_cast<float>(app_cfg.calibration_offset_db));
                        config_store.markDirty(app_cfg, loop_start_ms);
                        if (action == noise::SettingsTouchAction::VolumeChanged && !app_cfg.chime_muted) {
                            audio_meter.requestChime(noise::volumeToSpeakerLevel(app_cfg.chime_volume));
                        }
                        force_redraw = true;
                    }
                }
            } else {
                // Main view input handling
                if (screen_tapped) {
                    app_cfg.view_mode = (app_cfg.view_mode == noise::ViewMode::Flood)
                                            ? noise::ViewMode::Semaforo
                                            : noise::ViewMode::Flood;
                    config_store.markDirty(app_cfg, loop_start_ms);
                    force_redraw = true;
                }

                if (btn_a_clicked) {
                    app_cfg.preset = noise::nextPreset(app_cfg.preset);
                    config_store.markDirty(app_cfg, loop_start_ms);
                    force_redraw = true;
                }

                if (btn_b_clicked) {
                    app_cfg.chime_muted = !app_cfg.chime_muted;
                    if (app_cfg.chime_muted) {
                        audio_meter.cancelChime();
                    }
                    config_store.markDirty(app_cfg, loop_start_ms);
                    force_redraw = true;
                }

                if (btn_c_clicked) {
                    in_settings = true;
                    force_redraw = true;
                }
            }
        }

        // Expire toast when elapsed
        if (toast_text != nullptr && static_cast<int32_t>(loop_start_ms - toast_until_ms) >= 0) {
            toast_text = nullptr;
        }

        // Poll debounced NVS save
        config_store.pollSave(loop_start_ms);

        // Read atomic smoothed dBA and advance anti-flicker traffic light state machine
        const float live_dba = audio_meter.smoothedDba();
        noise_history.addSample(live_dba, loop_start_ms);
        const noise::ThresholdPair thresholds = noise::effectiveThresholds(app_cfg);
        const auto sm_res = traffic_sm.update(live_dba, thresholds, app_cfg.chime_muted, loop_start_ms);

        if (sm_res.should_chime) {
            audio_meter.requestChime(noise::volumeToSpeakerLevel(app_cfg.chime_volume),
                                     sm_res.chime_level);
        }

        // Compute smooth 1.2 Hz sinusoidal pulse (0..1) while in Red
        float red_pulse_01 = 0.0f;
        if (sm_res.state == noise::LightState::Red) {
            const float t_sec = static_cast<float>(loop_start_ms % 100000u) * 0.001f;
            red_pulse_01 = 0.5f + 0.5f * std::sin(kTwoPi * kRedPulseFreqHz * t_sec);
        }

        // Update battery telemetry, adaptive backlight, and quiet auto-off countdown
        const noise::PowerStatus pwr = power_mgr.update(
            sm_res.state, in_settings, app_cfg.auto_off, red_pulse_01, loop_start_ms);

        if (pwr.should_power_off) {
            if (config_store.isDirty()) {
                config_store.saveNow(app_cfg);
            }
            audio_meter.stop();
            power_mgr.executePowerOff();
            // If connected to USB-C and PMIC doesn't cut power, sleep gently until reset/input
            vTaskDelay(pdMS_TO_TICKS(500));
            power_mgr.notifyActivity(monotonicMs());
            audio_meter.start();
            force_redraw = true;
            continue;
        }

        // Render double-buffered UI (dirty-checked inside UiRenderer)
        noise::UiModel model{};
        model.dba = live_dba;
        model.state = sm_res.state;
        model.thresholds = thresholds;
        model.config = app_cfg;
        model.power = pwr;
        model.history = &noise_history;
        model.controls_locked = controls_locked;
        model.in_settings = in_settings;
        model.red_pulse_01 = red_pulse_01;
        model.toast_text = toast_text;
        model.toast_is_locked = toast_is_locked;
        model.now_ms = loop_start_ms;

        ui.render(model, force_redraw);
        force_redraw = false;

        // Maintain ~20 Hz loop cadence
        const uint32_t elapsed_ms = monotonicMs() - loop_start_ms;
        const uint32_t sleep_ms = (elapsed_ms < kLoopPeriodMs) ? (kLoopPeriodMs - elapsed_ms) : 5u;
        vTaskDelay(pdMS_TO_TICKS(sleep_ms));
    }
}
