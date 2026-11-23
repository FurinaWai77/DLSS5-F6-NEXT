#pragma once

// Model IDs from wilsjo2 v0.9.0, 4016cd4b08903cd4d658840620ba52c1580a98ec.
// Preserve the requested ID in feature/history keys; only NGX receives preset 1.
namespace DlssNr::Nvfp4
{
inline constexpr unsigned ModelANvfp4 = 4, ModelTwoTriple = 15, ModelTwoDouble = 16;
constexpr bool IsPassInOne(unsigned preset) { return preset == ModelTwoTriple || preset == ModelTwoDouble; }
constexpr bool IsKnown(unsigned preset) { return preset == ModelANvfp4 || IsPassInOne(preset); }
constexpr bool IsNvfp4(unsigned preset) { return preset >= ModelANvfp4; }
constexpr unsigned WeightSet(unsigned preset) { return IsPassInOne(preset) ? preset - 3 : 0; }
constexpr unsigned RuntimePreset(unsigned preset) { return IsNvfp4(preset) ? 1u : preset; }
inline constexpr unsigned ModelValues[] = { 0, 1, 2, ModelANvfp4, ModelTwoDouble, ModelTwoTriple };
}
