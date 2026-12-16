#include "a_weighting.hpp"

#include <algorithm>
#include <cmath>

namespace noise {

namespace {
constexpr float kInvInt16Max = 1.0f / 32768.0f;
constexpr float kMinRmsFloor = 1e-7f;
}  // namespace

AWeightingFilter::AWeightingFilter()
    : sections_{
          // Section 1: Matched-Z double high-pass at f1 = 20.598997 Hz (blocks DC & sub-bass)
          {1.000000000f, -2.000000000f, 1.000000000f, -1.983886845f, 0.983951753f, 0.0f, 0.0f},
          // Section 2: Matched-Z high-pass at f2 = 107.65265 Hz and f3 = 737.86223 Hz
          {1.000000000f, -2.000000000f, 1.000000000f, -1.707050839f, 0.717463706f, 0.0f, 0.0f},
          // Section 3: High-frequency IEC 61672-1 shaping & 1 kHz 0 dB gain normalization
          {0.940453537f, 0.122258960f, 0.000000000f, 0.000000000f, 0.000000000f, 0.0f, 0.0f},
      } {}

void AWeightingFilter::reset() {
    for (auto& sec : sections_) {
        sec.reset();
    }
}

float AWeightingFilter::processSample(float x) {
    float y = sections_[0].process(x);
    y = sections_[1].process(y);
    y = sections_[2].process(y);
    return y;
}

float AWeightingFilter::processBlockRms(const int16_t* samples, size_t count) {
    if (samples == nullptr || count == 0) {
        return 0.0f;
    }
    double sum_sq = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const float x = static_cast<float>(samples[i]) * kInvInt16Max;
        const float y = processSample(x);
        sum_sq += static_cast<double>(y) * static_cast<double>(y);
    }
    return static_cast<float>(std::sqrt(sum_sq / static_cast<double>(count)));
}

void SoundLevelProcessor::reset() {
    filter_.reset();
    smoothed_dba_ = kMinDba;
    last_raw_dba_ = kMinDba;
    has_reading_ = false;
}

void SoundLevelProcessor::resetFilterState() {
    filter_.reset();
}

float SoundLevelProcessor::rmsToRawDba(float rms, float user_cal_offset_db) {
    const float safe_rms = std::max(rms, kMinRmsFloor);
    const float dbfs = 20.0f * std::log10(safe_rms);
    const float dba = dbfs + kBaseSplOffsetDb + user_cal_offset_db;
    return std::max(kMinDba, std::min(dba, kMaxDba));
}

float SoundLevelProcessor::processFrame(const int16_t* samples, size_t count, float user_cal_offset_db) {
    const float rms = filter_.processBlockRms(samples, count);
    const float raw_dba = rmsToRawDba(rms, user_cal_offset_db);
    last_raw_dba_ = raw_dba;

    if (!has_reading_) {
        smoothed_dba_ = raw_dba;
        has_reading_ = true;
    } else {
        const float alpha = (raw_dba >= smoothed_dba_) ? kAlphaUp : kAlphaDown;
        smoothed_dba_ += alpha * (raw_dba - smoothed_dba_);
    }
    return smoothed_dba_;
}

}  // namespace noise
