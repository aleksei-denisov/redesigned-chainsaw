#include "pendulum/session/plot.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace pendulum::session::plot {

namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

std::string general(double v, int digits) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.*g", digits, v);
    return buf;
}

std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) out += c == '"' ? std::string("\"\"") : std::string(1, c);
    return out + "\"";
}
}  // namespace

Range visibleSlice(const Values& x, double x0, double x1) {
    if (x.empty()) return {};
    const auto a = static_cast<std::size_t>(std::lower_bound(x.begin(), x.end(), x0) - x.begin());
    const auto b = static_cast<std::size_t>(std::upper_bound(x.begin(), x.end(), x1) - x.begin());
    return {a > 0 ? a - 1 : 0, std::min(x.size(), b + 1)};
}

std::pair<Values, Values> downsampleMinmax(const Values& x, const Values& y, Range r, double x0, double x1,
                                           int columns) {
    std::pair<Values, Values> out;
    r.end = std::min({r.end, x.size(), y.size()});
    if (r.begin >= r.end) return out;
    const std::size_t n = r.end - r.begin;
    if (n <= 2 * static_cast<std::size_t>(std::max(columns, 1)) || x1 <= x0) {
        out.first.assign(x.begin() + static_cast<std::ptrdiff_t>(r.begin), x.begin() + static_cast<std::ptrdiff_t>(r.end));
        out.second.assign(y.begin() + static_cast<std::ptrdiff_t>(r.begin), y.begin() + static_cast<std::ptrdiff_t>(r.end));
        return out;
    }
    const double scale = columns / (x1 - x0);
    const auto column = [&](std::size_t i) {
        // truncation toward zero, then clipped (as NumPy's astype + clip)
        return std::clamp(static_cast<long long>((x[i] - x0) * scale), 0LL, static_cast<long long>(columns) - 1);
    };
    out.first.reserve(2 * static_cast<std::size_t>(columns));
    out.second.reserve(2 * static_cast<std::size_t>(columns));
    std::size_t i = r.begin;
    while (i < r.end) {
        const long long c = column(i);
        const double at = x[i];
        double lo = kNaN, hi = kNaN;
        for (; i < r.end && column(i) == c; ++i) {
            lo = std::fmin(lo, y[i]);  // fmin / fmax ignore NaN
            hi = std::fmax(hi, y[i]);
        }
        out.first.insert(out.first.end(), {at, at});
        out.second.insert(out.second.end(), {lo, hi});
    }
    return out;
}

std::vector<Range> finiteRuns(const Values& y, bool wrap, double jump) {
    std::vector<Range> out;
    const std::size_t n = y.size();
    std::size_t i = 0;
    while (i < n) {
        if (!std::isfinite(y[i])) {
            ++i;
            continue;
        }
        std::size_t j = i + 1;
        while (j < n && std::isfinite(y[j]) && !(wrap && std::abs(y[j] - y[j - 1]) > jump)) ++j;
        out.push_back({i, j});
        i = j;
    }
    return out;
}

Extent curvesExtent(const std::vector<Curve>& curves, double x0, double x1) {
    Extent e{kNaN, kNaN, kNaN, kNaN};
    const bool limited = std::isfinite(x0) && std::isfinite(x1);
    for (const auto& c : curves) {
        const Values& x = *c.x;
        if (x.empty()) continue;
        e.xmin = std::fmin(e.xmin, x.front());  // ascending
        e.xmax = std::fmax(e.xmax, x.back());
        const Range r = limited ? visibleSlice(x, x0, x1) : Range{0, x.size()};
        for (std::size_t i = r.begin; i < r.end && i < c.y.size(); ++i) {
            if (!std::isfinite(c.y[i])) continue;
            e.ymin = std::fmin(e.ymin, c.y[i] * c.factor);
            e.ymax = std::fmax(e.ymax, c.y[i] * c.factor);
        }
    }
    return e;
}

std::pair<double, double> paddedRange(double lo, double hi, double min_span, double pad) {
    if (!(std::isfinite(lo) && std::isfinite(hi))) return {-0.5 * min_span, 0.5 * min_span};
    const double centre = 0.5 * (lo + hi);
    const double span = std::max(hi - lo, min_span) * (1.0 + 2.0 * pad);
    return {centre - 0.5 * span, centre + 0.5 * span};
}

std::pair<double, double> zoomRange(double lo, double hi, double factor, double centre, double min_span,
                                    double max_span) {
    factor = std::max(factor, 1e-6);
    const double span = std::min(std::max((hi - lo) / factor, min_span), max_span);
    const double t = hi > lo ? (centre - lo) / (hi - lo) : 0.5;
    const double new_lo = centre - t * span;
    return {new_lo, new_lo + span};
}

double niceFloor(double v) {
    if (!std::isfinite(v) || v <= 0) return 1.0;
    const double mag = std::pow(10.0, std::floor(std::log10(v)));
    for (double m : {5.0, 2.5, 2.0})
        if (m * mag <= v * (1 + 1e-12)) return m * mag;
    return mag;
}

double valueAt(const Values& x, const Values& y, double at) {
    const std::size_t n = std::min(x.size(), y.size());
    if (n == 0) return kNaN;
    auto i = static_cast<std::size_t>(std::lower_bound(x.begin(), x.begin() + static_cast<std::ptrdiff_t>(n), at) - x.begin());
    if (i >= n)
        i = n - 1;
    else if (i > 0 && std::abs(x[i - 1] - at) <= std::abs(x[i] - at))
        --i;
    return y[i];
}

std::string curvesCsv(const std::vector<Curve>& curves, const std::string& x_name) {
    if (curves.empty()) throw std::invalid_argument("nothing to export");
    const bool shared = std::all_of(curves.begin(), curves.end(), [&](const Curve& c) {
        return c.x == curves[0].x || *c.x == *curves[0].x;
    });
    std::vector<std::string> names;
    for (std::size_t i = 0; i < curves.size(); ++i)
        names.push_back(curves[i].label.empty() ? "curve " + std::to_string(i + 1) : curves[i].label);
    const auto value = [](double v) { return std::isfinite(v) ? general(v, 6) : std::string(); };
    std::string out;
    const auto row = [&out](const std::vector<std::string>& fields) {
        for (std::size_t k = 0; k < fields.size(); ++k) out += (k ? "," : "") + csvField(fields[k]);
        out += "\r\n";
    };
    std::vector<std::string> fields;
    if (shared) {
        fields.push_back(x_name);
        fields.insert(fields.end(), names.begin(), names.end());
        row(fields);
        std::size_t n = curves[0].x->size();
        for (const auto& c : curves) n = std::min(n, c.y.size());
        for (std::size_t i = 0; i < n; ++i) {
            fields.assign(1, value((*curves[0].x)[i]));
            for (const auto& c : curves) fields.push_back(value(c.y[i]));
            row(fields);
        }
        return out;
    }
    for (const auto& name : names) fields.insert(fields.end(), {x_name + " (" + name + ")", name});
    row(fields);
    std::size_t n = 0;
    for (const auto& c : curves) n = std::max(n, c.x->size());
    for (std::size_t i = 0; i < n; ++i) {
        fields.clear();
        for (const auto& c : curves) {
            if (i < c.x->size() && i < c.y.size())
                fields.insert(fields.end(), {general((*c.x)[i], 6), value(c.y[i])});
            else
                fields.insert(fields.end(), {"", ""});
        }
        row(fields);
    }
    return out;
}

std::string formatReadout(double v) {
    if (!std::isfinite(v)) return "–";
    if (v == 0) return "0";
    const int mag = static_cast<int>(std::floor(std::log10(std::abs(v))));
    if (mag >= -4 && mag < 6) {
        char buf[48];
        if (mag >= 3) {
            std::snprintf(buf, sizeof buf, "%.0f", v);
            return buf;
        }
        std::snprintf(buf, sizeof buf, "%.*f", std::max(0, 3 - mag), v);
        std::string s = buf;
        if (s.find('.') != std::string::npos) {
            while (!s.empty() && s.back() == '0') s.pop_back();
            if (!s.empty() && s.back() == '.') s.pop_back();
        }
        return s;
    }
    return general(v, 3);
}

std::string slug(const std::string& title) {
    std::string out;
    bool gap = false;
    for (unsigned char c : title) {
        if (c < 128 && std::isalnum(c)) {
            if (gap && !out.empty()) out += '_';
            gap = false;
            out += static_cast<char>(std::tolower(c));
        } else {
            gap = true;
        }
    }
    return out.empty() ? "graph" : out;
}

}  // namespace pendulum::session::plot
