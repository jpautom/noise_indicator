#pragma once

#include <cstdint>

namespace noise {

constexpr const char* kAppVersion = "v1.2.0";

enum class Preset : uint8_t {
    Silencio = 0,
    Bajo = 1,
    Grupo = 2,
};

enum class ViewMode : uint8_t {
    Flood = 0,
    Semaforo = 1,
};

enum class ChimeVolume : uint8_t {
    Bajo = 0,
    Medio = 1,
    Alto = 2,
};

enum class AutoOffOption : uint8_t {
    Off = 0,
    Min15 = 1,
    Min30 = 2,
    Min60 = 3,
};

struct ThresholdPair {
    float yellow_db;
    float red_db;
};

struct AppConfig {
    Preset preset = Preset::Bajo;
    ViewMode view_mode = ViewMode::Flood;
    int8_t sensitivity_offset_db = 0;   // -10..+10 dB (step 2); positive = more sensitive (lower thresholds)
    int8_t calibration_offset_db = 0;   // -15..+15 dB (step 1)
    bool chime_muted = false;
    ChimeVolume chime_volume = ChimeVolume::Medio;
    AutoOffOption auto_off = AutoOffOption::Min30;
};

constexpr int8_t kSensitivityMinDb = -10;
constexpr int8_t kSensitivityMaxDb = 10;
constexpr int8_t kSensitivityStepDb = 2;

constexpr int8_t kCalibrationMinDb = -15;
constexpr int8_t kCalibrationMaxDb = 15;
constexpr int8_t kCalibrationStepDb = 1;

const char* presetLabel(Preset p);
Preset nextPreset(Preset p);
ThresholdPair baseThresholds(Preset p);
ThresholdPair effectiveThresholds(const AppConfig& cfg);

const char* volumeLabel(ChimeVolume v);
uint8_t volumeToSpeakerLevel(ChimeVolume v);

const char* autoOffLabel(AutoOffOption opt);
uint32_t autoOffDurationMs(AutoOffOption opt);

void clampConfig(AppConfig& cfg);

class ConfigStore {
public:
    static constexpr uint32_t kSaveDebounceMs = 1500;

    bool init();
    bool load(AppConfig& out) const;
    bool saveNow(const AppConfig& cfg);

    void markDirty(const AppConfig& cfg, uint32_t now_ms);
    void pollSave(uint32_t now_ms);
    bool isDirty() const { return dirty_; }

private:
    bool initialized_ = false;
    bool dirty_ = false;
    uint32_t dirty_since_ms_ = 0;
    AppConfig pending_{};
};

}  // namespace noise
