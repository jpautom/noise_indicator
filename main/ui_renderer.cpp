#include "ui_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef ESP_PLATFORM
#include "esp_log.h"
#endif

namespace noise {

namespace {

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
}

// High-visibility classroom palette
constexpr uint16_t kColGreenBg     = rgb565(0x15, 0x80, 0x3D);
constexpr uint16_t kColGreenPill   = rgb565(0x0F, 0x5A, 0x2B);
constexpr uint16_t kColGreenFill   = rgb565(0x86, 0xEF, 0xAC);

constexpr uint16_t kColYellowBg    = rgb565(0xD9, 0x77, 0x06);
constexpr uint16_t kColYellowPill  = rgb565(0x9A, 0x52, 0x04);
constexpr uint16_t kColYellowFill  = rgb565(0xFE, 0xF0, 0x8A);

constexpr uint16_t kColRedBg       = rgb565(0xDC, 0x26, 0x26);
constexpr uint16_t kColRedPill     = rgb565(0x99, 0x1B, 0x1B);
constexpr uint16_t kColRedFill     = rgb565(0xFE, 0xCA, 0xCA);

constexpr uint16_t kColDarkBg      = rgb565(0x18, 0x18, 0x1B);
constexpr uint16_t kColHousing     = rgb565(0x27, 0x27, 0x2A);
constexpr uint16_t kColBorder      = rgb565(0x52, 0x52, 0x5B);
constexpr uint16_t kColMutedText   = rgb565(0xD4, 0xD4, 0xD8);

constexpr uint16_t kColLampRedOn   = rgb565(0xEF, 0x44, 0x44);
constexpr uint16_t kColLampRedHi   = rgb565(0xFC, 0xA5, 0xA5);
constexpr uint16_t kColLampRedOff  = rgb565(0x3B, 0x15, 0x18);

constexpr uint16_t kColLampYelOn   = rgb565(0xF5, 0x9E, 0x0B);
constexpr uint16_t kColLampYelHi   = rgb565(0xFD, 0xE6, 0x8A);
constexpr uint16_t kColLampYelOff  = rgb565(0x3B, 0x2A, 0x0C);

constexpr uint16_t kColLampGrnOn   = rgb565(0x22, 0xC5, 0x5E);
constexpr uint16_t kColLampGrnHi   = rgb565(0x86, 0xEF, 0xAC);
constexpr uint16_t kColLampGrnOff  = rgb565(0x0F, 0x35, 0x1D);

constexpr uint16_t kColMenuBg      = rgb565(0x11, 0x18, 0x27);
constexpr uint16_t kColMenuCard    = rgb565(0x1F, 0x29, 0x37);
constexpr uint16_t kColMenuBtn     = rgb565(0x37, 0x41, 0x51);
constexpr uint16_t kColMenuPrimary = rgb565(0x25, 0x63, 0xEB);
constexpr uint16_t kColWhite       = rgb565(0xFF, 0xFF, 0xFF);
constexpr uint16_t kColBlack       = rgb565(0x00, 0x00, 0x00);
constexpr uint16_t kColWarnYellow  = rgb565(0xFA, 0xCC, 0x15);
constexpr uint16_t kColWarnRed     = rgb565(0xF8, 0x71, 0x71);
constexpr uint16_t kColChargeGreen = rgb565(0x4A, 0xDE, 0x80);

// Loudness bar display span
constexpr float kBarMinDb = 30.0f;
constexpr float kBarMaxDb = 100.0f;

// Settings overlay layout constants (shared between renderer and hit-tester)
constexpr int kRowStartY = 38;
constexpr int kRowStepY = 39;
constexpr int kRowH = 34;
constexpr int kMinusBtnX = 212;
constexpr int kPlusBtnX = 266;
constexpr int kBtnW = 44;
constexpr int kBtnH = 30;
constexpr int kDoneBtnX = 12;
constexpr int kDoneBtnY = 198;
constexpr int kDoneBtnW = 296;
constexpr int kDoneBtnH = 34;

bool hitRect(int px, int py, int rx, int ry, int rw, int rh) {
    return (px >= rx) && (px < rx + rw) && (py >= ry) && (py < ry + rh);
}

#ifdef ESP_PLATFORM
using namespace lgfx::textdatum;
constexpr const char* kTag = "ui_renderer";

int dbToBarPx(float db, int width) {
    const float norm = (db - kBarMinDb) / (kBarMaxDb - kBarMinDb);
    const float clamped = std::max(0.0f, std::min(norm, 1.0f));
    return static_cast<int>(std::lround(clamped * static_cast<float>(width)));
}
#endif

}  // namespace

SettingsTouchAction handleSettingsTouch(int x, int y, AppConfig& cfg) {
    // Bottom "Listo" / Save & Exit button
    if (hitRect(x, y, kDoneBtnX, kDoneBtnY, kDoneBtnW, kDoneBtnH)) {
        return SettingsTouchAction::Close;
    }

    for (int row = 0; row < 4; ++row) {
        const int btn_y = kRowStartY + row * kRowStepY + 2;
        const bool minus_hit = hitRect(x, y, kMinusBtnX, btn_y, kBtnW, kBtnH);
        const bool plus_hit = hitRect(x, y, kPlusBtnX, btn_y, kBtnW, kBtnH);
        if (!minus_hit && !plus_hit) {
            continue;
        }
        const int delta = plus_hit ? 1 : -1;

        switch (row) {
            case 0: {  // Sensib. (-10..+10 dB, step 2)
                const int next = static_cast<int>(cfg.sensitivity_offset_db) + delta * kSensitivityStepDb;
                const int8_t clamped = static_cast<int8_t>(
                    std::max<int>(kSensitivityMinDb, std::min<int>(next, kSensitivityMaxDb)));
                if (clamped != cfg.sensitivity_offset_db) {
                    cfg.sensitivity_offset_db = clamped;
                    return SettingsTouchAction::Changed;
                }
                return SettingsTouchAction::None;
            }
            case 1: {  // Calib. (-15..+15 dB, step 1)
                const int next = static_cast<int>(cfg.calibration_offset_db) + delta * kCalibrationStepDb;
                const int8_t clamped = static_cast<int8_t>(
                    std::max<int>(kCalibrationMinDb, std::min<int>(next, kCalibrationMaxDb)));
                if (clamped != cfg.calibration_offset_db) {
                    cfg.calibration_offset_db = clamped;
                    return SettingsTouchAction::Changed;
                }
                return SettingsTouchAction::None;
            }
            case 2: {  // Volumen (Bajo / Medio / Alto)
                const int cur = static_cast<int>(cfg.chime_volume);
                const int next = std::max(0, std::min(cur + delta, 2));
                if (next != cur) {
                    cfg.chime_volume = static_cast<ChimeVolume>(next);
                    return SettingsTouchAction::VolumeChanged;
                }
                return SettingsTouchAction::None;
            }
            case 3: {  // Reposo (Off / 15m / 30m / 60m)
                const int cur = static_cast<int>(cfg.auto_off);
                const int next = std::max(0, std::min(cur + delta, 3));
                if (next != cur) {
                    cfg.auto_off = static_cast<AutoOffOption>(next);
                    return SettingsTouchAction::Changed;
                }
                return SettingsTouchAction::None;
            }
        }
    }

    return SettingsTouchAction::None;
}

bool UiRenderer::init() {
#ifdef ESP_PLATFORM
    // Core2's ILI9342 panel is natively 320x240 landscape at rotation 0
    // (top of screen up, capacitive A/B/C buttons at bottom).
    M5.Display.setRotation(0);
    if (M5.Display.width() < M5.Display.height()) {
        M5.Display.setRotation(1);
    }
    ESP_LOGI(kTag, "Display ready: %dx%d rot=%u",
             static_cast<int>(M5.Display.width()),
             static_cast<int>(M5.Display.height()),
             static_cast<unsigned>(M5.Display.getRotation()));
    M5.Display.setColorDepth(16);

    canvas_.setColorDepth(16);
    canvas_.setPsram(true);
    if (!canvas_.createSprite(kScreenW, kScreenH)) {
        ESP_LOGW(kTag, "PSRAM sprite allocation failed, retrying in internal RAM");
        canvas_.setPsram(false);
        if (!canvas_.createSprite(kScreenW, kScreenH)) {
            ESP_LOGE(kTag, "Failed to allocate 320x240 M5Canvas sprite");
            return false;
        }
    }

    canvas_.setTextWrap(false);
    initialized_ = true;
    has_drawn_ = false;
    return true;
#else
    return true;
#endif
}

void UiRenderer::render(const UiModel& model, bool force) {
#ifdef ESP_PLATFORM
    if (!initialized_) {
        return;
    }

    const int disp_db = static_cast<int>(std::lround(model.dba));
    const int bar_w = (model.config.view_mode == ViewMode::Flood) ? 284 : 180;
    const int bar_px = dbToBarPx(model.dba, bar_w);
    const int pulse_bucket = (model.state == LightState::Red && !model.in_settings)
                                 ? static_cast<int>(std::lround(model.red_pulse_01 * 8.0f))
                                 : 0;
    const bool low_bat_blink = model.power.low_battery && (((model.now_ms / 500u) & 1u) == 0u);

    RenderKey key{};
    key.display_db = disp_db;
    key.bar_fill_px = bar_px;
    key.history_rev = (model.history != nullptr) ? model.history->revision() : 0u;
    key.state = model.state;
    key.view_mode = model.config.view_mode;
    key.preset = model.config.preset;
    key.sens = model.config.sensitivity_offset_db;
    key.calib = model.config.calibration_offset_db;
    key.vol = model.config.chime_volume;
    key.auto_off = model.config.auto_off;
    key.muted = model.config.chime_muted;
    key.locked = model.controls_locked;
    key.in_settings = model.in_settings;
    key.pulse_bucket = pulse_bucket;
    key.bat_pct = model.power.battery_pct;
    key.charging = model.power.is_charging;
    key.low_bat_blink = low_bat_blink;
    key.toast_text = model.toast_text;
    key.countdown_active = model.power.countdown_active;
    key.countdown_sec = model.power.countdown_sec;

    if (!force && has_drawn_ && key == last_key_) {
        return;
    }
    last_key_ = key;
    has_drawn_ = true;

    if (model.in_settings) {
        drawSettingsOverlay(model);
    } else if (model.config.view_mode == ViewMode::Flood) {
        drawFloodView(model);
    } else {
        drawSemaforoView(model);
    }

    if (model.toast_text != nullptr) {
        drawToastOverlay(model.toast_text, model.toast_is_locked);
    }

    if (model.power.countdown_active) {
        drawAutoOffOverlay(model.power.countdown_sec);
    }

    canvas_.pushSprite(0, 0);
#else
    (void)model;
    (void)force;
#endif
}

#ifdef ESP_PLATFORM

void UiRenderer::drawFloodView(const UiModel& m) {
    uint16_t bg = kColGreenBg;
    uint16_t pill = kColGreenPill;
    uint16_t bar_fill = kColGreenFill;

    if (m.state == LightState::Yellow) {
        bg = kColYellowBg;
        pill = kColYellowPill;
        bar_fill = kColYellowFill;
    } else if (m.state == LightState::Red) {
        bg = kColRedBg;
        pill = kColRedPill;
        bar_fill = kColRedFill;
    }

    canvas_.fillSprite(bg);

    // Gentle visual alert pulse border in Red zone
    if (m.state == LightState::Red) {
        const uint8_t border_w = (m.red_pulse_01 > 0.5f) ? 5 : 3;
        const uint16_t pulse_col = (m.red_pulse_01 > 0.35f) ? kColWhite : kColRedFill;
        for (uint8_t i = 0; i < border_w; ++i) {
            canvas_.drawRoundRect(i, i, kScreenW - 2 * i, kScreenH - 2 * i, 10, pulse_col);
        }
    }

    drawTopBar(m, pill, kColWhite);

    // Oversized live dB readout for high classroom visibility
    const int disp_db = static_cast<int>(std::lround(m.dba));
    char num_buf[16];
    std::snprintf(num_buf, sizeof(num_buf), "%d", disp_db);

    canvas_.setTextColor(kColWhite);
    canvas_.setTextDatum(middle_center);
    canvas_.setFont(&fonts::Font8);
    const int num_w = canvas_.textWidth(num_buf);
    const int unit_w = 46;
    const int total_w = num_w + 8 + unit_w;
    const int num_cx = (kScreenW - total_w) / 2 + num_w / 2;
    const int unit_x = (kScreenW - total_w) / 2 + num_w + 10;

    canvas_.drawString(num_buf, num_cx, 74);

    canvas_.setFont(&fonts::FreeSansBold18pt7b);
    canvas_.setTextDatum(bottom_left);
    canvas_.drawString("dB", unit_x, 108);

    // Compact horizontal live loudness bar with Yellow & Red threshold markers
    drawLoudnessBar(18, 119, 284, 14, m.dba, m.thresholds, pill, bar_fill, kColWhite);

    // Rolling 5-minute smoothed line graph
    drawHistoryGraph(18, 141, 284, 72, m.history, m.thresholds, pill, kColWhite, kColWhite, bar_fill);

    drawBottomHints(m, kColWhite);
}

void UiRenderer::drawSemaforoView(const UiModel& m) {
    canvas_.fillSprite(kColDarkBg);

    if (m.state == LightState::Red && m.red_pulse_01 > 0.35f) {
        canvas_.drawRoundRect(1, 1, kScreenW - 2, kScreenH - 2, 10, kColLampRedOn);
        canvas_.drawRoundRect(2, 2, kScreenW - 4, kScreenH - 4, 9, kColLampRedOn);
    }

    drawTopBar(m, kColHousing, kColBorder);

    // Left vertical traffic-light housing
    constexpr int hx = 16;
    constexpr int hy = 40;
    constexpr int hw = 84;
    constexpr int hh = 173;
    canvas_.fillRoundRect(hx, hy, hw, hh, 16, kColHousing);
    canvas_.drawRoundRect(hx, hy, hw, hh, 16, kColBorder);

    const int cx = hx + hw / 2;
    constexpr int r = 20;
    const int ys[3] = {hy + 31, hy + 86, hy + 141};  // Red, Amber, Green

    auto drawLamp = [&](int cy, bool active, uint16_t on_col, uint16_t hi_col, uint16_t off_col, bool pulse) {
        if (active) {
            const int halo_r = pulse ? (r + 5) : (r + 3);
            canvas_.drawCircle(cx, cy, halo_r, hi_col);
            canvas_.drawCircle(cx, cy, halo_r - 1, on_col);
            canvas_.fillCircle(cx, cy, r, on_col);
            canvas_.fillCircle(cx - 5, cy - 5, 5, hi_col);
        } else {
            canvas_.fillCircle(cx, cy, r, off_col);
            canvas_.drawCircle(cx, cy, r, kColBorder);
        }
    };

    drawLamp(ys[0], m.state == LightState::Red,    kColLampRedOn, kColLampRedHi, kColLampRedOff,
             m.state == LightState::Red && m.red_pulse_01 > 0.45f);
    drawLamp(ys[1], m.state == LightState::Yellow, kColLampYelOn, kColLampYelHi, kColLampYelOff, false);
    drawLamp(ys[2], m.state == LightState::Green,  kColLampGrnOn, kColLampGrnHi, kColLampGrnOff, false);

    // Right panel: large live dBA + live bar + rolling 5-minute smoothed line graph
    const int disp_db = static_cast<int>(std::lround(m.dba));
    char num_buf[16];
    std::snprintf(num_buf, sizeof(num_buf), "%d", disp_db);

    uint16_t num_col = kColLampGrnOn;
    if (m.state == LightState::Yellow) num_col = kColLampYelOn;
    if (m.state == LightState::Red)    num_col = kColLampRedOn;

    canvas_.setTextColor(num_col);
    canvas_.setTextDatum(middle_center);
    canvas_.setFont(&fonts::DejaVu56);
    const int num_w = canvas_.textWidth(num_buf);
    const int unit_w = 34;
    const int total_w = num_w + 6 + unit_w;
    const int right_cx = 208;
    const int num_cx = right_cx - total_w / 2 + num_w / 2;
    const int unit_x = right_cx - total_w / 2 + num_w + 6;

    canvas_.drawString(num_buf, num_cx, 74);

    canvas_.setFont(&fonts::FreeSansBold12pt7b);
    canvas_.setTextColor(kColMutedText);
    canvas_.setTextDatum(bottom_left);
    canvas_.drawString("dB", unit_x, 96);

    drawLoudnessBar(112, 119, 192, 14, m.dba, m.thresholds, kColHousing, num_col, kColBorder);
    drawHistoryGraph(112, 141, 192, 72, m.history, m.thresholds, kColHousing, num_col, kColBorder, kColMutedText);

    drawBottomHints(m, kColMutedText);
}

void UiRenderer::drawHistoryGraph(int x, int y, int w, int h, const NoiseHistory* history,
                                  ThresholdPair th, uint16_t bg_col, uint16_t line_col,
                                  uint16_t border_col, uint16_t label_col) {
    constexpr float kGraphMinDb = 35.0f;
    constexpr float kGraphMaxDb = 95.0f;

    canvas_.fillRoundRect(x, y, w, h, 8, bg_col);
    canvas_.drawRoundRect(x, y, w, h, 8, border_col);

    const int px = x + 6;
    const int py = y + 6;
    const int pw = w - 12;
    const int ph = h - 18;  // Reserve bottom 12 px for "-5m" / "ahora" labels
    if (pw < 8 || ph < 8) {
        return;
    }

    auto dbToY = [&](float db) -> int {
        const float norm = (db - kGraphMinDb) / (kGraphMaxDb - kGraphMinDb);
        const float clamped = std::max(0.0f, std::min(norm, 1.0f));
        return py + ph - 1 - static_cast<int>(std::lround(clamped * static_cast<float>(ph - 1)));
    };

    auto drawDashedHLine = [&](int ly, uint16_t col) {
        for (int dx = px; dx < px + pw; dx += 6) {
            const int seg_end = std::min(dx + 2, px + pw - 1);
            canvas_.drawFastHLine(dx, ly, seg_end - dx + 1, col);
        }
    };

    // Yellow and Red threshold reference lines
    drawDashedHLine(dbToY(th.yellow_db), kColWarnYellow);
    drawDashedHLine(dbToY(th.red_db), kColWarnRed);

    // Plot continuous smoothed line right-aligned over the 5-minute window
    if (history != nullptr && history->count() > 0) {
        const size_t n = history->count();
        constexpr float kSpan = static_cast<float>(NoiseHistory::kCapacity - 1);
        const int right_x = px + pw - 1;

        auto idxToX = [&](size_t i) -> int {
            const float age_steps = static_cast<float>((n - 1u) - i);
            const float offset = (age_steps / kSpan) * static_cast<float>(pw - 1);
            return right_x - static_cast<int>(std::lround(offset));
        };

        if (n == 1) {
            const int cx = right_x;
            const int cy = dbToY(history->atOldest(0));
            canvas_.fillCircle(cx, cy, 2, line_col);
        } else {
            int prev_x = idxToX(0);
            int prev_y = dbToY(history->atOldest(0));
            for (size_t i = 1; i < n; ++i) {
                const int cur_x = idxToX(i);
                const int cur_y = dbToY(history->atOldest(i));
                canvas_.drawLine(prev_x, prev_y, cur_x, cur_y, line_col);
                // 2-pixel stroke for crisp readability
                const int py1 = std::min(prev_y + 1, py + ph - 1);
                const int cy1 = std::min(cur_y + 1, py + ph - 1);
                canvas_.drawLine(prev_x, py1, cur_x, cy1, line_col);
                prev_x = cur_x;
                prev_y = cur_y;
            }
            canvas_.fillCircle(prev_x, prev_y, 2, line_col);
        }
    }

    // Minimal time-axis labels
    canvas_.setFont(&fonts::Font0);
    canvas_.setTextColor(label_col);
    canvas_.setTextDatum(bottom_left);
    canvas_.drawString("-5m", px, y + h - 2);
    canvas_.setTextDatum(bottom_right);
    canvas_.drawString("ahora", px + pw, y + h - 2);
}

void UiRenderer::drawSettingsOverlay(const UiModel& m) {
    canvas_.fillSprite(kColMenuBg);

    // Header: "Ajustes" + firmware version + live dBA readout for instant SPL calibration
    canvas_.setFont(&fonts::FreeSansBold12pt7b);
    canvas_.setTextColor(kColWhite);
    canvas_.setTextDatum(middle_left);
    canvas_.drawString("Ajustes", 14, 18);
    const int title_w = canvas_.textWidth("Ajustes");

    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(kColMutedText);
    canvas_.setTextDatum(middle_left);
    canvas_.drawString(kAppVersion, 14 + title_w + 8, 20);

    char live_buf[24];
    std::snprintf(live_buf, sizeof(live_buf), "Vivo: %d dBA", static_cast<int>(std::lround(m.dba)));
    canvas_.fillRoundRect(184, 5, 124, 26, 8, kColMenuCard);
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(kColChargeGreen);
    canvas_.setTextDatum(middle_center);
    canvas_.drawString(live_buf, 246, 18);

    const ThresholdPair th = effectiveThresholds(m.config);

    struct RowSpec {
        const char* label;
        char value[24];
    };
    RowSpec rows[4];
    rows[0].label = "Sensib.";
    std::snprintf(rows[0].value, sizeof(rows[0].value), "%+d (%d/%d)",
                  static_cast<int>(m.config.sensitivity_offset_db),
                  static_cast<int>(std::lround(th.yellow_db)),
                  static_cast<int>(std::lround(th.red_db)));

    rows[1].label = "Calib.";
    std::snprintf(rows[1].value, sizeof(rows[1].value), "%+d dB",
                  static_cast<int>(m.config.calibration_offset_db));

    rows[2].label = "Volumen";
    std::snprintf(rows[2].value, sizeof(rows[2].value), "%s",
                  volumeLabel(m.config.chime_volume));

    rows[3].label = "Reposo";
    std::snprintf(rows[3].value, sizeof(rows[3].value), "%s",
                  autoOffLabel(m.config.auto_off));

    for (int i = 0; i < 4; ++i) {
        const int y = kRowStartY + i * kRowStepY;
        const int cy = y + kRowH / 2;

        canvas_.fillRoundRect(10, y, 300, kRowH, 8, kColMenuCard);

        canvas_.setFont(&fonts::FreeSansBold9pt7b);
        canvas_.setTextColor(kColWhite);
        canvas_.setTextDatum(middle_left);
        canvas_.drawString(rows[i].label, 18, cy);

        canvas_.setFont(&fonts::Font2);
        canvas_.setTextColor(kColWarnYellow);
        canvas_.setTextDatum(middle_right);
        canvas_.drawString(rows[i].value, kMinusBtnX - 8, cy);

        // "-" button
        canvas_.fillRoundRect(kMinusBtnX, y + 2, kBtnW, kBtnH, 6, kColMenuBtn);
        canvas_.drawRoundRect(kMinusBtnX, y + 2, kBtnW, kBtnH, 6, kColBorder);
        canvas_.setFont(&fonts::FreeSansBold12pt7b);
        canvas_.setTextColor(kColWhite);
        canvas_.setTextDatum(middle_center);
        canvas_.drawString("-", kMinusBtnX + kBtnW / 2, cy);

        // "+" button
        canvas_.fillRoundRect(kPlusBtnX, y + 2, kBtnW, kBtnH, 6, kColMenuBtn);
        canvas_.drawRoundRect(kPlusBtnX, y + 2, kBtnW, kBtnH, 6, kColBorder);
        canvas_.drawString("+", kPlusBtnX + kBtnW / 2, cy);
    }

    // Bottom Save & Exit button
    canvas_.fillRoundRect(kDoneBtnX, kDoneBtnY, kDoneBtnW, kDoneBtnH, 8, kColMenuPrimary);
    canvas_.setFont(&fonts::FreeSansBold9pt7b);
    canvas_.setTextColor(kColWhite);
    canvas_.setTextDatum(middle_center);
    canvas_.drawString("Guardar y salir (C)", kDoneBtnX + kDoneBtnW / 2, kDoneBtnY + kDoneBtnH / 2);
}

void UiRenderer::drawTopBar(const UiModel& m, uint16_t pill_bg, uint16_t border_col) {
    // Left pill: preset icon + label + optional sensitivity badge
    char left_buf[24];
    if (m.config.sensitivity_offset_db != 0) {
        std::snprintf(left_buf, sizeof(left_buf), "%s %+d",
                      presetLabel(m.config.preset),
                      static_cast<int>(m.config.sensitivity_offset_db));
    } else {
        std::snprintf(left_buf, sizeof(left_buf), "%s", presetLabel(m.config.preset));
    }

    canvas_.setFont(&fonts::FreeSansBold9pt7b);
    const int label_w = canvas_.textWidth(left_buf);
    const int left_pill_w = std::min(156, 30 + label_w + 10);

    canvas_.fillRoundRect(10, 7, left_pill_w, 26, 10, pill_bg);
    canvas_.drawRoundRect(10, 7, left_pill_w, 26, 10, border_col);

    drawPresetIcon(24, 20, m.config.preset, kColWhite, pill_bg);

    canvas_.setTextColor(kColWhite);
    canvas_.setTextDatum(middle_left);
    canvas_.drawString(left_buf, 36, 20);

    // Right pill: [lock?] [speaker] [battery + %]
    const int right_pill_w = m.controls_locked ? 132 : 114;
    const int rx = kScreenW - 10 - right_pill_w;
    canvas_.fillRoundRect(rx, 7, right_pill_w, 26, 10, pill_bg);
    canvas_.drawRoundRect(rx, 7, right_pill_w, 26, 10, border_col);

    int cursor_x = rx + 8;
    if (m.controls_locked) {
        drawLockIcon(cursor_x, 12, kColWarnYellow);
        cursor_x += 18;
    }

    drawSpeakerIcon(cursor_x, 12, m.config.chime_muted,
                    m.config.chime_muted ? kColWarnRed : kColWhite);
    cursor_x += 22;

    const bool blink_on = !m.power.low_battery || (((m.now_ms / 500u) & 1u) == 0u);
    drawBatteryIcon(cursor_x, 13, m.power, blink_on, kColWhite);
    cursor_x += 28;

    char bat_buf[16];
    if (m.power.battery_pct >= 0) {
        const int pct = static_cast<int>(std::min<int32_t>(m.power.battery_pct, 100));
        std::snprintf(bat_buf, sizeof(bat_buf), "%d%%", pct);
    } else {
        std::snprintf(bat_buf, sizeof(bat_buf), "--%%");
    }

    canvas_.setFont(&fonts::Font2);
    canvas_.setTextDatum(middle_left);
    const uint16_t bat_txt_col =
        (m.power.low_battery && blink_on) ? kColWarnRed : kColWhite;
    canvas_.setTextColor(bat_txt_col);
    canvas_.drawString(bat_buf, cursor_x, 20);
}

void UiRenderer::drawLoudnessBar(int x, int y, int w, int h, float dba, ThresholdPair th,
                                 uint16_t track_col, uint16_t fill_col, uint16_t border_col) {
    canvas_.fillRoundRect(x, y, w, h, 8, track_col);

    const int inner_w = w - 4;
    const int fill_px = dbToBarPx(dba, inner_w);
    if (fill_px > 2) {
        canvas_.fillRoundRect(x + 2, y + 2, fill_px, h - 4, 6, fill_col);
    }

    canvas_.drawRoundRect(x, y, w, h, 8, border_col);

    // Yellow and Red threshold tick markers
    const int yel_x = x + 2 + dbToBarPx(th.yellow_db, inner_w);
    const int red_x = x + 2 + dbToBarPx(th.red_db, inner_w);

    canvas_.fillRect(yel_x - 1, y - 3, 3, h + 6, kColWarnYellow);
    canvas_.fillRect(red_x - 1, y - 3, 3, h + 6, kColWarnRed);
}

void UiRenderer::drawBottomHints(const UiModel& m, uint16_t text_col) {
    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(text_col);
    canvas_.setTextDatum(bottom_center);

    // Aligned directly above Core2's three capacitive circles (x ≈ 53, 160, 267)
    canvas_.drawString("A: Modo", 53, 234);
    if (m.controls_locked) {
        canvas_.drawString("B: Mantener", 160, 234);
    } else {
        canvas_.drawString(m.config.chime_muted ? "B: Activar" : "B: Silenc.", 160, 234);
    }
    canvas_.drawString("C: Ajustes", 267, 234);
}

void UiRenderer::drawToastOverlay(const char* text, bool is_locked) {
    constexpr int w = 186;
    constexpr int h = 48;
    constexpr int x = (kScreenW - w) / 2;
    constexpr int y = (kScreenH - h) / 2;

    canvas_.fillRoundRect(x, y, w, h, 12, kColMenuBg);
    canvas_.drawRoundRect(x, y, w, h, 12, is_locked ? kColWarnYellow : kColChargeGreen);
    canvas_.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 11, is_locked ? kColWarnYellow : kColChargeGreen);

    if (is_locked) {
        drawLockIcon(x + 16, y + 16, kColWarnYellow);
    }

    canvas_.setFont(&fonts::FreeSansBold12pt7b);
    canvas_.setTextColor(kColWhite);
    canvas_.setTextDatum(middle_center);
    canvas_.drawString(text, x + (is_locked ? w / 2 + 10 : w / 2), y + h / 2);
}

void UiRenderer::drawAutoOffOverlay(uint8_t countdown_sec) {
    constexpr int w = 240;
    constexpr int h = 116;
    constexpr int x = (kScreenW - w) / 2;
    constexpr int y = (kScreenH - h) / 2;

    canvas_.fillRoundRect(x, y, w, h, 14, kColMenuBg);
    canvas_.drawRoundRect(x, y, w, h, 14, kColWarnYellow);
    canvas_.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 13, kColWarnYellow);

    canvas_.setFont(&fonts::FreeSansBold12pt7b);
    canvas_.setTextColor(kColWhite);
    canvas_.setTextDatum(top_center);
    canvas_.drawString("Apagando...", kScreenW / 2, y + 14);

    char sec_buf[8];
    std::snprintf(sec_buf, sizeof(sec_buf), "%u", static_cast<unsigned>(countdown_sec));
    canvas_.setFont(&fonts::FreeSansBold24pt7b);
    canvas_.setTextColor(kColWarnYellow);
    canvas_.setTextDatum(middle_center);
    canvas_.drawString(sec_buf, kScreenW / 2, y + 64);

    canvas_.setFont(&fonts::Font2);
    canvas_.setTextColor(kColMutedText);
    canvas_.setTextDatum(bottom_center);
    canvas_.drawString("Toca para cancelar", kScreenW / 2, y + h - 8);
}

void UiRenderer::drawPresetIcon(int cx, int cy, Preset preset, uint16_t col, uint16_t bg_col) {
    switch (preset) {
        case Preset::Silencio:
            // Minimal quiet crescent icon
            canvas_.fillCircle(cx, cy, 6, col);
            canvas_.fillCircle(cx + 3, cy - 2, 5, bg_col);
            break;
        case Preset::Bajo:
            // Soft single-person / low-voice dot + wave
            canvas_.fillCircle(cx - 2, cy, 4, col);
            canvas_.drawArc(cx - 2, cy, 7, 8, 315, 45, col);
            break;
        case Preset::Grupo:
            // Three-dot group icon
            canvas_.fillCircle(cx, cy - 3, 3, col);
            canvas_.fillCircle(cx - 5, cy + 3, 3, col);
            canvas_.fillCircle(cx + 5, cy + 3, 3, col);
            break;
    }
}

void UiRenderer::drawLockIcon(int x, int y, uint16_t col) {
    // Shackle + body (12x15 px)
    canvas_.drawArc(x + 6, y + 5, 4, 5, 180, 360, col);
    canvas_.fillRoundRect(x + 1, y + 6, 11, 9, 2, col);
    canvas_.fillCircle(x + 6, y + 10, 1, kColBlack);
}

void UiRenderer::drawSpeakerIcon(int x, int y, bool muted, uint16_t col) {
    // Speaker cone (16x15 px)
    canvas_.fillRect(x, y + 5, 4, 6, col);
    canvas_.fillTriangle(x + 4, y + 5, x + 9, y + 1, x + 9, y + 14, col);
    canvas_.fillTriangle(x + 4, y + 5, x + 4, y + 10, x + 9, y + 14, col);
    if (muted) {
        // Crisp X slash
        canvas_.drawLine(x + 11, y + 4, x + 16, y + 11, kColWarnRed);
        canvas_.drawLine(x + 16, y + 4, x + 11, y + 11, kColWarnRed);
        canvas_.drawLine(x + 12, y + 4, x + 17, y + 11, kColWarnRed);
    } else {
        canvas_.drawArc(x + 10, y + 7, 3, 4, 310, 50, col);
        canvas_.drawArc(x + 10, y + 7, 6, 7, 310, 50, col);
    }
}

void UiRenderer::drawBatteryIcon(int x, int y, const PowerStatus& pwr, bool blink_on, uint16_t fg_col) {
    constexpr int bw = 22;
    constexpr int bh = 13;

    const uint16_t outline = (pwr.low_battery && blink_on) ? kColWarnRed : fg_col;
    canvas_.drawRoundRect(x, y, bw, bh, 2, outline);
    canvas_.fillRect(x + bw, y + 4, 2, 5, outline);

    if (pwr.battery_pct >= 0) {
        const int fill_w = static_cast<int>((bw - 4) * std::max<int32_t>(0, std::min<int32_t>(pwr.battery_pct, 100)) / 100);
        uint16_t fill_col = fg_col;
        if (pwr.is_charging) {
            fill_col = kColChargeGreen;
        } else if (pwr.low_battery) {
            fill_col = blink_on ? kColWarnRed : kColDarkBg;
        }
        if (fill_w > 0) {
            canvas_.fillRect(x + 2, y + 2, fill_w, bh - 4, fill_col);
        }
    }

    // Small lightning bolt overlay when charging
    if (pwr.is_charging) {
        canvas_.drawLine(x + 12, y + 2, x + 8, y + 7, kColBlack);
        canvas_.drawLine(x + 8, y + 7, x + 13, y + 7, kColBlack);
        canvas_.drawLine(x + 13, y + 7, x + 9, y + 11, kColBlack);
    }
}

#endif  // ESP_PLATFORM

}  // namespace noise
