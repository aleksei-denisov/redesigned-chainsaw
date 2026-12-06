#include "pendulum/session/explorer.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace pendulum::session {

namespace {
const Touch* find(const std::vector<Touch>& list, int id) {
    for (const auto& t : list)
        if (t.id == id) return &t;
    return nullptr;
}

/// The same finger set (up to two fingers matter).
bool sameFingers(const std::vector<Touch>& a, const std::vector<Touch>& b) {
    const std::size_t n = std::min<std::size_t>(a.size(), 2);
    if (n != std::min<std::size_t>(b.size(), 2)) return false;
    for (std::size_t i = 0; i < n; ++i)
        if (!find(b, a[i].id)) return false;
    return true;
}
}  // namespace

void Explorer::openLive(double window_s, double min_y_span) {
    *this = Explorer{};
    can_follow_ = live_ = true;
    window_s_ = window_s;
    live_span_ = window_s;
    min_y_span_ = min_y_span;
}

void Explorer::openStatic(std::vector<plot::Curve> curves, std::vector<double> hlines, double min_y_span) {
    const double w = width_, h = height_;
    *this = Explorer{};
    width_ = w;
    height_ = h;
    curves_ = std::move(curves);
    hlines_ = std::move(hlines);
    min_y_span_ = min_y_span;
    balanceAxes();
}

void Explorer::balanceAxes() {
    double largest[2] = {0.0, 0.0};
    bool second = false;
    for (const auto& c : curves_) {
        const int a = c.axis ? 1 : 0;
        second = second || a;
        for (double y : c.y)
            if (std::isfinite(y)) largest[a] = std::max(largest[a], std::abs(y));
    }
    if (!second) return;
    const double factor = largest[0] > 0 && largest[1] > 0 ? plot::niceFloor(largest[0] / largest[1]) : 1.0;
    for (auto& c : curves_)
        if (c.axis) c.factor = factor;
}

std::optional<double> Explorer::rightFactor() const {
    for (const auto& c : curves_)
        if (c.axis) return c.factor;
    return std::nullopt;
}

void Explorer::setPlotSize(double width, double height) {
    width_ = std::max(width, 1.0);
    height_ = std::max(height, 1.0);
}

View Explorer::fittedView() const {
    const auto e = plot::curvesExtent(curves_);
    View v;
    if (std::isfinite(e.xmin) && std::isfinite(e.xmax)) {
        v.x0 = e.xmin;
        v.x1 = e.xmax;
    }
    if (v.x1 <= v.x0) {
        v.x0 -= 0.5;
        v.x1 = v.x0 + 1.0;
    }
    std::tie(v.y0, v.y1) = plot::paddedRange(e.ymin, e.ymax, min_y_span_);
    for (double y : hlines_) {
        v.y0 = std::min(v.y0, y);
        v.y1 = std::max(v.y1, y);
    }
    return v;
}

View Explorer::view() const { return view_ ? *view_ : fittedView(); }

View Explorer::withFittedY(double x0, double x1) const {
    if (x1 <= x0) x1 = x0 + 1.0;
    const auto e = plot::curvesExtent(curves_, x0, x1);
    const auto [y0, y1] = plot::paddedRange(e.ymin, e.ymax, min_y_span_);
    return {x0, x1, y0, y1};
}

void Explorer::follow() {
    if (!live_) return;
    if (!live_y_) balanceAxes();
    const auto e = plot::curvesExtent(curves_, 0.0, 0.0);  // x extent only (cheap)
    if (!std::isfinite(e.xmax)) {
        view_.reset();
        return;
    }
    const double x1 = e.xmax - live_offset_;
    // never before the first sample: a run shorter than the window shows 0 .. now, not negative time
    const double x0 = live_span_ ? std::max(x1 - *live_span_, e.xmin) : e.xmin;
    if (live_y_)
        view_ = View{x0, x1 > x0 ? x1 : x0 + 1.0, live_y_->first, live_y_->second};
    else
        view_ = withFittedY(x0, x1);
}

void Explorer::setLive(bool on) {
    if (!can_follow_ || on == live_) return;
    if (!on) view_ = view();  // freeze what is shown
    live_ = on;
    follow();
}

void Explorer::fit() {
    cursor_.reset();
    if (live_) {
        live_span_.reset();
        live_y_.reset();
        live_offset_ = 0.0;
        follow();
    } else {
        balanceAxes();
        view_.reset();
    }
}

void Explorer::now() {
    if (live_) {
        live_offset_ = 0.0;
        follow();
        return;
    }
    const auto e = plot::curvesExtent(curves_);
    if (!std::isfinite(e.xmax)) return;
    const View v = view();
    view_ = withFittedY(e.xmax - (v.x1 - v.x0), e.xmax);
}

/// Zoom / pan while following: keep the new time span and value range, keep following.
void Explorer::userMoved() {
    if (!live_) return;
    if (!view_) {  // double tap: back to the default view
        live_span_ = window_s_;
        live_y_.reset();
        live_offset_ = 0.0;
    } else {
        live_span_ = std::max(view_->x1 - view_->x0, 1e-3);
        live_y_ = {view_->y0, view_->y1};
        if (scroll_) {
            const double newest = plot::curvesExtent(curves_, 0.0, 0.0).xmax;
            if (std::isfinite(newest)) live_offset_ = std::max(0.0, newest - view_->x1);
        }
    }
    follow();
}

double Explorer::toX(double px) const {
    const View v = view();
    return v.x0 + px / width_ * (v.x1 - v.x0);
}

double Explorer::toY(double py) const {
    const View v = view();
    return v.y0 + (height_ - py) / height_ * (v.y1 - v.y0);
}

void Explorer::zoom(double fx, double fy, double px, double py) {
    const View v = view();
    const double cx = toX(px), cy = toY(py);
    const auto [x0, x1] = plot::zoomRange(v.x0, v.x1, fx, cx, 1e-6);
    const auto [y0, y1] = plot::zoomRange(v.y0, v.y1, fy, cy, 1e-9);
    view_ = View{x0, x1, y0, y1};
    userMoved();
}

void Explorer::touches(const std::vector<Touch>& down, double time) {
    if (down.empty()) {
        if (!gesture_) return;
        const Gesture g = *gesture_;
        gesture_.reset();
        if (!g.moved && g.fingers == 1 && time - g.started < kTapMaxS) tap(g.first.x, g.first.y, time);
        return;
    }
    if (!gesture_) {
        gesture_ = Gesture{};
        gesture_->started = time;
        gesture_->first = down.front();
        gesture_->view = view();
        gesture_->start = down;
        gesture_->last = down;
    }
    Gesture& g = *gesture_;
    g.fingers = std::max(g.fingers, static_cast<int>(down.size()));
    if (!sameFingers(g.start, down)) {  // finger added or lifted: restart from here
        g.start = down;
        g.view = view();
    }
    g.last = down;
    if (down.size() >= 2)
        pinch(g, down[0], down[1]);
    else
        drag(g, down[0]);
}

void Explorer::pinch(Gesture& g, const Touch& a, const Touch& b) {
    const Touch* sa = find(g.start, a.id);
    const Touch* sb = find(g.start, b.id);
    if (!sa || !sb) return;
    if (!g.moved && std::hypot(a.x - sa->x, a.y - sa->y) < 1.0 && std::hypot(b.x - sb->x, b.y - sb->y) < 1.0) return;
    const double dx0 = std::abs(sb->x - sa->x), dy0 = std::abs(sb->y - sa->y);
    const double dx1 = std::abs(b.x - a.x), dy1 = std::abs(b.y - a.y);
    const double fx = dx0 >= kPinchMinPx ? dx1 / dx0 : 1.0;
    const double fy = dy0 >= kPinchMinPx ? dy1 / dy0 : 1.0;
    const double m0x = 0.5 * (sa->x + sb->x), m0y = 0.5 * (sa->y + sb->y);
    const double m1x = 0.5 * (a.x + b.x), m1y = 0.5 * (a.y + b.y);
    const View v = g.view;
    const double cx = v.x0 + m0x / width_ * (v.x1 - v.x0);
    const double cy = v.y0 + (height_ - m0y) / height_ * (v.y1 - v.y0);
    const double sx = std::max((v.x1 - v.x0) / std::max(fx, 1e-3), 1e-6);
    const double sy = std::max((v.y1 - v.y0) / std::max(fy, 1e-3), 1e-9);
    const double x0 = cx - m1x / width_ * sx;
    const double y0 = cy - (height_ - m1y) / height_ * sy;
    view_ = View{x0, x0 + sx, y0, y0 + sy};
    g.moved = true;
    userMoved();
}

void Explorer::drag(Gesture& g, const Touch& t) {
    const Touch* start = find(g.start, t.id);
    if (!start) return;
    const double dx = t.x - start->x, dy = t.y - start->y;
    if (!g.moved && std::hypot(dx, dy) < kTapSlopPx) return;
    g.moved = true;
    const View v = g.view;
    const double sx = (v.x1 - v.x0) / width_, sy = (v.y1 - v.y0) / height_;
    view_ = View{v.x0 - dx * sx, v.x1 - dx * sx, v.y0 + dy * sy, v.y1 + dy * sy};
    userMoved();
}

void Explorer::tap(double px, double py, double time) {
    if (time - last_tap_ < kDoubleTapS && std::hypot(px - last_tap_x_, py - last_tap_y_) < kDoubleTapPx) {
        last_tap_ = -1e9;
        cursor_.reset();
        view_.reset();  // fit the data again
        userMoved();
        return;
    }
    last_tap_ = time;
    last_tap_x_ = px;
    last_tap_y_ = py;
    if (px >= 0 && px <= width_ && py >= 0 && py <= height_) cursor_ = toX(px);
}

}  // namespace pendulum::session
