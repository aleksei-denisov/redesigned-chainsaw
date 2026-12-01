#pragma once
// Behaviour of the full-screen graph explorer (mobile/plot_view.py: PlotView gestures and
// GraphExplorer buttons), Qt-free: the view range, Live / Scroll / Fit / Now, touch
// gestures and the read-out cursor. An interface feeds it curves, finger positions and the
// plot size in pixels, and draws `view()`.
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "pendulum/session/plot.hpp"

namespace pendulum::session {

inline constexpr double kTapSlopPx = 12.0;    ///< movement still counted as a tap
inline constexpr double kTapMaxS = 0.4;
inline constexpr double kDoubleTapS = 0.35;
inline constexpr double kDoubleTapPx = 40.0;
inline constexpr double kPinchMinPx = 36.0;   ///< finger separation along an axis needed to zoom that axis

struct View {
    double x0 = 0, x1 = 1, y0 = 0, y1 = 1;
};

/// A finger (or the mouse) relative to the plot area's top left corner, in pixels.
struct Touch {
    int id = 0;
    double x = 0, y = 0;
};

class Explorer {
public:
    // ----- opening
    /// Follow a running recording, showing the newest `window_s` seconds.
    void openLive(double window_s, double min_y_span);
    /// Fixed curves; `hlines` are reference lines kept in view when fitted.
    void openStatic(std::vector<plot::Curve> curves, std::vector<double> hlines, double min_y_span);

    /// The data. A recording is updated in place through this, followed by `follow()`.
    std::vector<plot::Curve>& curves() { return curves_; }
    const std::vector<plot::Curve>& curves() const { return curves_; }
    const std::vector<double>& hlines() const { return hlines_; }
    /// Move the view to the newest data (does nothing unless live).
    void follow();

    void setPlotSize(double width, double height);
    double width() const { return width_; }
    double height() const { return height_; }

    /// Fit the second unit's scale to the first (zero stays shared). Done on opening and
    /// while the values are fitted automatically.
    void balanceAxes();
    /// Right-axis value = left-axis value / factor; nullopt without a second unit.
    std::optional<double> rightFactor() const;

    View view() const;
    bool fitted() const { return !view_; }

    // ----- buttons
    bool canFollow() const { return can_follow_; }
    bool live() const { return live_; }
    bool scroll() const { return scroll_; }
    void setLive(bool on);
    void setScroll(bool on) { scroll_ = on; }
    /// The whole graph (while live: everything recorded, still following).
    void fit();
    /// Live: back to the present. Not live: to the end of the recording, same time span.
    void now();

    // ----- input (`time` in seconds, any monotonic origin)
    /// All fingers currently down; an empty list ends the gesture.
    void touches(const std::vector<Touch>& down, double time);
    void touchCancel() { gesture_.reset(); }
    /// Wheel: zoom time (or values) by `factor` around a point of the plot.
    void zoom(double fx, double fy, double px, double py);

    // ----- read-out
    std::optional<double> cursor() const { return cursor_; }
    void clearCursor() { cursor_.reset(); }

    double toX(double px) const;  ///< pixel → data
    double toY(double py) const;

private:
    struct Gesture {
        double started = 0;
        std::vector<Touch> start;  ///< positions when the finger set last changed
        std::vector<Touch> last;
        View view;
        Touch first;
        int fingers = 0;
        bool moved = false;
    };
    View fittedView() const;
    View withFittedY(double x0, double x1) const;
    void userMoved();
    void tap(double px, double py, double time);
    void pinch(Gesture& g, const Touch& a, const Touch& b);
    void drag(Gesture& g, const Touch& t);

    std::vector<plot::Curve> curves_;
    std::vector<double> hlines_;
    double min_y_span_ = 1e-6;
    double width_ = 1.0, height_ = 1.0;
    std::optional<View> view_;  ///< nullopt: fitted to the data
    bool can_follow_ = false, live_ = false, scroll_ = false;
    double window_s_ = 10.0;
    std::optional<double> live_span_;  ///< span while following; nullopt: all data
    double live_offset_ = 0.0;         ///< how far behind the newest sample (Scroll)
    std::optional<std::pair<double, double>> live_y_;  ///< nullopt: fit the visible data
    std::optional<double> cursor_;
    std::optional<Gesture> gesture_;
    double last_tap_ = -1e9, last_tap_x_ = 0, last_tap_y_ = 0;
};

}  // namespace pendulum::session
