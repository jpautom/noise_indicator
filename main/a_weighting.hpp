#pragma once

#include <cstddef>
#include <cstdint>

namespace noise {

// Direct Form II Transposed second-order IIR biquad section (float32).
struct BiquadSection {
    float b0;
    float b1;
    float b2;
    float a1;
    float a2;
    float z1 = 0.0f;
    float z2 = 0.0f;

    void reset() {
        z1 = 0.0f;
        z2 = 0.0f;
    }

    float process(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// 3-section IEC 61672-1 A-weighting IIR filter designed for fs = 16000 Hz.
// Matches the theoretical A-weighting curve within +/- 0.10 dB from 31.5 Hz to 6.3 kHz.
class AWeightingFilter {
public:
    static constexpr uint32_t kSampleRateHz = 16000;

    AWeightingFilter();

    void reset();
    float processSample(float x);

    // Processes int16 PCM samples normalized to [-1.0, +1.0] and returns A-weighted RMS.
    float processBlockRms(const int16_t* samples, size_t count);

private:
    BiquadSection sections_[3];
};

// Converts A-weighted RMS frames into clamped, asymmetrically smoothed dBA.
class SoundLevelProcessor {
public:
    static constexpr float kBaseSplOffsetDb = 94.0f;
    static constexpr float kMinDba = 30.0f;
    static constexpr float kMaxDba = 110.0f;
    static constexpr float kAlphaUp = 0.25f;
    static constexpr float kAlphaDown = 0.12f;

    void reset();
    void resetFilterState();

    // Processes one 16 kHz PCM block and returns the updated smoothed dBA.
    float processFrame(const int16_t* samples, size_t count, float user_cal_offset_db);

    // Converts a precomputed RMS (0..1 full-scale) to clamped raw dBA.
    static float rmsToRawDba(float rms, float user_cal_offset_db);

    float smoothedDba() const { return smoothed_dba_; }
    float lastRawDba() const { return last_raw_dba_; }

private:
    AWeightingFilter filter_;
    float smoothed_dba_ = kMinDba;
    float last_raw_dba_ = kMinDba;
    bool has_reading_ = false;
};

}  // namespace noise
