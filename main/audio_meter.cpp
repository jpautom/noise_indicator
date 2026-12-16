#include "audio_meter.hpp"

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
}  // namespace

void AudioMeter::setCalibrationOffsetDb(float offset_db) {
    cal_offset_db_.store(offset_db, std::memory_order_relaxed);
}

void AudioMeter::requestChime(uint8_t speaker_volume) {
    chime_volume_.store(speaker_volume, std::memory_order_relaxed);
    chime_pending_.store(true, std::memory_order_release);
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

void AudioMeter::playChimeSequence(uint8_t volume) {
    // 1. Stop mic and release I2S0
    M5.Mic.end();

    // 2. Start speaker and play gentle descending two-tone chime (A5 -> E5)
    if (M5.Speaker.begin()) {
        M5.Speaker.setVolume(volume);

        M5.Speaker.tone(880.0f, 115);
        while (M5.Speaker.isPlaying() && running_.load(std::memory_order_acquire)) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        if (running_.load(std::memory_order_acquire)) {
            vTaskDelay(pdMS_TO_TICKS(20));
            M5.Speaker.tone(659.25f, 145);
            while (M5.Speaker.isPlaying() && running_.load(std::memory_order_acquire)) {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            // Brief acoustic tail wait before re-opening microphone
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
            playChimeSequence(vol);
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
