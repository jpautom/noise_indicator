#include "config_store.hpp"

#include <algorithm>

#ifdef ESP_PLATFORM
#include "esp_err.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#endif

namespace noise {

namespace {
#ifdef ESP_PLATFORM
constexpr const char* kTag = "config_store";
constexpr const char* kNvsNamespace = "noise_cfg";
#endif

template <typename T>
T clampVal(T v, T lo, T hi) {
    return std::max(lo, std::min(v, hi));
}
}  // namespace

const char* presetLabel(Preset p) {
    switch (p) {
        case Preset::Silencio: return "Silencio";
        case Preset::Bajo:     return "Bajo";
        case Preset::Grupo:    return "Grupo";
    }
    return "Bajo";
}

Preset nextPreset(Preset p) {
    switch (p) {
        case Preset::Silencio: return Preset::Bajo;
        case Preset::Bajo:     return Preset::Grupo;
        case Preset::Grupo:    return Preset::Silencio;
    }
    return Preset::Bajo;
}

ThresholdPair baseThresholds(Preset p) {
    switch (p) {
        case Preset::Silencio: return {48.0f, 58.0f};
        case Preset::Bajo:     return {58.0f, 68.0f};
        case Preset::Grupo:    return {68.0f, 78.0f};
    }
    return {58.0f, 68.0f};
}

ThresholdPair effectiveThresholds(const AppConfig& cfg) {
    const ThresholdPair base = baseThresholds(cfg.preset);
    const int8_t sens = clampVal(cfg.sensitivity_offset_db, kSensitivityMinDb, kSensitivityMaxDb);
    // Positive sensitivity makes the indicator trigger earlier (lower thresholds).
    const float yellow = clampVal(base.yellow_db - static_cast<float>(sens), 35.0f, 95.0f);
    const float red = clampVal(base.red_db - static_cast<float>(sens), yellow + 5.0f, 105.0f);
    return {yellow, red};
}

const char* volumeLabel(ChimeVolume v) {
    switch (v) {
        case ChimeVolume::Bajo:  return "Bajo";
        case ChimeVolume::Medio: return "Medio";
        case ChimeVolume::Alto:  return "Alto";
    }
    return "Medio";
}

uint8_t volumeToSpeakerLevel(ChimeVolume v) {
    switch (v) {
        case ChimeVolume::Bajo:  return 72;
        case ChimeVolume::Medio: return 138;
        case ChimeVolume::Alto:  return 212;
    }
    return 138;
}

const char* autoOffLabel(AutoOffOption opt) {
    switch (opt) {
        case AutoOffOption::Off:   return "Off";
        case AutoOffOption::Min15: return "15m";
        case AutoOffOption::Min30: return "30m";
        case AutoOffOption::Min60: return "60m";
    }
    return "30m";
}

uint32_t autoOffDurationMs(AutoOffOption opt) {
    switch (opt) {
        case AutoOffOption::Off:   return 0;
        case AutoOffOption::Min15: return 15u * 60u * 1000u;
        case AutoOffOption::Min30: return 30u * 60u * 1000u;
        case AutoOffOption::Min60: return 60u * 60u * 1000u;
    }
    return 30u * 60u * 1000u;
}

void clampConfig(AppConfig& cfg) {
    if (static_cast<uint8_t>(cfg.preset) > static_cast<uint8_t>(Preset::Grupo)) {
        cfg.preset = Preset::Bajo;
    }
    if (static_cast<uint8_t>(cfg.view_mode) > static_cast<uint8_t>(ViewMode::Semaforo)) {
        cfg.view_mode = ViewMode::Flood;
    }
    if (static_cast<uint8_t>(cfg.chime_volume) > static_cast<uint8_t>(ChimeVolume::Alto)) {
        cfg.chime_volume = ChimeVolume::Medio;
    }
    if (static_cast<uint8_t>(cfg.auto_off) > static_cast<uint8_t>(AutoOffOption::Min60)) {
        cfg.auto_off = AutoOffOption::Min30;
    }
    cfg.sensitivity_offset_db = clampVal(cfg.sensitivity_offset_db, kSensitivityMinDb, kSensitivityMaxDb);
    cfg.calibration_offset_db = clampVal(cfg.calibration_offset_db, kCalibrationMinDb, kCalibrationMaxDb);
}

bool ConfigStore::init() {
#ifdef ESP_PLATFORM
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(kTag, "NVS partition issue (%s), erasing and reinitializing", esp_err_to_name(err));
        err = nvs_flash_erase();
        if (err == ESP_OK) {
            err = nvs_flash_init();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs_flash_init failed: %s", esp_err_to_name(err));
        initialized_ = false;
        return false;
    }
    initialized_ = true;
    return true;
#else
    initialized_ = true;
    return true;
#endif
}

bool ConfigStore::load(AppConfig& out) const {
    out = AppConfig{};
#ifdef ESP_PLATFORM
    if (!initialized_) {
        return false;
    }
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kNvsNamespace, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        if (err != ESP_ERR_NVS_NOT_FOUND) {
            ESP_LOGW(kTag, "nvs_open read failed: %s", esp_err_to_name(err));
        }
        return false;
    }

    uint8_t u8 = 0;
    int8_t i8 = 0;
    if (nvs_get_u8(handle, "preset", &u8) == ESP_OK) {
        out.preset = static_cast<Preset>(u8);
    }
    if (nvs_get_u8(handle, "view", &u8) == ESP_OK) {
        out.view_mode = static_cast<ViewMode>(u8);
    }
    if (nvs_get_i8(handle, "sens", &i8) == ESP_OK) {
        out.sensitivity_offset_db = i8;
    }
    if (nvs_get_i8(handle, "calib", &i8) == ESP_OK) {
        out.calibration_offset_db = i8;
    }
    if (nvs_get_u8(handle, "muted", &u8) == ESP_OK) {
        out.chime_muted = (u8 != 0);
    }
    if (nvs_get_u8(handle, "vol", &u8) == ESP_OK) {
        out.chime_volume = static_cast<ChimeVolume>(u8);
    }
    if (nvs_get_u8(handle, "autooff", &u8) == ESP_OK) {
        out.auto_off = static_cast<AutoOffOption>(u8);
    }

    nvs_close(handle);
    clampConfig(out);
    return true;
#else
    clampConfig(out);
    return true;
#endif
}

bool ConfigStore::saveNow(const AppConfig& cfg) {
    AppConfig clean = cfg;
    clampConfig(clean);
    dirty_ = false;
#ifdef ESP_PLATFORM
    if (!initialized_) {
        return false;
    }
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kNvsNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs_open write failed: %s", esp_err_to_name(err));
        return false;
    }

    nvs_set_u8(handle, "preset", static_cast<uint8_t>(clean.preset));
    nvs_set_u8(handle, "view", static_cast<uint8_t>(clean.view_mode));
    nvs_set_i8(handle, "sens", clean.sensitivity_offset_db);
    nvs_set_i8(handle, "calib", clean.calibration_offset_db);
    nvs_set_u8(handle, "muted", clean.chime_muted ? 1 : 0);
    nvs_set_u8(handle, "vol", static_cast<uint8_t>(clean.chime_volume));
    nvs_set_u8(handle, "autooff", static_cast<uint8_t>(clean.auto_off));

    err = nvs_commit(handle);
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs_commit failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
#else
    pending_ = clean;
    return true;
#endif
}

void ConfigStore::markDirty(const AppConfig& cfg, uint32_t now_ms) {
    pending_ = cfg;
    clampConfig(pending_);
    dirty_ = true;
    dirty_since_ms_ = now_ms;
}

void ConfigStore::pollSave(uint32_t now_ms) {
    if (!dirty_) {
        return;
    }
    if (now_ms - dirty_since_ms_ >= kSaveDebounceMs) {
        saveNow(pending_);
    }
}

}  // namespace noise
