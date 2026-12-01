#pragma once
// Numerics of the explorable plots (mobile/plot_math.py, "explorable plots" part), Qt-free.
#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace pendulum::session::plot {

using Values = std::vector<double>;

/// One curve; `x` is ascending and may be shared between curves of one recording.
struct Curve {
    std::shared_ptr<Values> x = std::make_shared<Values>();
    Values y;
    std::string label;
    bool dashed = false;
    bool wrap = false;   ///< break the line at jumps > 180 (wrapped angles)
    bool dots = false;   ///< unconnected points
    int axis = 0;        ///< 1: a second unit, labelled on the right
    double factor = 1.0; ///< drawn at y * factor (second axis); read-out and CSV keep y
};

/// Half-open index range.
struct Range {
    std::size_t begin = 0, end = 0;
    bool operator==(const Range&) const = default;
};

/// Samples with x0 <= x <= x1 plus one on each side (lines reach the edges).
Range visibleSlice(const Values& x, double x0, double x1);

/// At most two points (min, max) per pixel column; the input unchanged when it is small.
/// Only samples `r` are used.
std::pair<Values, Values> downsampleMinmax(const Values& x, const Values& y, Range r, double x0, double x1, int columns);

/// Runs of consecutive finite values, also split at wrap-around jumps.
std::vector<Range> finiteRuns(const Values& y, bool wrap = false, double jump = 180.0);

struct Extent {
    double xmin, xmax, ymin, ymax;  ///< NaN when there is no finite data
};
/// Extent of the finite data; y only over [x0, x1] when both are finite.
Extent curvesExtent(const std::vector<Curve>& curves, double x0 = std::numeric_limits<double>::quiet_NaN(),
                    double x1 = std::numeric_limits<double>::quiet_NaN());

/// [lo, hi] widened to at least `min_span` and padded on both sides.
std::pair<double, double> paddedRange(double lo, double hi, double min_span, double pad = 0.06);

/// Zoom by `factor` (> 1 zooms in) keeping `centre` in place.
std::pair<double, double> zoomRange(double lo, double hi, double factor, double centre, double min_span = 1e-9,
                                    double max_span = 1e12);

/// Largest 1, 2, 2.5 or 5 × 10ⁿ not above `v` (1 when v is not a positive number).
double niceFloor(double v);

/// Value of the sample nearest to `at` (NaN when there is none).
double valueAt(const Values& x, const Values& y, double at);

/// CSV of the curves: one shared x column when all curves share x, else an x column each.
/// Throws std::invalid_argument when there is nothing to export.
std::string curvesCsv(const std::vector<Curve>& curves, const std::string& x_name = "t_s");

/// Compact value for the read-out (4 significant digits).
std::string formatReadout(double v);

/// File-name friendly version of a title ("graph" when nothing is left).
std::string slug(const std::string& title);

}  // namespace pendulum::session::plot
