// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "F6HdrSettings.h"
#include <SimpleIni.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>

namespace f6hdr
{
// Live F6-HDR.ini state shared by the bridge and the NR/HDR menu page.
// The file is authoritative at startup; menu edits take effect immediately
// and are written back on the next idle frame (and on Save settings).
struct RuntimeSnapshot
{
    Settings settings;
    bool enabled = false;
    bool valid = true;
    bool loaded = false;
    bool filePresent = false;
    bool bridgeReady = false;
    bool outputPq = false;
    bool restartRequired = false;
    bool dirty = false;
    uint64_t generation = 0;
};

class RuntimeState final
{
  public:
    RuntimeSnapshot Snapshot() const
    {
        std::lock_guard lock(mutex_);
        return {settings_, enabled_, valid_, loaded_, filePresent_, bridgeReady_, outputPq_, restartRequired_, dirty_, generation_};
    }

    Settings SettingsCopy() const
    {
        std::lock_guard lock(mutex_);
        return settings_;
    }

    bool Enabled() const
    {
        std::lock_guard lock(mutex_);
        return enabled_;
    }

    bool Loaded() const
    {
        std::lock_guard lock(mutex_);
        return loaded_;
    }

    void Load(const std::filesystem::path& directory)
    {
        std::lock_guard lock(mutex_);
        const auto path = directory / L"F6-HDR.ini";
        if (loaded_ && file_ == path) return;
        file_ = path;
        loaded_ = true;
        filePresent_ = false;
        valid_ = true;
        enabled_ = false;
        bridgeReady_ = false;
        outputPq_ = false;
        restartRequired_ = false;
        settings_ = ReleaseDefaults();
        dirty_ = false;

        CSimpleIniA ini;
        ini.SetUnicode();
        if (ini.LoadFile(path.c_str()) != SI_OK) return;
        filePresent_ = true;

        const auto enabledText = ini.GetValue("F6HDR", "Enabled", nullptr);
        bool enabledValid = true;
        if (!enabledText || std::strcmp(enabledText, "0") == 0) {
            enabled_ = false;
        } else if (std::strcmp(enabledText, "1") == 0) {
            enabled_ = true;
        } else {
            enabled_ = false;
            enabledValid = false;
        }
        const bool fieldsValid = ApplyFields([&](const char* key) {
            return ini.GetValue("F6HDR", key, nullptr);
        }, settings_);
        valid_ = enabledValid && fieldsValid;
        ++generation_;
    }

    void SetEnabled(bool enabled)
    {
        std::lock_guard lock(mutex_);
        if (enabled_ == enabled) return;
        enabled_ = enabled;
        // Creating the HDR presenter requires a swapchain rebuild; changing
        // it to SDR (off) is handled by the existing bridge on its next Refresh.
        restartRequired_ = enabled && !bridgeReady_;
        dirty_ = true;
        ++generation_;
    }

    void UpdateSettings(const Settings& settings)
    {
        std::lock_guard lock(mutex_);
        settings_ = settings;
        dirty_ = true;
        ++generation_;
    }

    void SetOutputPq(bool pq)
    {
        std::lock_guard lock(mutex_);
        outputPq_ = pq;
    }

    void MarkBridgeReady(bool ready)
    {
        std::lock_guard lock(mutex_);
        bridgeReady_ = ready;
        if (!ready) outputPq_ = false;
        if (ready) restartRequired_ = false;
    }

    void MarkRestartRequired(bool value)
    {
        std::lock_guard lock(mutex_);
        restartRequired_ = value;
    }

    // NR HDR owns the HDR pipeline whenever NR is enabled. The caller decides
    // when to persist: the startup reconciliation writes the resolved state,
    // while an interactive toggle follows OptiScaler's normal Save contract.
    bool DisableForNr()
    {
        std::lock_guard lock(mutex_);
        if (!enabled_ || !loaded_) return false;
        enabled_ = false;
        restartRequired_ = bridgeReady_;
        dirty_ = true;
        ++generation_;
        return true;
    }

    bool Save()
    {
        std::lock_guard lock(mutex_);
        return SaveLocked();
    }

    bool SaveIfDirty()
    {
        std::lock_guard lock(mutex_);
        return !dirty_ || SaveLocked();
    }

  private:
    static void Format(char* out, size_t size, float value)
    {
        std::snprintf(out, size, "%.6g", value);
    }

    bool SaveLocked()
    {
        if (!loaded_) return false;
        CSimpleIniA ini;
        ini.SetUnicode();
        ini.LoadFile(file_.c_str());
        ini.SetValue("F6HDR", "Enabled", enabled_ ? "1" : "0");
        char value[64];
        std::snprintf(value, sizeof(value), "%.0f", settings_.peakNits);
        ini.SetValue("F6HDR", "ToneMapPeakNits", value);
        std::snprintf(value, sizeof(value), "%.0f", settings_.gameNits);
        ini.SetValue("F6HDR", "ToneMapGameNits", value);
        std::snprintf(value, sizeof(value), "%.0f", settings_.uiNits);
        ini.SetValue("F6HDR", "ToneMapUINits", value);
        std::snprintf(value, sizeof(value), "%.6g", settings_.gamma);
        ini.SetValue("F6HDR", "SceneGamma", value);
        std::snprintf(value, sizeof(value), "%.6g", settings_.uiGamma);
        ini.SetValue("F6HDR", "UIGamma", value);
        Format(value, sizeof(value), settings_.filmic * 100.0f);
        ini.SetValue("F6HDR", "NativeFilmicStrength", value);
        Format(value, sizeof(value), settings_.strength * 100.0f);
        ini.SetValue("F6HDR", "ColorGradeStrength", value);
        std::snprintf(value, sizeof(value), "%.6g", settings_.exposure);
        ini.SetValue("F6HDR", "ColorGradeExposure", value);
        Format(value, sizeof(value), settings_.highlights * 50.0f);
        ini.SetValue("F6HDR", "ColorGradeHighlights", value);
        Format(value, sizeof(value), settings_.shadows * 50.0f);
        ini.SetValue("F6HDR", "ColorGradeShadows", value);
        Format(value, sizeof(value), settings_.contrast * 50.0f);
        ini.SetValue("F6HDR", "ColorGradeContrast", value);
        Format(value, sizeof(value), settings_.contrastHigh * 100.0f);
        ini.SetValue("F6HDR", "ColorGradeContrastHighlights", value);
        Format(value, sizeof(value), settings_.contrastLow * 100.0f);
        ini.SetValue("F6HDR", "ColorGradeContrastShadows", value);
        Format(value, sizeof(value), settings_.saturation * 50.0f);
        ini.SetValue("F6HDR", "ColorGradeSaturation", value);
        Format(value, sizeof(value), settings_.blowout * 100.0f);
        ini.SetValue("F6HDR", "ColorGradeBlowout", value);
        Format(value, sizeof(value), settings_.lutStrength * 100.0f);
        ini.SetValue("F6HDR", "LUTStrength", value);
        const bool saved = ini.SaveFile(file_.c_str()) == SI_OK;
        if (saved) {
            filePresent_ = true;
            valid_ = true;
            dirty_ = false;
        }
        return saved;
    }

    mutable std::mutex mutex_;
    Settings settings_ = ReleaseDefaults();
    bool enabled_ = false;
    bool valid_ = true;
    bool loaded_ = false;
    bool filePresent_ = false;
    bool bridgeReady_ = false;
    bool outputPq_ = false;
    bool restartRequired_ = false;
    bool dirty_ = false;
    uint64_t generation_ = 0;
    std::filesystem::path file_;
};

inline RuntimeState& Runtime()
{
    static RuntimeState state;
    return state;
}
}
