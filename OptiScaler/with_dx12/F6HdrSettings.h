// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <charconv>
#include <cmath>
#include <string_view>

namespace f6hdr
{
// First 16 DWORDs of F6Hdr.hlsl. Defaults keep the grading stage neutral.
struct Settings {
    float peakNits = 1000, gameNits = 500, exposure = 1, saturation = 1;
    float highlights = 1, shadows = 1, contrast = 1, gamma = 2.2f;
    float strength = 1, blowout = 0, lutStrength = 1, uiNits = 300;
    float uiGamma = 2.2f, contrastHigh = 1, contrastLow = 1, filmic = 1;
};
static_assert(sizeof(Settings) == sizeof(float) * 16);

// Values shipped with the delivery profile. The menu resets items to these;
// ParseSettings() still starts from the neutral Settings defaults so a file
// missing a key keeps the old unit-test and bypass semantics.
inline Settings ReleaseDefaults()
{
    Settings s {};
    s.peakNits = 1000; s.gameNits = 500; s.uiNits = 300;
    s.gamma = 2.2f; s.uiGamma = 2.2f;
    s.filmic = 1; s.strength = 1; s.exposure = 1.10f;
    s.highlights = 1.10f; s.shadows = 1; s.contrast = 1;
    s.contrastHigh = .9f; s.contrastLow = .9f;
    s.saturation = 1; s.blowout = 0; s.lutStrength = 1;
    return s;
}

enum class Request { Disabled, Invalid, Enabled };

// A private section avoids rewriting ReShade presets or NR's input LUT.
// The getter returns nullptr for a missing key. ApplyFields keeps fields
// absent from the file at their incoming values; ParseSettings() commits as
// a unit and starts from neutral defaults.
template<class Getter> bool ApplyFields(Getter get, Settings& s)
{
    auto field = [&](const char* name, float& out, float low, float high, float divisor = 1.f) {
        const auto value = get(name);
        if (!value) return true;
        const std::string_view text(value);
        const auto end = value + text.size();
        float number = 0;
        const auto parsed = std::from_chars(value, end, number);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(number) ||
            !(number >= low && number <= high)) return false;
        out = number / divisor;
        return true;
    };
    if (!field("ToneMapPeakNits", s.peakNits, 100, 10000) ||
        !field("ToneMapGameNits", s.gameNits, 40, s.peakNits) ||
        !field("ToneMapUINits", s.uiNits, 40, s.peakNits) ||
        !field("ColorGradeExposure", s.exposure, 0.25f, 4) ||
        !field("ColorGradeSaturation", s.saturation, 0, 100, 50) ||
        !field("ColorGradeHighlights", s.highlights, 10, 100, 50) ||
        !field("ColorGradeShadows", s.shadows, 10, 100, 50) ||
        !field("ColorGradeContrast", s.contrast, 25, 75, 50) ||
        !field("ColorGradeContrastHighlights", s.contrastHigh, 70, 130, 100) ||
        !field("ColorGradeContrastShadows", s.contrastLow, 70, 130, 100) ||
        !field("ColorGradeStrength", s.strength, 0, 100, 100) ||
        !field("ColorGradeBlowout", s.blowout, 0, 100, 100) ||
        !field("NativeFilmicStrength", s.filmic, 0, 100, 100) ||
        !field("SceneGamma", s.gamma, 1.8f, 2.6f) ||
        !field("UIGamma", s.uiGamma, 1.8f, 2.6f) ||
        !field("LUTStrength", s.lutStrength, 0, 100, 100)) return false;
    if (s.gameNits > s.peakNits) s.gameNits = s.peakNits;
    if (s.uiNits > s.peakNits) s.uiNits = s.peakNits;
    return true;
}

template<class Getter> Request ParseSettings(Getter get, Settings& settings)
{
    const auto enabled = get("Enabled");
    if (!enabled || std::string_view(enabled) == "0") return Request::Disabled;
    if (std::string_view(enabled) != "1") return Request::Invalid;
    Settings s {};
    if (!ApplyFields(get, s)) return Request::Invalid;
    settings = s;
    return Request::Enabled;
}
}
