// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>

namespace DlssNr::MotionJitterCancellation
{
struct State
{
    bool prevValid = false;
    float prevX = 0.0f, prevY = 0.0f;
    uint64_t prevSerial = 0, prevOwner0 = 0, prevOwner1 = 0;
    uint32_t prevMotionW = 0, prevMotionH = 0;

    void Reset() noexcept { *this = {}; }
};

struct Result
{
    bool active = false;
    float rawOffsetX = 0.0f, rawOffsetY = 0.0f;
};

// Removes NGX MVJittered frame-to-frame jitter delta (J_prev - J_curr) in raw MV units
// before nvngx_dlssnr.dll evaluates:
//   (rawMV + rawOffset) * decodedScale = rawMV * decodedScale + (J_curr - J_prev)
// Only active for consecutive, non-reset native scene frames with valid finite jitter and scale.
inline Result Compute(State& state, bool mvJitterKnown, bool mvJittered, bool pictureMotion,
                      bool currJitterKnown, float currJitterX, float currJitterY,
                      bool reset, float decodedScaleX, float decodedScaleY,
                      uint64_t serial, uint64_t owner0, uint64_t owner1,
                      uint32_t motionW, uint32_t motionH) noexcept
{
    const bool currValid = currJitterKnown && std::isfinite(currJitterX) && std::isfinite(currJitterY) &&
                           std::abs(currJitterX) <= 0.5f && std::abs(currJitterY) <= 0.5f;
    const bool consecutive = (serial == 0 || state.prevSerial == 0 || serial == state.prevSerial + 1);
    const bool continuous = !reset && state.prevValid && consecutive &&
                            owner0 == state.prevOwner0 && owner1 == state.prevOwner1 &&
                            motionW == state.prevMotionW && motionH == state.prevMotionH;

    Result out {};
    if (mvJitterKnown && mvJittered && !pictureMotion && currValid && continuous &&
        std::isfinite(decodedScaleX) && std::isfinite(decodedScaleY) &&
        decodedScaleX != 0.0f && decodedScaleY != 0.0f)
    {
        const float dx = (currJitterX - state.prevX) / decodedScaleX;
        const float dy = (currJitterY - state.prevY) / decodedScaleY;
        if (std::isfinite(dx) && std::isfinite(dy))
        {
            out.active = true;
            out.rawOffsetX = dx;
            out.rawOffsetY = dy;
        }
    }

    if (currValid && !pictureMotion)
    {
        state.prevValid = true;
        state.prevX = currJitterX;
        state.prevY = currJitterY;
        state.prevSerial = serial;
        state.prevOwner0 = owner0;
        state.prevOwner1 = owner1;
        state.prevMotionW = motionW;
        state.prevMotionH = motionH;
    }
    else
    {
        state.Reset();
    }
    return out;
}
} // namespace DlssNr::MotionJitterCancellation
