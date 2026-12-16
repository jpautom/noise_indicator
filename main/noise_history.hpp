#pragma once

#include <cstddef>
#include <cstdint>

namespace noise {

// Rolling 5-minute smoothed dBA ring buffer (300 bins @ 1 second per bin).
class NoiseHistory {
public:
    static constexpr size_t kCapacity = 300;           // 5 minutes = 300 s
    static constexpr uint32_t kSampleIntervalMs = 1000;
    static constexpr float kSmoothAlpha = 0.25f;       // ~4 s smoothing time constant

    void reset(uint32_t now_ms = 0);

    // Feed live dBA readings at any cadence (e.g. 20 Hz); commits one smoothed point every 1 s.
    void addSample(float dba, uint32_t now_ms);

    size_t count() const { return count_; }
    uint32_t revision() const { return revision_; }

    // 0 = oldest stored point, count()-1 = most recent stored point.
    float atOldest(size_t index) const;
    float latest() const;

private:
    void pushBin(float avg_dba);

    float samples_[kCapacity]{};
    size_t head_ = 0;        // Next write position
    size_t count_ = 0;       // Valid points stored (0..kCapacity)
    uint32_t revision_ = 0;

    bool initialized_ = false;
    uint32_t last_commit_ms_ = 0;
    double bin_sum_ = 0.0;
    uint32_t bin_count_ = 0;

    bool has_ema_ = false;
    float ema_ = 30.0f;
};

}  // namespace noise
