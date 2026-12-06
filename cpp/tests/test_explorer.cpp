// Graph explorer: numerics against mobile/plot_math.py, behaviour (mobile/plot_view.py) and
// the long recording.
#include <gtest/gtest.h>

#include <cmath>

#include "pendulum/session/explorer.hpp"
#include "pendulum/simulation/recording.hpp"
#include "reference.hpp"

using namespace pendulum;
using namespace pendulum::session;
using reference::json;
using reference::number;

namespace {
plot::Values values(const json& v) {
    plot::Values out;
    for (const auto& x : v) out.push_back(number(x));
    return out;
}

void expectClose(const plot::Values& a, const plot::Values& e, const reference::Tolerance& tol) {
    ASSERT_EQ(a.size(), e.size());
    for (std::size_t i = 0; i < a.size(); ++i) EXPECT_TRUE(tol.close(a[i], e[i])) << i << ": " << a[i] << " " << e[i];
}

plot::Curve curve(plot::Values x, plot::Values y, std::string label = "") {
    plot::Curve c;
    c.x = std::make_shared<plot::Values>(std::move(x));
    c.y = std::move(y);
    c.label = std::move(label);
    return c;
}

/// A ramp y = t, sampled every 0.1 s up to `end`.
plot::Curve ramp(double end) {
    plot::Values t;
    for (int i = 0; i <= static_cast<int>(std::lround(end * 10)); ++i) t.push_back(i / 10.0);
    return curve(t, t, "ramp");
}

/// Live explorer over a 30 s ramp, 10 s window, plot 1000 × 500 px.
Explorer liveRamp() {
    Explorer e;
    e.openLive(10.0, 1.0);
    e.setPlotSize(1000, 500);
    e.curves() = {ramp(30.0)};
    e.follow();
    return e;
}

void grow(Explorer& e, double end) {
    e.curves() = {ramp(end)};
    e.follow();
}

void swipe(Explorer& e, double x0, double x1, double y, double t = 100.0) {
    e.touches({{1, x0, y}}, t);
    e.touches({{1, x1, y}}, t + 0.1);
    e.touches({}, t + 0.2);
}

void tapAt(Explorer& e, double x, double y, double t) {
    e.touches({{1, x, y}}, t);
    e.touches({}, t + 0.05);
}
}  // namespace

TEST(Plot, MatchesPythonNumerics) {
    const json data = reference::load("plot");
    const reference::Tolerance tol(data);
    const auto x = values(data.at("x")), y = values(data.at("y")), wrapped = values(data.at("wrapped"));
    for (const auto& s : data.at("slices")) {
        const auto r = plot::visibleSlice(x, number(s[0]), number(s[1]));
        EXPECT_EQ(r.begin, s[2][0].get<std::size_t>());
        EXPECT_EQ(r.end, s[2][1].get<std::size_t>());
    }
    for (const auto& d : data.at("downsample")) {
        const double x0 = number(d.at("x0")), x1 = number(d.at("x1"));
        const auto got = plot::downsampleMinmax(x, y, plot::visibleSlice(x, x0, x1), x0, x1, d.at("columns").get<int>());
        expectClose(got.first, values(d.at("x")), tol);
        expectClose(got.second, values(d.at("y")), tol);
    }
    for (const auto& c : data.at("finite_runs")) {
        const auto got = plot::finiteRuns(wrapped, c.at("wrap").get<bool>());
        ASSERT_EQ(got.size(), c.at("runs").size());
        for (std::size_t i = 0; i < got.size(); ++i) {
            EXPECT_EQ(got[i].begin, c.at("runs")[i][0].get<std::size_t>());
            EXPECT_EQ(got[i].end, c.at("runs")[i][1].get<std::size_t>());
        }
    }
    for (const auto& c : data.at("padded")) {
        const auto [lo, hi] = plot::paddedRange(number(c[0]), number(c[1]), number(c[2]));
        EXPECT_TRUE(tol.close(lo, number(c[3][0])) && tol.close(hi, number(c[3][1])));
    }
    for (const auto& c : data.at("zoom")) {
        const auto [lo, hi] = plot::zoomRange(number(c[0]), number(c[1]), number(c[2]), number(c[3]), 1e-6);
        EXPECT_TRUE(tol.close(lo, number(c[4][0])) && tol.close(hi, number(c[4][1])));
    }
    for (const auto& c : data.at("value_at")) EXPECT_TRUE(tol.close(plot::valueAt(x, y, number(c[0])), number(c[1])));
}

TEST(Plot, CsvMatchesPython) {
    const json data = reference::load("plot");
    const auto x = values(data.at("x")), y = values(data.at("y")), wrapped = values(data.at("wrapped"));
    const auto part = [](const plot::Values& v, int a, int b) { return plot::Values(v.begin() + a, v.begin() + b); };
    const auto a = curve(part(x, 0, 5), part(y, 0, 5), "θ1");
    const auto b = curve(part(x, 0, 5), part(wrapped, 0, 5), "force, N");
    const auto c = curve(part(x, 16, 19), part(y, 16, 19));
    EXPECT_EQ(plot::curvesCsv({a, b}), data.at("csv").at("shared").get<std::string>());
    EXPECT_EQ(plot::curvesCsv({a, c}), data.at("csv").at("separate").get<std::string>());
    EXPECT_THROW(plot::curvesCsv({}), std::invalid_argument);
}

TEST(Plot, ReadoutAndFileNames) {
    EXPECT_EQ(plot::formatReadout(0.0), "0");
    EXPECT_EQ(plot::formatReadout(1.5), "1.5");
    EXPECT_EQ(plot::formatReadout(-0.012345), "-0.01235");
    EXPECT_EQ(plot::formatReadout(12345.6), "12346");
    EXPECT_EQ(plot::formatReadout(NAN), "–");
    EXPECT_EQ(plot::slug("Angle θ1 (deg)"), "angle_1_deg");
    EXPECT_EQ(plot::slug("θ"), "graph");
}

TEST(Explorer, FollowsTheRunAndFreezes) {
    auto e = liveRamp();
    EXPECT_DOUBLE_EQ(e.view().x0, 20.0);
    EXPECT_DOUBLE_EQ(e.view().x1, 30.0);
    grow(e, 40.0);
    EXPECT_DOUBLE_EQ(e.view().x1, 40.0);
    e.setLive(false);
    grow(e, 50.0);
    EXPECT_DOUBLE_EQ(e.view().x1, 40.0);  // frozen
    e.now();                              // end of the recording, same span
    EXPECT_DOUBLE_EQ(e.view().x0, 40.0);
    EXPECT_DOUBLE_EQ(e.view().x1, 50.0);
    e.setLive(true);
    grow(e, 60.0);
    EXPECT_DOUBLE_EQ(e.view().x1, 60.0);
}

TEST(Explorer, ScrollKeepsTheLookBackOffset) {
    auto e = liveRamp();
    swipe(e, 100, 600, 200);  // scroll off: the right edge stays at now
    EXPECT_NEAR(e.view().x1, 30.0, 1e-9);
    e.setScroll(true);
    swipe(e, 100, 600, 200, 200.0);  // half the width right: 5 s back
    EXPECT_NEAR(e.view().x1, 25.0, 1e-9);
    grow(e, 40.0);
    EXPECT_NEAR(e.view().x1, 35.0, 1e-9);  // keeps 5 s behind
    e.now();
    EXPECT_NEAR(e.view().x1, 40.0, 1e-9);
}

TEST(Explorer, PanWhenFrozen) {
    auto e = liveRamp();
    e.setLive(false);
    const View before = e.view();
    swipe(e, 500, 400, 200);
    EXPECT_NEAR(e.view().x0, before.x0 + 1.0, 1e-9);
    EXPECT_NEAR(e.view().y0, before.y0, 1e-9);
}

TEST(Explorer, PinchZoomsPerAxisAroundTheFingers) {
    auto e = liveRamp();
    e.setLive(false);
    const View before = e.view();
    // sideways pinch: fingers 200 px apart, then 400 px, same midpoint
    e.touches({{1, 400, 250}, {2, 600, 250}}, 1.0);
    e.touches({{1, 300, 250}, {2, 700, 250}}, 1.1);
    e.touches({}, 1.2);
    EXPECT_NEAR(e.view().x1 - e.view().x0, (before.x1 - before.x0) / 2, 1e-9);
    EXPECT_NEAR(e.toX(500), 0.5 * (before.x0 + before.x1), 1e-9);  // the midpoint stays put
    EXPECT_NEAR(e.view().y1 - e.view().y0, before.y1 - before.y0, 1e-9);  // values untouched
    EXPECT_FALSE(e.cursor());                                            // a pinch is no tap
}

TEST(Explorer, ZoomIsKeptWhileFollowing) {
    auto e = liveRamp();
    e.zoom(2.0, 1.0, 1000, 250);  // wheel at the right edge
    EXPECT_NEAR(e.view().x1 - e.view().x0, 5.0, 1e-9);
    const double ylo = e.view().y0;
    grow(e, 45.0);
    EXPECT_NEAR(e.view().x1, 45.0, 1e-9);
    EXPECT_NEAR(e.view().x1 - e.view().x0, 5.0, 1e-9);
    EXPECT_NEAR(e.view().y0, ylo, 1e-9);  // the value range is kept too
    e.fit();                              // everything recorded, still live
    EXPECT_NEAR(e.view().x0, 0.0, 1e-9);
    grow(e, 50.0);
    EXPECT_NEAR(e.view().x1, 50.0, 1e-9);
}

TEST(Explorer, TapReadsAndDoubleTapRestores) {
    auto e = liveRamp();
    e.setLive(false);
    tapAt(e, 500, 250, 10.0);
    ASSERT_TRUE(e.cursor());
    EXPECT_NEAR(*e.cursor(), 25.0, 1e-9);
    tapAt(e, 502, 251, 10.2);  // second tap soon and close: fit
    EXPECT_FALSE(e.cursor());
    EXPECT_TRUE(e.fitted());
    EXPECT_NEAR(e.view().x0, 0.0, 1e-9);
    tapAt(e, 100, 100, 20.0);
    tapAt(e, 600, 100, 20.1);  // far apart: two single taps
    EXPECT_TRUE(e.cursor());
}

TEST(Explorer, StaticCurvesKeepReferenceLinesInView) {
    Explorer e;
    e.openStatic({ramp(2.0)}, {-5.0, 5.0}, 0.1);
    e.setPlotSize(800, 400);
    EXPECT_FALSE(e.canFollow());
    EXPECT_LE(e.view().y0, -5.0);
    EXPECT_GE(e.view().y1, 5.0);
    e.setLive(true);  // no effect
    EXPECT_FALSE(e.live());
}

TEST(Explorer, SecondUnitGetsItsOwnScale) {
    auto angle = curve({0, 1, 2}, {10, -15, 2}, "angle");
    auto cart = curve({0, 1, 2}, {0.0, 0.1, 0.05}, "x");
    cart.axis = 1;
    Explorer e;
    e.openStatic({angle, cart}, {}, 1.0);
    ASSERT_TRUE(e.rightFactor());
    EXPECT_DOUBLE_EQ(*e.rightFactor(), 100.0);  // 15 / 0.1 = 150 → 100
    EXPECT_GE(e.view().y1, 10.0);               // the cart curve (0.1 × 100) fits too
    EXPECT_DOUBLE_EQ(e.curves()[1].y[1], 0.1);  // data unchanged
    EXPECT_DOUBLE_EQ(plot::niceFloor(0.03), 0.025);
    EXPECT_DOUBLE_EQ(plot::niceFloor(7.0), 5.0);
}

TEST(Recording, KeepsTheNewestRowsInChunks) {
    Recording r(2 * Recording::kChunkRows);
    TelemetryRow row{};
    const std::size_t total = 3 * Recording::kChunkRows + 7;
    for (std::size_t i = 0; i < total; ++i) {
        row[kT] = 0.005 * static_cast<double>(i);
        row[kTheta1] = static_cast<double>(i % 100);
        r.append(row);
    }
    EXPECT_EQ(r.end(), total);
    EXPECT_EQ(r.first(), 2 * Recording::kChunkRows);
    std::vector<std::vector<double>> out;
    EXPECT_EQ(r.read(0, {kT, kTheta1}, out), r.first());
    ASSERT_EQ(out[0].size(), r.size());
    EXPECT_DOUBLE_EQ(out[0].back(), 0.005 * static_cast<double>(total - 1));
    EXPECT_DOUBLE_EQ(out[1].front(), static_cast<double>(r.first() % 100));
    r.read(r.end() - 1, {kT, kTheta1}, out);  // appends
    EXPECT_EQ(out[0].size(), r.size() + 1);
    r.clear();
    EXPECT_EQ(r.size(), 0u);
}

TEST(Explorer, ShortRunStartsAtZeroNotNegativeTime) {
    Explorer e;
    e.openLive(10.0, 1.0);
    e.setPlotSize(1000, 500);
    e.curves() = {ramp(3.0)};  // 3 s of data, 10 s window
    e.follow();
    EXPECT_DOUBLE_EQ(e.view().x0, 0.0);
    EXPECT_DOUBLE_EQ(e.view().x1, 3.0);
    grow(e, 25.0);  // longer than the window: the window slides again
    EXPECT_DOUBLE_EQ(e.view().x0, 15.0);
}
