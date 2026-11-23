#pragma once
#include <dlssnr/PassLimits.h>
#include <array>
#include <optional>

template<class T> struct NrOption
{
    std::optional<T> configured;
    T fallback {};
    T value_or_default() const { return configured.value_or(fallback); }
    T value_or(T other) const { return configured.value_or(other); }
    T value() const { return configured.value(); }
    bool has_value() const { return configured.has_value(); }
    NrOption& operator=(T value) { configured = value; return *this; }
};
struct Config
{
    NrOption<unsigned> DlssNrPreset, DlssNrStyle, DlssNrPass2Preset, DlssNrPass2Style,
                       DlssNrPass3Preset, DlssNrPass3Style;
    NrOption<float> DlssNrIntensity {{}, 1}, DlssNrLocalStructure {{}, 1}, DlssNrLocalTone {{}, 1},
                    DlssNrSkinStructure {{}, 1};
    NrOption<bool> DlssNrAutoMask {{}, true};
    NrOption<float> DlssNrPass2Intensity, DlssNrPass2LocalStructure, DlssNrPass2LocalTone, DlssNrPass2SkinStructure,
                    DlssNrPass3Intensity, DlssNrPass3LocalStructure, DlssNrPass3LocalTone, DlssNrPass3SkinStructure;
    NrOption<bool> DlssNrPass2AutoMask, DlssNrPass3AutoMask;
    struct Pass
    {
        NrOption<unsigned> preset, style;
        NrOption<float> intensity, structure, tone, skin;
        NrOption<bool> autoMask;
    };
    std::array<Pass, DlssNr::MaxPassCount - 3> DlssNrExtraPasses;
};
