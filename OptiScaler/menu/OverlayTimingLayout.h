#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>

namespace OverlayTimingLayout
{
struct ReportSpan
{
    double startFraction;
    double lengthFraction;
};

struct Sample
{
    std::optional<ReportSpan> sameReport;
    std::optional<double> durationMs;
};

struct IntervalRow
{
    std::size_t index;
    double beginMs;
    double endMs;
};

struct DurationRow
{
    std::size_t index;
    double milliseconds;
};

template<std::size_t Count>
struct Layout
{
    std::array<IntervalRow, Count> intervals {};
    std::array<DurationRow, Count> durations {};
    std::size_t intervalCount = 0;
    std::size_t durationCount = 0;
};

template<std::size_t Count>
Layout<Count> Build(double reportMs, const std::array<Sample, Count>& samples)
{
    Layout<Count> layout;
    const bool hasReport = std::isfinite(reportMs) && reportMs > 0.0;
    constexpr double normalizedLimit = 1.0 + 8.0 * std::numeric_limits<double>::epsilon();

    for (std::size_t index = 0; index < Count; ++index)
    {
        const auto& sample = samples[index];
        if (hasReport && sample.sameReport)
        {
            const auto [start, length] = *sample.sameReport;
            const double end = start + length;
            if (start >= 0.0 && length >= 0.0 && end <= normalizedLimit)
            {
                layout.intervals[layout.intervalCount++] = {
                    index, (std::min)(start, 1.0) * reportMs, (std::min)(end, 1.0) * reportMs
                };
                continue;
            }
        }
        if (sample.durationMs && std::isfinite(*sample.durationMs) && *sample.durationMs >= 0.0)
            layout.durations[layout.durationCount++] = { index, *sample.durationMs };
    }

    std::sort(layout.intervals.begin(), layout.intervals.begin() + layout.intervalCount,
        [](const IntervalRow& lhs, const IntervalRow& rhs) {
            if (lhs.beginMs != rhs.beginMs)
                return lhs.beginMs < rhs.beginMs;
            return lhs.index < rhs.index;
        });
    return layout;
}
}
