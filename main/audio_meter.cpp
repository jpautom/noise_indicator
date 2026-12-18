#include "audio_meter.hpp"

#include <algorithm>
#include <cmath>

#ifdef ESP_PLATFORM
#include <M5Unified.h>
#include "esp_log.h"
#endif

namespace noise {

namespace {

#ifdef ESP_PLATFORM
constexpr const char* kTag = "audio_meter";
constexpr uint32_t kAudioTaskStackBytes = 4096;
constexpr UBaseType_t kAudioTaskPriority = 5;
constexpr BaseType_t kAudioTaskCore = (configNUM_CORES > 1) ? 1 : 0;
#endif

// Level 0 (0 s in Red): polite descending two-tone chime (A5 -> E5)
constexpr ToneStep kPatternLevel0[] = {
    {880.0f, 115, 20},
    {659.25f, 145, 0},
};

// Level 1 (10 s in Red): firmer triple-beep (D6)
constexpr ToneStep kPatternLevel1[] = {
    {1174.66f, 95, 50},
    {1174.66f, 95, 50},
    {1318.51f, 130, 0},
};

// Level 2 (20 s in Red): dissonant tritone double-horn (F6 <-> B6)
constexpr ToneStep kPatternLevel2[] = {
    {1396.91f, 100, 25},
    {1975.53f, 100, 45},
    {1396.91f, 100, 25},
    {1975.53f, 130, 0},
};

// Level 3 (30 s in Red): rapid high-pitched alternating alarm (2400 Hz <-> 1800 Hz)
constexpr ToneStep kPatternLevel3[] = {
    {2400.0f, 75, 25},
    {1800.0f, 75, 25},
    {2400.0f, 75, 25},
    {1800.0f, 75, 25},
    {2400.0f, 75, 25},
    {2750.0f, 140, 0},
};

// Level 4 (40 s+ in Red): shrill urgent classroom siren (2800 Hz <-> 2000 Hz + piercing 3100 Hz finish)
constexpr ToneStep kPatternLevel4[] = {
    {2800.0f, 70, 15},
    {2000.0f, 70, 15},
    {2800.0f, 70, 15},
    {2000.0f, 70, 15},
    {2800.0f, 70, 15},
    {2000.0f, 70, 15},
    {2800.0f, 70, 15},
    {3100.0f, 220, 0},
};

}  // namespace

uint8_t computeEscalatedVolume(uint8_t base_volume, uint8_t level) {
    static constexpr float kVolumeMultipliers[5] = {1.00f, 1.15f, 1.30f, 1.45f, 1.65f};
    const uint8_t idx = (level > 4u) ? 4u : level;
    const float scaled = std::round(static_cast<float>(base_volume) * kVolumeMultipliers[idx]);
    return static_cast<uint8_t>(std::max(0.0f, std::min(scaled, 255.0f)));
}

const ToneStep* chimePatternForLevel(uint8_t level, size_t& out_count) {
    switch (level) {
        case 0:
            out_count = sizeof(kPatternLevel0) / sizeof(kPatternLevel0[0]);
            return kPatternLevel0;
        case 1:
            out_count = sizeof(kPatternLevel1) / sizeof(kPatternLevel1[0]);
            return kPatternLevel1;
        case 2:
            out_count = sizeof(kPatternLevel2) / sizeof(kPatternLevel2[0]);
            return kPatternLevel2;
        case 3:
            out_count = sizeof(kPatternLevel3) / sizeof(kPatternLevel3[0]);
            return kPatternLevel3;
        default:
            out_count = sizeof(kPatternLevel4) / sizeof(kPatternLevel4[0]);
            return kPatternLevel4;
    }
}

void AudioMeter::setCalibrationOffsetDb(float offset_db) {
    cal_offset_db_.store(offset_db, std::memory_order_relaxed);
}

void AudioMeter::requestChime(uint8_t base_speaker_volume, uint8_t escalation_level) {
    chime_abort_.store(false, std::memory_order_relaxed);
    chime_volume_.store(base_speaker_volume, std::memory_order_relaxed);
    chime_level_.store(escalation_level, std::memory_order_relaxed);
    chime_pending_.store(true, std::memory_order_release);
}

void AudioMeter::cancelChime() {
    chime_pending_.store(false, std::memory_order_release);
    chime_abort_.store(true, std::memory_order_release);
}

bool AudioMeter::start() {
#ifdef ESP_PLATFORM
    if (running_.load(std::memory_order_acquire)) {
        return true;
    }
    processor_.reset();
    running_.store(true, std::memory_order_release);
    task_exited_.store(false, std::memory_order_release);

    const BaseType_t ok = xTaskCreatePinnedToCore(
        &AudioMeter::taskEntry,
        "audio_meter",
        kAudioTaskStackBytes,
        this,
        kAudioTaskPriority,
        &task_handle_,
        kAudioTaskCore);

    if (ok != pdPASS) {
        ESP_LOGE(kTag, "Failed to create audio_meter task");
        running_.store(false, std::memory_order_release);
        task_exited_.store(true, std::memory_order_release);
        return false;
    }
    return true;
#else
    running_.store(true, std::memory_order_release);
    return true;
#endif
}

void AudioMeter::stop() {
#ifdef ESP_PLATFORM
    if (!running_.load(std::memory_order_acquire)) {
        return;
    }
    chime_abort_.store(true, std::memory_order_release);
    running_.store(false, std::memory_order_release);
    // Wait up to 1 s for clean I2S teardown
    for (int i = 0; i < 100 && !task_exited_.load(std::memory_order_acquire); ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    task_handle_ = nullptr;
#else
    running_.store(false, std::memory_order_release);
#endif
}

#ifdef ESP_PLATFORM

void AudioMeter::taskEntry(void* arg) {
    auto* self = static_cast<AudioMeter*>(arg);
    self->taskLoop();
    self->task_exited_.store(true, std::memory_order_release);
    vTaskDelete(nullptr);
}

void AudioMeter::configureAndStartMic() {
    // Ensure shared I2S0 peripheral is released by speaker before starting PDM mic
    M5.Speaker.end();

    auto mic_cfg = M5.Mic.config();
    mic_cfg.sample_rate = kSampleRateHz;
    mic_cfg.stereo = false;
    mic_cfg.over_sampling = 2;
    mic_cfg.noise_filter_level = 0;  // Keep frequency response flat into our A-weighting filter
    mic_cfg.dma_buf_len = 256;
    mic_cfg.dma_buf_count = 6;
    M5.Mic.config(mic_cfg);

    if (!M5.Mic.begin()) {
        ESP_LOGE(kTag, "M5.Mic.begin() failed");
    }
}

void AudioMeter::playChimeSequence(uint8_t base_volume, uint8_t level) {
    // 1. Stop mic and release I2S0
    M5.Mic.end();

    size_t step_count = 0;
    const ToneStep* steps = chimePatternForLevel(level, step_count);
    const uint8_t eff_vol = computeEscalatedVolume(base_volume, level);

    // 2. Start speaker and play progressive alert sequence
    if (M5.Speaker.begin()) {
        M5.Speaker.setVolume(eff_vol);

        for (size_t i = 0; i < step_count; ++i) {
            if (!running_.load(std::memory_order_acquire) ||
                chime_abort_.load(std::memory_order_acquire)) {
                M5.Speaker.stop();
                break;
            }

            M5.Speaker.tone(steps[i].freq_hz, steps[i].duration_ms);
            while (M5.Speaker.isPlaying()) {
                if (!running_.load(std::memory_order_acquire) ||
                    chime_abort_.load(std::memory_order_acquire)) {
                    M5.Speaker.stop();
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(10));
            }

            if (steps[i].pause_after_ms > 0 &&
                running_.load(std::memory_order_acquire) &&
                !chime_abort_.load(std::memory_order_acquire)) {
                vTaskDelay(pdMS_TO_TICKS(steps[i].pause_after_ms));
            }
        }

        // Brief acoustic tail wait before re-opening microphone
        if (running_.load(std::memory_order_acquire) &&
            !chime_abort_.load(std::memory_order_acquire)) {
            vTaskDelay(pdMS_TO_TICKS(30));
        }
        M5.Speaker.end();
    } else {
        ESP_LOGW(kTag, "M5.Speaker.begin() failed during chime");
    }

    // 3. Resume microphone if still running
    if (running_.load(std::memory_order_acquire)) {
        configureAndStartMic();
        processor_.resetFilterState();
    }
}

void AudioMeter::taskLoop() {
    configureAndStartMic();

    int active_idx = 0;
    int settle_remaining = kSettlingFrames;

    // Prime first DMA buffer
    bool primed = M5.Mic.record(buffers_[active_idx], kFrameSamples, kSampleRateHz, false);

    while (running_.load(std::memory_order_acquire)) {
        if (!primed) {
            vTaskDelay(pdMS_TO_TICKS(20));
            primed = M5.Mic.record(buffers_[active_idx], kFrameSamples, kSampleRateHz, false);
            continue;
        }

        // Queue second buffer for gapless ping-pong capture
        const int next_idx = 1 - active_idx;
        const bool queued_next = M5.Mic.record(buffers_[next_idx], kFrameSamples, kSampleRateHz, false);

        // Wait until active_idx completes (isRecording() drops from 2 to 1, or 1 to 0 if next failed)
        const size_t target_queue = queued_next ? 1u : 0u;
        while (M5.Mic.isRecording() > target_queue && running_.load(std::memory_order_acquire)) {
            vTaskDelay(pdMS_TO_TICKS(5));
        }

        if (!running_.load(std::memory_order_acquire)) {
            break;
        }

        // Discard initial settling frames after mic start/resume to avoid startup pops
        if (settle_remaining > 0) {
            --settle_remaining;
        } else {
            const float cal = cal_offset_db_.load(std::memory_order_relaxed);
            const float smooth = processor_.processFrame(buffers_[active_idx], kFrameSamples, cal);
            smoothed_dba_.store(smooth, std::memory_order_relaxed);
            raw_dba_.store(processor_.lastRawDba(), std::memory_order_relaxed);
        }

        active_idx = next_idx;
        primed = queued_next;

        // Handle pending Red-zone chime safely between frames
        if (chime_pending_.exchange(false, std::memory_order_acq_rel)) {
            const uint8_t vol = chime_volume_.load(std::memory_order_relaxed);
            const uint8_t lvl = chime_level_.load(std::memory_order_relaxed);
            playChimeSequence(vol, lvl);
            if (!running_.load(std::memory_order_acquire)) {
                break;
            }
            active_idx = 0;
            settle_remaining = kSettlingFrames;
            primed = M5.Mic.record(buffers_[active_idx], kFrameSamples, kSampleRateHz, false);
        }
    }

    M5.Mic.end();
    M5.Speaker.end();
}

#endif  // ESP_PLATFORM

}  // namespace noise
