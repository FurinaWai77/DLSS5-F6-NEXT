// SPDX-License-Identifier: GPL-3.0-or-later
// API-agnostic sub-pixel jitter schedule and grid sizing for Multi-Frame NR Reconstruction.
// Decouples uniform per-frame NR model evaluation resolution from full-resolution spatiotemporal
// reconstruction (Yang et al. 2009 Amortized Supersampling; Kopf et al. 2007 JBU).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace DlssNr::MultiFrame
{

enum class Mode : uint32_t
{
    Off = 0,           // 1:1 model grid == reconstruction grid (no sub-res amortization)
    Balanced2x = 1,    // ~50% model pixels (0.707x/axis), 4-phase balanced sub-pixel accumulation
    Performance3x = 2, // ~33% model pixels (0.577x/axis), 4-phase balanced sub-pixel accumulation
    Ultra4x = 3,       //  25% model pixels (0.500x/axis), exact 2x2 center-hitting 4-phase accumulation
};

inline constexpr uint32_t kModeCount = 4u;
inline constexpr uint32_t kSwinWindowGrid = 16u;
inline constexpr uint32_t kMinModelExtent = 64u;
inline constexpr uint32_t kPhaseCount = 4u;

inline Mode ClampMode(uint32_t raw) noexcept
{
    return raw < kModeCount ? static_cast<Mode>(raw) : Mode::Off;
}

inline const char* ModeName(Mode mode) noexcept
{
    switch (mode)
    {
    case Mode::Balanced2x:    return "balanced-2x";
    case Mode::Performance3x: return "performance-3x";
    case Mode::Ultra4x:       return "ultra-4x";
    default:                  return "off";
    }
}

// Per-axis scale factor applied to the reconstruction grid to form the amortized model grid.
// Area ratio = ScaleFactor(m)^2: 1.0, 0.50, 0.333, 0.25.
inline float ScaleFactor(Mode mode) noexcept
{
    switch (mode)
    {
    case Mode::Balanced2x:    return 0.70710678f; // 1 / sqrt(2) -> 50% pixels
    case Mode::Performance3x: return 0.57735027f; // 1 / sqrt(3) -> 33% pixels
    case Mode::Ultra4x:       return 0.50000000f; // 1 / 2       -> 25% pixels
    default:                  return 1.0f;
    }
}

struct Extent
{
    uint32_t width = 0;
    uint32_t height = 0;
    bool operator==(const Extent&) const = default;
};

// Aligns a scaled axis to nvngx_dlssnr's 16-pixel Swin attention window without exceeding recon.
inline uint32_t AlignModelAxis(uint32_t scaled, uint32_t recon) noexcept
{
    if (recon == 0u) return 0u;
    if (scaled >= recon) return recon;
    uint32_t aligned = ((scaled + (kSwinWindowGrid / 2u)) / kSwinWindowGrid) * kSwinWindowGrid;
    aligned = (std::max)(aligned, kMinModelExtent);
    if (aligned > recon)
        aligned = (recon / kSwinWindowGrid) * kSwinWindowGrid;
    return aligned >= kMinModelExtent ? aligned : recon;
}

inline Extent ComputeModelExtent(uint32_t reconWidth, uint32_t reconHeight, Mode mode) noexcept
{
    if (mode == Mode::Off || reconWidth < kMinModelExtent * 2u || reconHeight < kMinModelExtent * 2u)
        return { reconWidth, reconHeight };

    const float s = ScaleFactor(mode);
    const uint32_t rawW = static_cast<uint32_t>(static_cast<float>(reconWidth) * s + 0.5f);
    const uint32_t rawH = static_cast<uint32_t>(static_cast<float>(reconHeight) * s + 0.5f);
    const uint32_t w = AlignModelAxis(rawW, reconWidth);
    const uint32_t h = AlignModelAxis(rawH, reconHeight);

    // Require genuine area reduction; otherwise stay 1:1 to avoid useless resampling.
    if (w >= reconWidth && h >= reconHeight)
        return { reconWidth, reconHeight };
    return { w, h };
}

struct JitterOffset
{
    float x = 0.0f; // model-grid texels in [-0.5, 0.5)
    float y = 0.0f;
};

// Zero-centroid 4-phase diagonal sub-pixel sequence in model-grid texels.
// Properties:
//   1. Every 2 consecutive frames sum to (0, 0) (zero centroid drift even under fast anti-lag).
//   2. Every 4 consecutive frames cover all 4 quadrants symmetrically.
//   3. At Ultra4x (2:1 per axis), each phase hits one of the 4 full-res pixel centers at distance 0.0.
//   4. Frame-to-frame jump <= 0.5 model texel, keeping nvngx_dlssnr's internal history stable.
inline constexpr std::array<JitterOffset, kPhaseCount> kPhaseTable = {{
    { -0.25f, -0.25f },
    { +0.25f, +0.25f },
    { +0.25f, -0.25f },
    { -0.25f, +0.25f },
}};

inline JitterOffset JitterForPhase(uint32_t phaseIndex, bool active) noexcept
{
    if (!active) return { 0.0f, 0.0f };
    return kPhaseTable[phaseIndex % kPhaseCount];
}

// Returns the motion-vector delta (in canonical model pixels, prev_q - curr_q) needed to keep
// nvngx_dlssnr's internal temporal history aligned across jittered sub-pixel frames:
//   q_curr = u_world * modelSize - 0.5 - j_curr
//   q_prev = u_world * modelSize - 0.5 - j_prev
//   => q_prev - q_curr = j_curr - j_prev.
inline JitterOffset ModelMvDeltaPixels(JitterOffset curr, JitterOffset prev, bool continuous) noexcept
{
    if (!continuous) return { 0.0f, 0.0f };
    return { curr.x - prev.x, curr.y - prev.y };
}

} // namespace DlssNr::MultiFrame
