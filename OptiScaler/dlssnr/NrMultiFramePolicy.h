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

inline bool ShouldSupersedeSpatialCompression(bool reconstructionEnabled,
                                              Mode requestedMode,
                                              bool vulkanGame,
                                              float workScale,
                                              bool applyModel,
                                              bool frameHeld) noexcept
{
    return reconstructionEnabled &&
           requestedMode != Mode::Off &&
           !vulkanGame &&
           workScale <= 1.001f &&
           applyModel &&
           !frameHeld;
}

// Pure stateless sizing query for feature/surface allocation before per-frame
// calibration/hold state is finalized. Does NOT advance jitter phase state.
inline FramePlan PlanExtent(const PolicyInputs& in) noexcept
{
    FramePlan p {};
    p.reconWidth = in.reconWidth;
    p.reconHeight = in.reconHeight;
    p.modelWidth = in.reconWidth;
    p.modelHeight = in.reconHeight;

    if (!in.reconstructionEnabled)
    {
        p.reason = "reconstruction-off";
        return p;
    }
    if (in.requestedMode == Mode::Off)
    {
        p.reason = "off";
        return p;
    }
    if (in.vulkanGame)
    {
        p.reason = "vulkan-deferred";
        return p;
    }
    if (in.spatialCompression)
    {
        p.reason = "edge-compression-active";
        return p;
    }
    if (in.workScale > 1.001f)
    {
        p.reason = "supersampling-active";
        return p;
    }
    if (in.calibrationPinned || in.frameHeld || !in.applyModel)
    {
        p.reason = "paused-or-held";
        return p;
    }

    const Extent ext = ComputeModelExtent(in.reconWidth, in.reconHeight, in.requestedMode);
    if (ext.width == 0u || ext.height == 0u || (ext.width == in.reconWidth && ext.height == in.reconHeight))
    {
        p.reason = "extent-too-small";
        return p;
    }

    p.active = true;
    p.mode = in.requestedMode;
    p.modelWidth = ext.width;
    p.modelHeight = ext.height;
    p.reason = ModeName(in.requestedMode);
    return p;
}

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

    // Advances jitter phase for an actual model evaluation.
    // When freezeJitter is true (calibration or frame hold), emits jitter=(0,0)
    // and records prevJitter_=(0,0) so resume computes exact modelMvDelta = curr - (0,0)
    // without referencing an unused jitter phase.
    FramePlan Step(const PolicyInputs& in, bool freezeJitter = false) noexcept
    {
        PolicyInputs sizingIn = in;
        if (freezeJitter)
        {
            sizingIn.calibrationPinned = false;
            sizingIn.frameHeld = false;
        }
        FramePlan p = PlanExtent(sizingIn);
        if (!p.active)
        {
            Reset();
            return p;
        }

        const bool continuous = hasPrev_ && !in.reset &&
                                in.contractHash != 0u && in.contractHash == prevContract_ &&
                                p.modelWidth == prevModelW_ && p.modelHeight == prevModelH_;

        if (freezeJitter)
        {
            const JitterOffset zero {};
            p.phaseIndex = continuous ? (nextPhase_ % kPhaseCount) : 0u;
            p.jitter = zero;
            p.modelMvDelta = ModelMvDeltaPixels(zero, prevJitter_, continuous);

            hasPrev_ = true;
            prevJitter_ = zero;
            prevContract_ = in.contractHash;
            prevModelW_ = p.modelWidth;
            prevModelH_ = p.modelHeight;
            return p;
        }

        const uint32_t phase = continuous ? (nextPhase_ % kPhaseCount) : 0u;
        const JitterOffset curr = JitterForPhase(phase, true);

        p.phaseIndex = phase;
        p.jitter = curr;
        p.modelMvDelta = ModelMvDeltaPixels(curr, prevJitter_, continuous);

        hasPrev_ = true;
        prevJitter_ = curr;
        prevContract_ = in.contractHash;
        prevModelW_ = p.modelWidth;
        prevModelH_ = p.modelHeight;
        nextPhase_ = (phase + 1u) % kPhaseCount;
        return p;
    }

    FramePlan Plan(const PolicyInputs& in) noexcept
    {
        if (in.calibrationPinned || in.frameHeld)
        {
            FramePlan p = PlanExtent(in);
            Reset();
            return p;
        }
        return Step(in, false);
    }

  private:
    bool hasPrev_ = false;
    uint32_t nextPhase_ = 0u;
    JitterOffset prevJitter_ {};
    uint64_t prevContract_ = 0u;
    uint32_t prevModelW_ = 0u;
    uint32_t prevModelH_ = 0u;
};

// Phase 3: API-agnostic decoupled async-NR frame policy.
enum class AsyncAction : uint32_t
{
    SyncFallback = 0, // Run normal synchronous model + ReconstructV2
    SyncBootstrap,    // First frame after reset/cut: sync seed so history is immediately valid
    ReprojectOnly,    // Async job still in flight: warp history without waiting for model
    AsyncInject       // Completed async keyframe available: warp residual via chained MV & absorb
};

struct AsyncPolicyInputs
{
    bool asyncRequested = false;
    bool asyncAvailable = false;
    bool historyValid = false;
    bool reset = false;
    bool hasCompletedSlot = false;
    bool completedMatchesContract = false;
    bool hasInFlightSlot = false;
    bool canLaunchSlot = false;
    uint32_t completedSteps = 0;
    uint32_t maxCompletedSteps = 6;
};

struct AsyncDecision
{
    AsyncAction action = AsyncAction::SyncFallback;
    bool launchNewAsync = false;
    bool discardCompleted = false;
    const char* reason = "sync";
};

inline AsyncDecision DecideAsyncFrame(const AsyncPolicyInputs& in) noexcept
{
    AsyncDecision d {};
    if (!in.asyncRequested)
    {
        d.action = AsyncAction::SyncFallback;
        d.reason = "off";
        return d;
    }
    if (!in.asyncAvailable)
    {
        d.action = AsyncAction::SyncFallback;
        d.reason = "unavailable";
        return d;
    }

    // Never run synchronous g_nr.evaluate while asyncQueue still owns g_nr.feature.
    if (in.reset || !in.historyValid)
    {
        if (in.hasCompletedSlot)
            d.discardCompleted = true;
        if (in.hasInFlightSlot)
        {
            d.action = AsyncAction::ReprojectOnly;
            d.launchNewAsync = false;
            d.reason = "draining-inflight-reset";
            return d;
        }
        d.action = AsyncAction::SyncBootstrap;
        d.launchNewAsync = false;
        d.reason = "sync-bootstrap";
        return d;
    }

    if (in.hasCompletedSlot)
    {
        if (in.completedMatchesContract && in.completedSteps >= 1u && in.completedSteps <= in.maxCompletedSteps)
        {
            d.action = AsyncAction::AsyncInject;
            d.launchNewAsync = in.canLaunchSlot;
            d.reason = "async-inject";
            return d;
        }
        d.discardCompleted = true;
    }

    d.action = AsyncAction::ReprojectOnly;
    d.launchNewAsync = !in.hasInFlightSlot && in.canLaunchSlot;
    d.reason = in.hasInFlightSlot ? "async-inflight-reproject" : "async-launch-reproject";
    return d;
}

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
