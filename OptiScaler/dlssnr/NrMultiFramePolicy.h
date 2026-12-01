// SPDX-License-Identifier: GPL-3.0-or-later
// API-agnostic multi-frame NR policy, phase continuity tracker, and nearest-rank P50/P95 latency window.
// Shared by D3D12 (native, DX11-w-DX12, Vulkan-w-DX12) and future native Vulkan executors.
#pragma once

#include "NrJitterSchedule.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace DlssNr::MultiFrame
{

struct PolicyInputs
{
    bool reconstructionEnabled = false;
    Mode requestedMode = Mode::Off;
    bool spatialCompression = false;
    bool vulkanGame = false;
    bool calibrationPinned = false;
    bool frameHeld = false;
    bool applyModel = true;
    bool reset = false;
    float workScale = 1.0f;
    uint32_t reconWidth = 0;
    uint32_t reconHeight = 0;
    uint64_t contractHash = 0;
};

struct FramePlan
{
    bool active = false;
    Mode mode = Mode::Off;
    uint32_t reconWidth = 0;
    uint32_t reconHeight = 0;
    uint32_t modelWidth = 0;
    uint32_t modelHeight = 0;
    uint32_t phaseIndex = 0;
    JitterOffset jitter {};
    JitterOffset modelMvDelta {};
    const char* reason = "off";

    float PixelRatio() const noexcept
    {
        if (reconWidth == 0u || reconHeight == 0u) return 1.0f;
        const double reconPx = static_cast<double>(reconWidth) * static_cast<double>(reconHeight);
        const double modelPx = static_cast<double>(modelWidth) * static_cast<double>(modelHeight);
        return static_cast<float>(modelPx / reconPx);
    }
};

class PhaseTracker
{
  public:
    void Reset() noexcept
    {
        hasPrev_ = false;
        nextPhase_ = 0u;
        prevJitter_ = {};
        prevContract_ = 0u;
        prevModelW_ = 0u;
        prevModelH_ = 0u;
    }

    FramePlan Plan(const PolicyInputs& in) noexcept
    {
        FramePlan p {};
        p.reconWidth = in.reconWidth;
        p.reconHeight = in.reconHeight;
        p.modelWidth = in.reconWidth;
        p.modelHeight = in.reconHeight;

        if (!in.reconstructionEnabled)
        {
            p.reason = "reconstruction-off";
            Reset();
            return p;
        }
        if (in.requestedMode == Mode::Off)
        {
            p.reason = "off";
            Reset();
            return p;
        }
        if (in.vulkanGame)
        {
            p.reason = "vulkan-deferred";
            Reset();
            return p;
        }
        if (in.spatialCompression)
        {
            p.reason = "edge-compression-active";
            Reset();
            return p;
        }
        if (in.workScale > 1.001f)
        {
            p.reason = "supersampling-active";
            Reset();
            return p;
        }
        if (in.calibrationPinned || in.frameHeld || !in.applyModel)
        {
            p.reason = "paused-or-held";
            Reset();
            return p;
        }

        const Extent ext = ComputeModelExtent(in.reconWidth, in.reconHeight, in.requestedMode);
        if (ext.width == 0u || ext.height == 0u || (ext.width == in.reconWidth && ext.height == in.reconHeight))
        {
            p.reason = "extent-too-small";
            Reset();
            return p;
        }

        const bool continuous = hasPrev_ && !in.reset &&
                                in.contractHash != 0u && in.contractHash == prevContract_ &&
                                ext.width == prevModelW_ && ext.height == prevModelH_;
        const uint32_t phase = continuous ? (nextPhase_ % kPhaseCount) : 0u;
        const JitterOffset curr = JitterForPhase(phase, true);

        p.active = true;
        p.mode = in.requestedMode;
        p.modelWidth = ext.width;
        p.modelHeight = ext.height;
        p.phaseIndex = phase;
        p.jitter = curr;
        p.modelMvDelta = ModelMvDeltaPixels(curr, prevJitter_, continuous);
        p.reason = ModeName(in.requestedMode);

        hasPrev_ = true;
        prevJitter_ = curr;
        prevContract_ = in.contractHash;
        prevModelW_ = ext.width;
        prevModelH_ = ext.height;
        nextPhase_ = (phase + 1u) % kPhaseCount;
        return p;
    }

  private:
    bool hasPrev_ = false;
    uint32_t nextPhase_ = 0u;
    JitterOffset prevJitter_ {};
    uint64_t prevContract_ = 0u;
    uint32_t prevModelW_ = 0u;
    uint32_t prevModelH_ = 0u;
};

// Bounded nearest-rank P50/P95 latency tracker for real GPU-retired stage timings.
struct LatencySummary
{
    uint32_t samples = 0;
    double meanMs = 0.0;
    double p50Ms = 0.0;
    double p95Ms = 0.0;
};

template <size_t Capacity = 64>
class LatencyWindow
{
    static_assert(Capacity >= 8, "LatencyWindow capacity must be at least 8");

  public:
    void Clear() noexcept
    {
        count_ = 0;
        cursor_ = 0;
    }

    void Push(double ms) noexcept
    {
        if (!std::isfinite(ms) || ms < 0.0) return;
        ring_[cursor_] = ms;
        cursor_ = (cursor_ + 1u) % Capacity;
        if (count_ < Capacity) ++count_;
    }

    LatencySummary Summarize() const noexcept
    {
        LatencySummary s {};
        if (count_ == 0) return s;

        std::array<double, Capacity> sorted {};
        double sum = 0.0;
        for (size_t i = 0; i < count_; ++i)
        {
            sorted[i] = ring_[i];
            sum += ring_[i];
        }
        std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(count_));

        auto nearestRank = [&](double quantile) -> double
        {
            const size_t rank = static_cast<size_t>(std::ceil(quantile * static_cast<double>(count_)));
            const size_t idx = rank > 0 ? (std::min)(rank - 1u, count_ - 1u) : 0u;
            return sorted[idx];
        };

        s.samples = static_cast<uint32_t>(count_);
        s.meanMs = sum / static_cast<double>(count_);
        s.p50Ms = nearestRank(0.50);
        s.p95Ms = nearestRank(0.95);
        return s;
    }

  private:
    std::array<double, Capacity> ring_ {};
    size_t count_ = 0;
    size_t cursor_ = 0;
};

} // namespace DlssNr::MultiFrame
