#include "../OverlayTimingLayout.h"

#include <cstdlib>
#include <iostream>
#include <string_view>

using OverlayTimingLayout::Build;
using OverlayTimingLayout::ReportSpan;
using OverlayTimingLayout::Sample;

static void Check(bool condition, std::string_view message)
{
    if (!condition)
    {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

int main()
{
    const std::array samples {
        Sample { .sameReport = ReportSpan{0.5, 0.25} },
        Sample { .sameReport = ReportSpan{0.0, 0.5} },
        Sample { .durationMs = 30.0 },
        Sample { .sameReport = ReportSpan{0.25, 0.75} },
        Sample { .sameReport = ReportSpan{0.0, 0.25} },
        Sample { .sameReport = ReportSpan{0.5, 0.0} },
        Sample { .sameReport = ReportSpan{0.75, 0.5}, .durationMs = 4.0 },
        Sample { .sameReport = ReportSpan{1.0, 0.0} },
    };
    const auto layout = Build(16.0, samples);
    Check(layout.intervalCount == 6 && layout.durationCount == 2, "Split intervals and independent durations");
    const auto& rows = layout.intervals;
    Check(rows[0].index == 1 && rows[1].index == 4 && rows[0].beginMs == 0.0 && rows[1].beginMs == 0.0,
        "A real zero start is valid and equal starts keep input order");
    Check(rows[2].index == 3 && rows[3].index == 0 && rows[4].index == 5 && rows[5].index == 7,
        "Sort out-of-order reports by start, with stable ties");
    Check(rows[0].endMs == 8.0 && rows[1].endMs == 4.0 && rows[2].beginMs == 4.0 && rows[2].endMs == 16.0 &&
        rows[3].beginMs == 8.0 && rows[3].endMs == 12.0, "Overlapping intervals preserve both endpoints and scale");
    Check(rows[4].beginMs == 8.0 && rows[4].endMs == 8.0 && rows[5].beginMs == 16.0 && rows[5].endMs == 16.0,
        "Instantaneous events do not gain duration, including at the right edge");
    Check(layout.durations[0].index == 2 && layout.durations[0].milliseconds == 30.0,
        "Unknown start stays separate, even for a duration longer than the report");
    Check(layout.durations[1].index == 6 && layout.durations[1].milliseconds == 4.0,
        "A span crossing the report boundary keeps only an independently measured duration");

    const std::array association {
        Sample { .durationMs = 7.0 },
        Sample { .sameReport = ReportSpan{0.25, 0.125}, .durationMs = 12.0 },
    };
    const auto report = Build(16.0, association);
    Check(report.intervalCount == 1 && report.intervals[0].index == 1 && report.intervals[0].beginMs == 4.0 &&
        report.intervals[0].endMs == 6.0, "Calibrated endpoints take precedence over a fallback duration");
    Check(report.durationCount == 1 && report.durations[0].index == 0 && report.durations[0].milliseconds == 7.0,
        "A duration from another frame stays unplaced even when it would fit inside this report");
    const auto noReport = Build(0.0, association);
    Check(noReport.intervalCount == 0 && noReport.durationCount == 2 && noReport.durations[1].milliseconds == 12.0,
        "Without a report scale, preserve independent measurements only");

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto invalid = Build(16.0, std::array {
        Sample { .sameReport = ReportSpan{nan, 0.0}, .durationMs = nan },
        Sample { .sameReport = ReportSpan{-0.1, 0.5}, .durationMs = -1.0 },
        Sample { .sameReport = ReportSpan{0.5, -0.1}, .durationMs = 0.0 },
        Sample { .sameReport = ReportSpan{1e12, 0.0} },
    });
    Check(invalid.intervalCount == 0 && invalid.durationCount == 1 && invalid.durations[0].milliseconds == 0.0,
        "Reject malformed endpoints and durations without treating a measured zero as missing");
    const auto roundoff = Build(0.5, std::array {
        Sample { .sameReport = ReportSpan{0.75, 0.25 + std::numeric_limits<double>::epsilon()} },
    });
    Check(roundoff.intervalCount == 1 && roundoff.intervals[0].endMs == 0.5,
        "Allow floating-point roundoff at the report edge without extending the axis");

    const std::array mixed {
        Sample { .sameReport = ReportSpan{0.25, 0.5} }, Sample { .durationMs = 1.0 },
        Sample { .sameReport = ReportSpan{0.5, 0.1} }, Sample { .durationMs = 8.0 }, Sample {},
    };
    auto anchored = Build(20.0, mixed);
    Check(PlaceEstimates(anchored, 20.0, 0, std::array<std::size_t, 3>{1, 2, 3}, 4) == 20.0 &&
        anchored.intervalCount == 4, "Place independent stages without dropping measured stages");
    Check(anchored.intervals[1].estimated && anchored.intervals[1].beginMs == 9.0 &&
        !anchored.intervals[2].estimated && anchored.intervals[2].beginMs == 10.0 &&
        anchored.intervals[3].beginMs == 12.0 && anchored.intervals[3].endMs == 20.0,
        "Anchor estimates on either side of the measured SR without shifting its endpoints");
    auto fallback = Build(0.0, mixed);
    Check(PlaceEstimates(fallback, 5.0, 0, std::array<std::size_t, 3>{3, 1, 2}, 4) == 9.0 &&
        fallback.intervalCount == 2 && fallback.intervals[0].index == 3 && fallback.intervals[1].beginMs == 8.0,
        "Without Reflex allow pre-SR NR and extend the scale rather than clipping its duration");
    auto sourceOnly = Build(0.0, std::array { Sample { .durationMs = 3.0 }, Sample {},
        Sample { .durationMs = 2.0 }, Sample { .durationMs = 5.0 }, Sample { .durationMs = 1.0 } });
    const auto sourceAxis = PlaceEstimates(sourceOnly, 16.0, 1, std::array<std::size_t, 3>{2, 3, 4}, 0);
    Check(sourceAxis == 16.0 && sourceOnly.intervalCount == 4 && sourceOnly.intervals[0].beginMs == 0.0 &&
        sourceOnly.intervals[0].endMs == 3.0 && sourceOnly.intervals[3].beginMs == 15.0 &&
        sourceOnly.intervals[3].endMs == 16.0 && sourceOnly.intervals[3].estimated,
        "Source simulation and completed endpoint reconstruction still have distinct bars without driver telemetry");

    const auto pinned = OverlayTimingLayout::PinDisplayIntervals(anchored, 2, 0);
    Check(pinned.first == &anchored.intervals[2] && pinned.last == &anchored.intervals[0],
        "Pin the display endpoints independently of the chronological order");
    Check(pinned.middleCount == 2 && pinned.middle[0] == &anchored.intervals[1] && pinned.middle[1] == &anchored.intervals[3],
        "Leave the middle rows chronological, including estimated intervals");
    Check(pinned.first->beginMs == 10.0 && pinned.last->beginMs == 5.0 && pinned.last->endMs == 15.0 &&
        pinned.middle[0]->estimated && pinned.middle[0]->beginMs == 9.0,
        "Display ordering does not shift measured or estimated endpoints on the shared axis");
    const auto missing = OverlayTimingLayout::PinDisplayIntervals(sourceOnly, 1, 4);
    Check(!missing.first && missing.last == &sourceOnly.intervals[3] && missing.middleCount == sourceOnly.intervalCount - 1,
        "A missing first interval does not acquire a fabricated bar or displace the last interval");
    std::cout << "OverlayTimingLayout: 20 checks passed\n";
}
