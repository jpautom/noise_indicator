#pragma once

#include <cstdint>

#include "config_store.hpp"
#include "noise_history.hpp"
#include "power_mgr.hpp"
#include "traffic_state.hpp"

#ifdef ESP_PLATFORM
#include <M5Unified.h>
#endif

namespace noise {

enum class SettingsTouchAction : uint8_t {
    None = 0,
    Changed = 1,
    VolumeChanged = 2,
    Close = 3,
};

struct UiModel {
    float dba = 30.0f;
    LightState state = LightState::Green;
    ThresholdPair thresholds{58.0f, 68.0f};
    AppConfig config{};
    PowerStatus power{};
    const NoiseHistory* history = nullptr;
    bool controls_locked = false;
    bool in_settings = false;
    float red_pulse_01 = 0.0f;
    const char* toast_text = nullptr;
    bool toast_is_locked = false;
    uint32_t now_ms = 0;
};

// Pure hit-testing helper for the Ajustes settings overlay (320x240 logical coordinates).
SettingsTouchAction handleSettingsTouch(int x, int y, AppConfig& cfg);

class UiRenderer {
public:
    static constexpr int kScreenW = 320;
    static constexpr int kScreenH = 240;

    bool init();
    void render(const UiModel& model, bool force = false);

private:
#ifdef ESP_PLATFORM
    struct RenderKey {
        int display_db = -1;
        int bar_fill_px = -1;
        uint32_t history_rev = 0;
        LightState state = LightState::Green;
        ViewMode view_mode = ViewMode::Flood;
        Preset preset = Preset::Bajo;
        int8_t sens = 0;
        int8_t calib = 0;
        ChimeVolume vol = ChimeVolume::Medio;
        AutoOffOption auto_off = AutoOffOption::Min30;
        bool muted = false;
        bool locked = false;
        bool in_settings = false;
        int pulse_bucket = 0;
        int32_t bat_pct = -1;
        bool charging = false;
        bool low_bat_blink = false;
        const char* toast_text = nullptr;
        bool countdown_active = false;
        uint8_t countdown_sec = 0;

        bool operator==(const RenderKey& o) const {
            return display_db == o.display_db &&
                   bar_fill_px == o.bar_fill_px &&
                   history_rev == o.history_rev &&
                   state == o.state &&
                   view_mode == o.view_mode &&
                   preset == o.preset &&
                   sens == o.sens &&
                   calib == o.calib &&
                   vol == o.vol &&
                   auto_off == o.auto_off &&
                   muted == o.muted &&
                   locked == o.locked &&
                   in_settings == o.in_settings &&
                   pulse_bucket == o.pulse_bucket &&
                   bat_pct == o.bat_pct &&
                   charging == o.charging &&
                   low_bat_blink == o.low_bat_blink &&
                   toast_text == o.toast_text &&
                   countdown_active == o.countdown_active &&
                   countdown_sec == o.countdown_sec;
        }
    };

    void drawFloodView(const UiModel& m);
    void drawSemaforoView(const UiModel& m);
    void drawSettingsOverlay(const UiModel& m);
    void drawTopBar(const UiModel& m, uint16_t pill_bg, uint16_t border_col);
    void drawLoudnessBar(int x, int y, int w, int h, float dba, ThresholdPair th,
                         uint16_t track_col, uint16_t fill_col, uint16_t border_col);
    void drawHistoryGraph(int x, int y, int w, int h, const NoiseHistory* history,
                          ThresholdPair th, uint16_t bg_col, uint16_t line_col,
                          uint16_t border_col, uint16_t label_col);
    void drawBottomHints(const UiModel& m, uint16_t text_col);
    void drawToastOverlay(const char* text, bool is_locked);
    void drawAutoOffOverlay(uint8_t countdown_sec);

    void drawPresetIcon(int cx, int cy, Preset preset, uint16_t col, uint16_t bg_col);
    void drawLockIcon(int x, int y, uint16_t col);
    void drawSpeakerIcon(int x, int y, bool muted, uint16_t col);
    void drawBatteryIcon(int x, int y, const PowerStatus& pwr, bool blink_on, uint16_t fg_col);

    M5Canvas canvas_{&M5.Display};
    bool initialized_ = false;
    bool has_drawn_ = false;
    RenderKey last_key_{};
#endif
};

}  // namespace noise
