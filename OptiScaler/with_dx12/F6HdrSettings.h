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

enum class Request { Disabled, Invalid, Enabled };

// A private section avoids rewriting ReShade presets or NR's input LUT.
// The getter returns nullptr for a missing key. Settings commit as a unit.
template<class Getter> Request ParseSettings(Getter get, Settings& settings)
{
    const auto enabled = get("Enabled");
    if (!enabled || std::string_view(enabled) == "0") return Request::Disabled;
    if (std::string_view(enabled) != "1") return Request::Invalid;
    Settings s {};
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
        !field("LUTStrength", s.lutStrength, 0, 100, 100)) return Request::Invalid;
    if (s.gameNits > s.peakNits) s.gameNits = s.peakNits;
    if (s.uiNits > s.peakNits) s.uiNits = s.peakNits;
    settings = s;
    return Request::Enabled;
}
}
