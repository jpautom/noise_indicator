#include "noise_history.hpp"

#include <algorithm>

namespace noise {

void NoiseHistory::reset(uint32_t now_ms) {
    head_ = 0;
    count_ = 0;
    revision_ = 0;
    initialized_ = true;
    last_commit_ms_ = now_ms;
    bin_sum_ = 0.0;
    bin_count_ = 0;
    has_ema_ = false;
    ema_ = 30.0f;
}

void NoiseHistory::pushBin(float avg_dba) {
    if (!has_ema_) {
        ema_ = avg_dba;
        has_ema_ = true;
    } else {
        ema_ += kSmoothAlpha * (avg_dba - ema_);
    }

    samples_[head_] = ema_;
    head_ = (head_ + 1u) % kCapacity;
    if (count_ < kCapacity) {
        ++count_;
    }
    ++revision_;
}

void NoiseHistory::addSample(float dba, uint32_t now_ms) {
    if (!initialized_) {
        initialized_ = true;
        last_commit_ms_ = now_ms;
    }

    // Seed an initial point immediately on first sample so the graph appears right away
    if (count_ == 0 && bin_count_ == 0) {
        pushBin(dba);
        last_commit_ms_ = now_ms;
        return;
    }

    bin_sum_ += static_cast<double>(dba);
    ++bin_count_;

    const uint32_t elapsed_ms = now_ms - last_commit_ms_;
    if (elapsed_ms >= kSampleIntervalMs && bin_count_ > 0) {
        const float avg = static_cast<float>(bin_sum_ / static_cast<double>(bin_count_));
        const uint32_t steps = std::min<uint32_t>(elapsed_ms / kSampleIntervalMs, 5u);
        for (uint32_t i = 0; i < steps; ++i) {
            pushBin(avg);
        }
        // Advance timer cleanly (avoid drift while also capping huge jumps)
        if (elapsed_ms > 5u * kSampleIntervalMs) {
            last_commit_ms_ = now_ms;
        } else {
            last_commit_ms_ += steps * kSampleIntervalMs;
        }
        bin_sum_ = 0.0;
        bin_count_ = 0;
    }
}

float NoiseHistory::atOldest(size_t index) const {
    if (count_ == 0) {
        return 30.0f;
    }
    if (index >= count_) {
        index = count_ - 1u;
    }
    const size_t oldest = (head_ + kCapacity - count_) % kCapacity;
    return samples_[(oldest + index) % kCapacity];
}

float NoiseHistory::latest() const {
    if (count_ == 0) {
        return 30.0f;
    }
    return atOldest(count_ - 1u);
}

}  // namespace noise
