#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "a_weighting.hpp"
#include "audio_meter.hpp"
#include "config_store.hpp"
#include "noise_history.hpp"
#include "power_mgr.hpp"
#include "traffic_state.hpp"
#include "ui_renderer.hpp"

namespace {

int g_failures = 0;

#define EXPECT_TRUE(cond)                                                              \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond);     \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

#define EXPECT_NEAR(a, b, tol)                                                         \
    do {                                                                               \
        const double _va = static_cast<double>(a);                                     \
        const double _vb = static_cast<double>(b);                                     \
        if (std::fabs(_va - _vb) > static_cast<double>(tol)) {                         \
            std::fprintf(stderr, "FAIL [%s:%d]: %s (%.4f) != %s (%.4f) +/- %.4f\n",    \
                         __FILE__, __LINE__, #a, _va, #b, _vb, static_cast<double>(tol)); \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

double iecAWeightDb(double f) {
    const double f2 = f * f;
    const double num = (12194.0 * 12194.0) * (f2 * f2);
    const double den = (f2 + 20.6 * 20.6) *
                       std::sqrt((f2 + 107.7 * 107.7) * (f2 + 737.9 * 737.9)) *
                       (f2 + 12194.0 * 12194.0);
    return 20.0 * std::log10(num / den) + 2.0;
}

std::vector<int16_t> makeSine(double freq_hz, double amplitude, size_t samples, uint32_t fs = 16000) {
    std::vector<int16_t> out(samples);
    constexpr double kTwoPi = 6.28318530717958647692;
    for (size_t i = 0; i < samples; ++i) {
        const double s = amplitude * std::sin(kTwoPi * freq_hz * static_cast<double>(i) / static_cast<double>(fs));
        out[i] = static_cast<int16_t>(std::lround(s * 32767.0));
    }
    return out;
}

void testAWeightingFrequencyResponse() {
    const double freqs[] = {63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 6300.0};
    constexpr double kAmp = 0.5;
    const double in_rms = kAmp / std::sqrt(2.0);

    for (double f : freqs) {
        noise::AWeightingFilter filter;
        // Run 1.5 s warmup + 0.5 s measurement
        auto tone = makeSine(f, kAmp, 32000);
        (void)filter.processBlockRms(tone.data(), 24000);
        const float out_rms = filter.processBlockRms(tone.data() + 24000, 8000);
        const double gain_db = 20.0 * std::log10(static_cast<double>(out_rms) / in_rms);
        const double expected_db = iecAWeightDb(f);
        EXPECT_NEAR(gain_db, expected_db, 0.25);
    }
}

void testAWeightingDcRejection() {
    noise::AWeightingFilter filter;
    std::vector<int16_t> dc(32000, 12000);
    // Warm up filter so initial step settles
    (void)filter.processBlockRms(dc.data(), 24000);
    const float rms = filter.processBlockRms(dc.data() + 24000, 8000);
    EXPECT_TRUE(rms < 1e-4f);
}

void testSoundLevelProcessorSmoothingAndCalib() {
    noise::SoundLevelProcessor proc;
    auto quiet = makeSine(1000.0, 0.002, 800);
    auto loud = makeSine(1000.0, 0.2, 800);

    // First frame initializes immediately without ramping from 30 dB
    const float d0 = proc.processFrame(quiet.data(), quiet.size(), 0.0f);
    EXPECT_TRUE(d0 > 35.0f && d0 < 50.0f);

    // Step up to loud: alpha_up = 0.25
    const float d1 = proc.processFrame(loud.data(), loud.size(), 0.0f);
    const float raw_loud = proc.lastRawDba();
    EXPECT_NEAR(d1, d0 + 0.25f * (raw_loud - d0), 0.1f);

    // Let smoothed level climb well above quiet before stepping down
    float d_high = d1;
    for (int i = 0; i < 8; ++i) {
        d_high = proc.processFrame(loud.data(), loud.size(), 0.0f);
    }

    // Step down to quiet: alpha_down = 0.12
    const float d2 = proc.processFrame(quiet.data(), quiet.size(), 0.0f);
    const float raw_quiet = proc.lastRawDba();
    EXPECT_TRUE(raw_quiet < d_high);
    EXPECT_NEAR(d2, d_high + 0.12f * (raw_quiet - d_high), 0.1f);

    // Calibration offset shifts raw dBA directly (within clamp)
    const float base_raw = noise::SoundLevelProcessor::rmsToRawDba(0.05f, 0.0f);
    const float shifted_raw = noise::SoundLevelProcessor::rmsToRawDba(0.05f, 6.0f);
    EXPECT_NEAR(shifted_raw - base_raw, 6.0f, 0.01f);

    // Clamping bounds
    EXPECT_NEAR(noise::SoundLevelProcessor::rmsToRawDba(0.0f, 0.0f), 30.0f, 0.01f);
    EXPECT_NEAR(noise::SoundLevelProcessor::rmsToRawDba(1.0f, 30.0f), 110.0f, 0.01f);

    // resetFilterState() preserves smoothed dBA across chime pauses
    const float before_reset = proc.smoothedDba();
    proc.resetFilterState();
    EXPECT_NEAR(proc.smoothedDba(), before_reset, 0.001f);
}

void testTrafficStateAntiSpikeAndEscalation() {
    noise::TrafficStateMachine sm;
    const noise::ThresholdPair th{58.0f, 68.0f};
    uint32_t t = 1000;
    sm.reset(t);

    // 1. Brief loud clap (500 ms at 90 dB) must be ignored (< 600 ms fast threshold)
    for (int i = 0; i < 10; ++i) {
        t += 50;
        auto r = sm.update(90.0f, th, false, t);
        EXPECT_TRUE(r.state == noise::LightState::Green);
        EXPECT_TRUE(!r.should_chime);
    }
    // Drops back to quiet
    t += 50;
    EXPECT_TRUE(sm.update(45.0f, th, false, t).state == noise::LightState::Green);

    // 2. Sustained Yellow noise: stays Green for 1150 ms, enters Yellow at 1200 ms
    for (int i = 0; i < 23; ++i) {
        t += 50;
        EXPECT_TRUE(sm.update(62.0f, th, false, t).state == noise::LightState::Green);
    }
    t += 50;  // 1200 ms
    {
        auto r = sm.update(62.0f, th, false, t);
        EXPECT_TRUE(r.state == noise::LightState::Yellow);
        EXPECT_TRUE(r.state_changed);
        EXPECT_TRUE(!r.should_chime);
    }

    // 3. Sustained Red noise from Yellow: enters Red at 1200 ms and chimes
    for (int i = 0; i < 23; ++i) {
        t += 50;
        EXPECT_TRUE(sm.update(70.0f, th, false, t).state == noise::LightState::Yellow);
    }
    t += 50;  // 1200 ms
    {
        auto r = sm.update(70.0f, th, false, t);
        EXPECT_TRUE(r.state == noise::LightState::Red);
        EXPECT_TRUE(r.entered_red);
        EXPECT_TRUE(r.should_chime);
    }
}

void testTrafficStateFastRedAndHysteresisHold() {
    noise::TrafficStateMachine sm;
    const noise::ThresholdPair th{58.0f, 68.0f};
    uint32_t t = 0;
    sm.reset(t);

    // Fast Red escalation: >= red_th + 8 dB (76 dB) for 600 ms
    for (int i = 0; i < 11; ++i) {
        t += 50;
        EXPECT_TRUE(sm.update(78.0f, th, false, t).state == noise::LightState::Green);
    }
    t += 50;  // 600 ms
    {
        auto r = sm.update(78.0f, th, false, t);
        EXPECT_TRUE(r.state == noise::LightState::Red);
        EXPECT_TRUE(r.should_chime);
    }

    // Hold timer: even if completely quiet (40 dB), must stay Red for 2500 ms + 1500 ms step-down = 4000 ms
    for (int i = 0; i < 79; ++i) {  // 3950 ms
        t += 50;
        EXPECT_TRUE(sm.update(40.0f, th, false, t).state == noise::LightState::Red);
    }
    t += 50;  // 4000 ms -> steps down to Yellow (not straight to Green!)
    EXPECT_TRUE(sm.update(40.0f, th, false, t).state == noise::LightState::Yellow);

    // Hysteresis test in Yellow: 56 dB is below yellow_th (58) but inside 3 dB hysteresis (> 55), must stay Yellow
    for (int i = 0; i < 100; ++i) {  // 5000 ms
        t += 50;
        EXPECT_TRUE(sm.update(56.0f, th, false, t).state == noise::LightState::Yellow);
    }

    // Drop below 55 dB (54 dB): since hold already exceeded 2.5 s, steps down to Green after 1.5 s
    for (int i = 0; i < 29; ++i) {  // 1450 ms
        t += 50;
        EXPECT_TRUE(sm.update(54.0f, th, false, t).state == noise::LightState::Yellow);
    }
    t += 50;  // 1500 ms
    EXPECT_TRUE(sm.update(54.0f, th, false, t).state == noise::LightState::Green);
}

void testTrafficStateChimeRepeatAndMute() {
    noise::TrafficStateMachine sm;
    const noise::ThresholdPair th{58.0f, 68.0f};
    uint32_t t = 0;
    sm.reset(t);

    // Trigger Red with mute = true -> no chime
    for (int i = 0; i < 12; ++i) {
        t += 50;
        auto r = sm.update(80.0f, th, true, t);
        EXPECT_TRUE(!r.should_chime);
    }
    EXPECT_TRUE(sm.state() == noise::LightState::Red);

    // Stay in Red for 12 s while muted -> still no chime
    for (int i = 0; i < 240; ++i) {
        t += 50;
        auto r = sm.update(80.0f, th, true, t);
        EXPECT_TRUE(!r.should_chime);
    }

    // Unmute while still in Red -> chimes at level 0, then escalates 1, 2, 3, 4, 4 every 10 s
    t += 50;
    {
        auto r = sm.update(80.0f, th, false, t);
        EXPECT_TRUE(r.state == noise::LightState::Red);
        EXPECT_TRUE(r.should_chime);
        EXPECT_TRUE(r.chime_level == 0);
    }

    // Verify next 5 repeats (at +10s, +20s, +30s, +40s, +50s) escalate 1 -> 2 -> 3 -> 4 -> 4
    const uint8_t expected_levels[5] = {1, 2, 3, 4, 4};
    for (int cycle = 0; cycle < 5; ++cycle) {
        for (int i = 0; i < 199; ++i) {
            t += 50;
            auto r = sm.update(80.0f, th, false, t);
            EXPECT_TRUE(!r.should_chime);
        }
        t += 50;
        auto r = sm.update(80.0f, th, false, t);
        EXPECT_TRUE(r.state == noise::LightState::Red);
        EXPECT_TRUE(r.should_chime);
        EXPECT_TRUE(r.chime_level == expected_levels[cycle]);
    }

    // Step down to Yellow -> never chimes while Yellow and resets escalation level to 0
    for (int i = 0; i < 80; ++i) {  // 4 s quiet -> Yellow
        t += 50;
        sm.update(40.0f, th, false, t);
    }
    EXPECT_TRUE(sm.state() == noise::LightState::Yellow);
    EXPECT_TRUE(sm.currentRedChimeLevel() == 0);
    for (int i = 0; i < 300; ++i) {  // 15 s in Yellow
        t += 50;
        auto r = sm.update(60.0f, th, false, t);
        EXPECT_TRUE(!r.should_chime);
    }

    // Re-enter Red -> starts politely at level 0 again!
    bool re_chimed = false;
    uint8_t re_level = 99;
    for (int i = 0; i < 12; ++i) {
        t += 50;
        auto r = sm.update(80.0f, th, false, t);
        if (r.should_chime) {
            re_chimed = true;
            re_level = r.chime_level;
        }
    }
    EXPECT_TRUE(re_chimed);
    EXPECT_TRUE(re_level == 0);

    // Verify progressive volume & tone pattern scaling in audio_meter helpers
    uint8_t prev_vol = 0;
    size_t prev_steps = 0;
    for (uint8_t lvl = 0; lvl <= noise::TrafficStateMachine::kMaxChimeLevel; ++lvl) {
        const uint8_t vol = noise::computeEscalatedVolume(138, lvl);
        EXPECT_TRUE(vol > prev_vol);
        prev_vol = vol;

        size_t cnt = 0;
        const auto* pat = noise::chimePatternForLevel(lvl, cnt);
        EXPECT_TRUE(pat != nullptr);
        EXPECT_TRUE(cnt > prev_steps);
        prev_steps = cnt;
    }
    EXPECT_TRUE(noise::computeEscalatedVolume(212, 4) == 255);
}

void testConfigPresetsAndSettingsTouch() {
    noise::AppConfig cfg;
    EXPECT_TRUE(cfg.preset == noise::Preset::Bajo);
    EXPECT_NEAR(noise::effectiveThresholds(cfg).yellow_db, 58.0f, 0.01f);
    EXPECT_NEAR(noise::effectiveThresholds(cfg).red_db, 68.0f, 0.01f);

    // Positive sensitivity lowers thresholds (more sensitive)
    cfg.sensitivity_offset_db = 4;
    EXPECT_NEAR(noise::effectiveThresholds(cfg).yellow_db, 54.0f, 0.01f);
    EXPECT_NEAR(noise::effectiveThresholds(cfg).red_db, 64.0f, 0.01f);

    // Preset cycling
    EXPECT_TRUE(noise::nextPreset(noise::Preset::Silencio) == noise::Preset::Bajo);
    EXPECT_TRUE(noise::nextPreset(noise::Preset::Bajo) == noise::Preset::Grupo);
    EXPECT_TRUE(noise::nextPreset(noise::Preset::Grupo) == noise::Preset::Silencio);

    // Settings touch hit-testing
    cfg = noise::AppConfig{};
    // Row 0 "+" (Sensib. +2)
    EXPECT_TRUE(noise::handleSettingsTouch(280, 50, cfg) == noise::SettingsTouchAction::Changed);
    EXPECT_TRUE(cfg.sensitivity_offset_db == 2);
    // Row 1 "-" (Calib. -1)
    EXPECT_TRUE(noise::handleSettingsTouch(225, 90, cfg) == noise::SettingsTouchAction::Changed);
    EXPECT_TRUE(cfg.calibration_offset_db == -1);
    // Row 2 "+" (Volumen Medio -> Alto)
    EXPECT_TRUE(noise::handleSettingsTouch(280, 128, cfg) == noise::SettingsTouchAction::VolumeChanged);
    EXPECT_TRUE(cfg.chime_volume == noise::ChimeVolume::Alto);
    // Row 3 "-" (Reposo 30m -> 15m)
    EXPECT_TRUE(noise::handleSettingsTouch(225, 168, cfg) == noise::SettingsTouchAction::Changed);
    EXPECT_TRUE(cfg.auto_off == noise::AutoOffOption::Min15);
    // Bottom Save & Exit button
    EXPECT_TRUE(noise::handleSettingsTouch(160, 215, cfg) == noise::SettingsTouchAction::Close);
}

void testPowerManagerBrightnessAndAutoOff() {
    // Adaptive brightness table (very low in Green, safely above Core2 backlight LED knee)
    EXPECT_TRUE(noise::computeAdaptiveBrightness(noise::LightState::Green, false, false, 0.0f) == 64);
    EXPECT_TRUE(noise::computeAdaptiveBrightness(noise::LightState::Green, false, true, 0.0f) == 96);
    EXPECT_TRUE(noise::computeAdaptiveBrightness(noise::LightState::Yellow, false, false, 0.0f) == 192);
    EXPECT_TRUE(noise::computeAdaptiveBrightness(noise::LightState::Yellow, false, true, 0.0f) == 230);
    EXPECT_TRUE(noise::computeAdaptiveBrightness(noise::LightState::Red, false, false, 0.0f) == 178);
    EXPECT_TRUE(noise::computeAdaptiveBrightness(noise::LightState::Red, false, false, 1.0f) == 255);
    EXPECT_TRUE(noise::computeAdaptiveBrightness(noise::LightState::Green, true, false, 0.0f) == 166);

    // Quiet auto-off countdown (15m = 900,000 ms)
    noise::PowerMgr pm;
    pm.init(0);

    auto s1 = pm.update(noise::LightState::Green, false, noise::AutoOffOption::Min15, 0.0f, 899000);
    EXPECT_TRUE(!s1.countdown_active);
    EXPECT_TRUE(!s1.should_power_off);

    auto s2 = pm.update(noise::LightState::Green, false, noise::AutoOffOption::Min15, 0.0f, 900000);
    EXPECT_TRUE(s2.countdown_active);
    EXPECT_TRUE(s2.countdown_sec == 5);
    EXPECT_TRUE(!s2.should_power_off);

    auto s3 = pm.update(noise::LightState::Green, false, noise::AutoOffOption::Min15, 0.0f, 904200);
    EXPECT_TRUE(s3.countdown_active);
    EXPECT_TRUE(s3.countdown_sec == 1);
    EXPECT_TRUE(!s3.should_power_off);

    // Touch cancels countdown
    pm.notifyActivity(904500);
    auto s4 = pm.update(noise::LightState::Green, false, noise::AutoOffOption::Min15, 0.0f, 904600);
    EXPECT_TRUE(!s4.countdown_active);
    EXPECT_TRUE(!s4.should_power_off);

    // Full expiration triggers power off
    auto s5 = pm.update(noise::LightState::Green, false, noise::AutoOffOption::Min15, 0.0f, 904500 + 905000);
    EXPECT_TRUE(s5.should_power_off);
}

void testNoiseHistoryFiveMinuteRingBuffer() {
    noise::NoiseHistory hist;
    hist.reset(0);

    // First sample immediately seeds point 0
    hist.addSample(50.0f, 0);
    EXPECT_TRUE(hist.count() == 1);
    EXPECT_NEAR(hist.atOldest(0), 50.0f, 0.01f);

    // Feed 1 second of 70 dB samples at 20 Hz -> commits smoothed point 1: 50 + 0.25*(70-50) = 55
    for (uint32_t t = 50; t <= 1000; t += 50) {
        hist.addSample(70.0f, t);
    }
    EXPECT_TRUE(hist.count() == 2);
    EXPECT_NEAR(hist.latest(), 55.0f, 0.05f);

    // Feed 350 more seconds (exceeds 300 s = 5 min capacity) at 80 dB -> caps at 300 and wraps cleanly
    for (uint32_t s = 2; s <= 350; ++s) {
        hist.addSample(80.0f, s * 1000u);
    }
    EXPECT_TRUE(hist.count() == noise::NoiseHistory::kCapacity);
    EXPECT_NEAR(hist.latest(), 80.0f, 0.05f);
    EXPECT_NEAR(hist.atOldest(0), 80.0f, 0.1f);
}

}  // namespace

int main() {
    testAWeightingFrequencyResponse();
    testAWeightingDcRejection();
    testSoundLevelProcessorSmoothingAndCalib();
    testTrafficStateAntiSpikeAndEscalation();
    testTrafficStateFastRedAndHysteresisHold();
    testTrafficStateChimeRepeatAndMute();
    testConfigPresetsAndSettingsTouch();
    testPowerManagerBrightnessAndAutoOff();
    testNoiseHistoryFiveMinuteRingBuffer();

    if (g_failures == 0) {
        std::printf("ALL HOST TESTS PASSED!\n");
        return EXIT_SUCCESS;
    }
    std::fprintf(stderr, "HOST TESTS FAILED: %d failure(s)\n", g_failures);
    return EXIT_FAILURE;
}
