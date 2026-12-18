#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "a_weighting.hpp"

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

namespace noise {

struct ToneStep {
    float freq_hz;
    uint16_t duration_ms;
    uint16_t pause_after_ms;
};

// Pure helpers (host-testable): map escalation level (0..4) to speaker volume and tone sequence.
uint8_t computeEscalatedVolume(uint8_t base_volume, uint8_t level);
const ToneStep* chimePatternForLevel(uint8_t level, size_t& out_count);

// Dedicated Core 1 Audio Task that owns both M5.Mic and M5.Speaker (shared I2S0 bus).
// Continuously captures 16 kHz / 50 ms PDM frames, applies IEC 61672-1 A-weighting,
// and pauses the microphone cleanly whenever a chime needs to play.
class AudioMeter {
public:
    static constexpr uint32_t kSampleRateHz = AWeightingFilter::kSampleRateHz;  // 16000 Hz
    static constexpr size_t kFrameSamples = 800;                                // 50 ms per frame
    static constexpr int kSettlingFrames = 2;                                   // 100 ms discarded after mic start

    bool start();
    void stop();

    void setCalibrationOffsetDb(float offset_db);
    void requestChime(uint8_t base_speaker_volume, uint8_t escalation_level = 0);
    void cancelChime();

    float smoothedDba() const { return smoothed_dba_.load(std::memory_order_relaxed); }
    float rawDba() const { return raw_dba_.load(std::memory_order_relaxed); }
    bool isRunning() const { return running_.load(std::memory_order_acquire); }

private:
#ifdef ESP_PLATFORM
    static void taskEntry(void* arg);
    void taskLoop();
    void configureAndStartMic();
    void playChimeSequence(uint8_t base_volume, uint8_t level);

    TaskHandle_t task_handle_ = nullptr;
#endif

    int16_t buffers_[2][kFrameSamples]{};
    SoundLevelProcessor processor_{};

    std::atomic<bool> running_{false};
    std::atomic<bool> task_exited_{true};
    std::atomic<float> smoothed_dba_{SoundLevelProcessor::kMinDba};
    std::atomic<float> raw_dba_{SoundLevelProcessor::kMinDba};
    std::atomic<float> cal_offset_db_{0.0f};
    std::atomic<bool> chime_pending_{false};
    std::atomic<bool> chime_abort_{false};
    std::atomic<uint8_t> chime_volume_{138};
    std::atomic<uint8_t> chime_level_{0};
};

}  // namespace noise
