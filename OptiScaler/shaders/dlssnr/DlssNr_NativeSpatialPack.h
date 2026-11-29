#pragma once

#include "DlssNr_Spatial.h"

namespace DlssNr::Spatial
{
inline constexpr size_t NativeScenePhaseOffset = 2;
static_assert(offsetof(Constants, padding) + NativeScenePhaseOffset * sizeof(float) == 240);

inline Constants NativeSceneGuidePack(const Layout& layout, const GuideRegions& regions,
                                      float mvX, float mvY, float phaseX, float phaseY)
{
    auto constants = MakeConstants(layout, 101, regions, mvX * (float(layout.nativeW) / regions.motion.width),
                                  mvY * (float(layout.nativeH) / regions.motion.height));
    constants.padding[NativeScenePhaseOffset] = phaseX;
    constants.padding[NativeScenePhaseOffset + 1] = phaseY;
    return constants;
}
}
