#include "explorer.h"

#include <QBuffer>
#include <QFile>
#include <QMetaObject>
#include <algorithm>
#include <cmath>
#include <numbers>

#include "autotune.h"
#include "experiments.h"
#include "pendulum/simulation/telemetry.hpp"
#include "simulation.h"

namespace app {

namespace ps = pendulum::session;
namespace plot = pendulum::session::plot;
using graph::Mesh;
using graph::Rgba;

namespace {
constexpr double kFollowHz = 30.0;
constexpr double kFarPx = 1e5;                 // clamp for points far outside the view
constexpr Rgba kSaturatedShade{217, 45, 32, 34};

Rgba rgba(const QColor& c) {
    return {static_cast<std::uint8_t>(c.red()), static_cast<std::uint8_t>(c.green()),
            static_cast<std::uint8_t>(c.blue()), static_cast<std::uint8_t>(c.alpha())};
}

/// An axis-aligned rectangle (premultiplied colour).
void addRect(Mesh& m, double x0, double y0, double x1, double y1, Rgba color) {
    const Rgba c = graph::premultiplied(color);
    const auto base = static_cast<std::uint32_t>(m.vertices.size());
    for (const auto& [x, y] : {std::pair{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}})
        m.vertices.push_back({static_cast<float>(x), static_cast<float>(y), c[0], c[1], c[2], c[3]});
    for (std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(base + i);
}

std::vector<double> numbers(const QVariantList& list) {
    std::vector<double> out;
    out.reserve(static_cast<std::size_t>(list.size()));
    for (const auto& v : list) {
        bool ok = false;
        const double d = v.toDouble(&ok);
        out.push_back(ok && !v.isNull() ? d : std::nan(""));
    }
    return out;
}

/// Before adding (x, y): where the line turns by more than 90° at its last point, end the piece
/// there and start a new one, so the joint does not collapse the line's width.
void sharp(std::vector<double>& qx, std::vector<double>& qy, std::vector<char>& breaks, std::size_t first, double x,
           double y) {
    const std::size_t n = qx.size();
    if (n < first + 2 || breaks.back()) return;
    const double ax = qx[n - 1] - qx[n - 2], ay = qy[n - 1] - qy[n - 2];
    if (ax * (x - qx[n - 1]) + ay * (y - qy[n - 1]) >= 0) return;
    qx.push_back(qx[n - 1]);
    qy.push_back(qy[n - 1]);
    breaks.push_back(1);
}

QVariantMap tick(double pos, const std::string& text) {
    return {{"pos", pos}, {"text", QString::fromStdString(text)}};
}
}  // namespace

ExplorerBridge::ExplorerBridge(SimulationBridge* sim, GraphsBridge* graphs, ExperimentsBridge* experiments,
                               AutotuneBridge* autotune, QObject* parent)
    : LineSource(parent), sim_(sim), graphs_(graphs), experiments_(experiments), autotune_(autotune) {
    clock_.start();
}

QVariantList ExplorerBridge::legend() const {
    QVariantList l;
    const auto& curves = explorer_.curves();
    for (std::size_t i = 0; i < curves.size(); ++i)
        if (!curves[i].label.empty())
            l << QVariantMap{{"label", QString::fromStdString(curves[i].label)},
                             {"index", static_cast<int>(i)},
                             {"dashed", curves[i].dashed}};
    return l;
}

QVariantList ExplorerBridge::colors() const {
    QVariantList l;
    for (const auto& c : colors_) l << c;
    return l;
}

void ExplorerBridge::setPicking(bool on) {
    if (on != picking_) {
        picking_ = on;
        Q_EMIT pickingChanged();
    }
}

// ----------------------------------------------------------------- opening
void ExplorerBridge::openGraph(const QString& key, const QVariantList& colors) {
    openView(graphs_->view(key), colors);
}

void ExplorerBridge::openView(QObject* object, const QVariantList& colors) {
    auto* view = qobject_cast<GraphView*>(object);
    if (!view) return;
    openSpec(view->state.spec(), view->title(), colors);
}

void ExplorerBridge::openSpec(const graph::Spec& spec, const QString& title, const QVariantList& colors) {
    const auto& catalogue = graphs_->catalogue();
    std::vector<plot::Curve> curves;
    live_series_.clear();
    colors_.clear();
    QStringList units, labels;
    double min_span = 0.0;
    for (const auto& key : spec.signals) {
        const auto it = catalogue.find(key);
        const auto column = pendulum::columnIndex(key);
        if (it == catalogue.end() || !it->second.graphable || !column) continue;
        const auto d = it->second.display(spec.angle_unit);
        plot::Curve c;
        c.label = it->second.label;
        c.dashed = it->second.dashed;
        c.wrap = it->second.wrap;
        live_series_.push_back({*column, d.scale, it->second.wrap});
        const QString unit = QString::fromStdString(d.unit);
        if (!unit.isEmpty() && !units.contains(unit)) units << unit;
        c.axis = units.indexOf(unit) > 0 ? 1 : 0;  // a further unit: the right axis
        labels << QString::fromStdString(c.label);
        if (!colors.isEmpty()) colors_.push_back(colors[static_cast<int>(curves.size()) % colors.size()].value<QColor>());
        curves.push_back(std::move(c));
        if (!c.axis) min_span = std::max(min_span, d.min_span);
    }
    if (curves.empty()) return;
    const auto x = std::make_shared<plot::Values>();
    for (auto& c : curves) c.x = x;
    explorer_.openLive(spec.window_s, min_span > 0 ? min_span : 1.0);
    explorer_.setPlotSize(width_, height_);
    explorer_.curves() = std::move(curves);
    title_ = title.isEmpty() ? labels.join(", ") : title;
    unit_ = units.join(" | ");
    x_label_ = "s";
    recording_id_ = 0;
    resetRecording();
    pull();
    opened();
}

void ExplorerBridge::openCurves(std::vector<plot::Curve> curves, std::vector<QColor> colors, std::vector<double> hlines,
                                const QString& title, const QString& unit, const QString& x_label, double min_span) {
    if (curves.empty()) return;
    live_series_.clear();
    saturated_.clear();
    colors_ = std::move(colors);
    explorer_.openStatic(std::move(curves), std::move(hlines), min_span);
    explorer_.setPlotSize(width_, height_);
    title_ = title;
    unit_ = unit;
    x_label_ = x_label;
    opened();
}

void ExplorerBridge::openExperiment(const QString& key, const QString& title, const QString& unit,
                                    const QVariantList& run_colors, const QVariantList& hlines) {
    std::vector<int> index;
    auto curves = experiments_->curves(key.toStdString(), &index);
    std::vector<QColor> colors;
    for (int i : index)
        colors.push_back(run_colors.isEmpty() ? QColor(Qt::gray) : run_colors[i % run_colors.size()].value<QColor>());
    openCurves(std::move(curves), std::move(colors), numbers(hlines), title, unit, "s", key == "cart" ? 0.05 : 1.0);
}

void ExplorerBridge::openPreview(const QVariantList& colors) {
    auto curves = autotune_->previewCurves();
    std::vector<QColor> c;
    for (int i = 0; i < static_cast<int>(curves.size()) && !colors.isEmpty(); ++i)
        c.push_back(colors[i % colors.size()].value<QColor>());
    openCurves(std::move(curves), std::move(c), {}, "θ1 after the test push", "°", "s", 1.0);
}

void ExplorerBridge::openSeries(const QString& title, const QString& unit, const QString& x_label,
                                const QVariantList& series, const QVariantList& hlines) {
    std::vector<plot::Curve> curves;
    std::vector<QColor> colors;
    for (const auto& item : series) {
        const QVariantMap s = item.toMap();
        plot::Curve c;
        c.y = numbers(s.value("ys").toList());
        *c.x = numbers(s.value("xs").toList());
        if (c.x->size() != c.y.size()) {
            c.x->resize(c.y.size());
            for (std::size_t i = 0; i < c.y.size(); ++i) (*c.x)[i] = static_cast<double>(i);
        }
        if (c.y.empty()) continue;
        c.dots = s.value("dots").toBool();
        c.label = s.value("label").toString().toStdString();
        colors.push_back(s.value("color").value<QColor>());
        curves.push_back(std::move(c));
    }
    openCurves(std::move(curves), std::move(colors), numbers(hlines), title, unit, x_label.isEmpty() ? "n" : x_label, 0.1);
}

void ExplorerBridge::opened() {
    open_ = true;
    due_ = 0.0;
    Q_EMIT openChanged();
    Q_EMIT buttonsChanged();
    render();
}

void ExplorerBridge::close() {
    if (!open_) return;
    open_ = false;
    explorer_.openStatic({}, {}, 1.0);  // free the data
    live_series_.clear();
    saturated_ = {};
    curves_.clear();
    Q_EMIT openChanged();
    Q_EMIT updated();
}

// --------------------------------------------------------------- recording
void ExplorerBridge::resetRecording() {
    saturated_.clear();
    next_row_ = base_row_ = 0;
    for (auto& c : explorer_.curves()) {
        c.x->clear();
        c.y.clear();
    }
}

void ExplorerBridge::pull() {
    if (!explorer_.live() || live_series_.empty() || explorer_.curves().empty()) return;
    std::vector<int> columns{pendulum::kT, pendulum::kSaturated};
    for (const auto& s : live_series_) columns.push_back(s.column);
    std::vector<std::vector<double>> data;
    const auto part = sim_->host().recording(recording_id_, next_row_, columns, data);
    if (part.id != recording_id_ || part.start != next_row_) {  // a new recording, or rows were dropped meanwhile
        resetRecording();
        recording_id_ = part.id;
        base_row_ = part.start;
    }
    next_row_ = part.end;
    auto& curves = explorer_.curves();
    auto& x = *curves.front().x;
    x.insert(x.end(), data[0].begin(), data[0].end());
    saturated_.insert(saturated_.end(), data[1].begin(), data[1].end());
    for (std::size_t k = 0; k < live_series_.size(); ++k) {
        const auto& s = live_series_[k];
        auto& y = curves[k].y;
        for (double v : data[k + 2]) {
            v *= s.scale;
            if (s.wrap) v = graph::wrapDegrees(v);
            y.push_back(v);
        }
    }
    if (part.first > base_row_) {  // the recording dropped its oldest rows
        const auto n = static_cast<std::ptrdiff_t>(std::min(part.first - base_row_, x.size()));
        x.erase(x.begin(), x.begin() + n);
        saturated_.erase(saturated_.begin(), saturated_.begin() + n);
        for (auto& c : curves) c.y.erase(c.y.begin(), c.y.begin() + n);
        base_row_ = part.first;
    }
    explorer_.follow();
}

void ExplorerBridge::onFrame(double now) {
    if (!open_ || !explorer_.live() || now < due_) return;
    due_ = now + 1.0 / kFollowHz - 0.002;
    const auto before = next_row_;
    const auto id = recording_id_;
    pull();
    if (next_row_ != before || recording_id_ != id) render();
}

// ------------------------------------------------------ buttons, gestures
void ExplorerBridge::setLive(bool on) {
    explorer_.setLive(on);
    pull();
    Q_EMIT buttonsChanged();
    schedule();
}

void ExplorerBridge::setScroll(bool on) {
    explorer_.setScroll(on);
    Q_EMIT buttonsChanged();
}

void ExplorerBridge::fit() {
    explorer_.fit();
    schedule();
}

void ExplorerBridge::now() {
    explorer_.now();
    schedule();
}

void ExplorerBridge::touches(const QVariantList& points) {
    std::vector<ps::Touch> down;
    for (const auto& p : points) {
        const QVariantMap m = p.toMap();
        down.push_back({m.value("id").toInt(), m.value("x").toDouble(), m.value("y").toDouble()});
    }
    explorer_.touches(down, clock_.nsecsElapsed() * 1e-9);
    schedule();
}

void ExplorerBridge::touchCancel() { explorer_.touchCancel(); }

void ExplorerBridge::wheel(double x, double y, double notches, bool values) {
    const double f = std::pow(1.15, notches);
    explorer_.zoom(values ? 1.0 : f, values ? f : 1.0, x, y);
    schedule();
}

// ----------------------------------------------------------------- drawing
void ExplorerBridge::setSize(double width, double height) {
    if (width == width_ && height == height_) return;
    LineSource::setSize(width, height);
    explorer_.setPlotSize(width, height);
    schedule();
}

void ExplorerBridge::setStyle(const graph::Style& style) {
    style_ = style;
    schedule();
}

void ExplorerBridge::schedule() {
    if (scheduled_) return;
    scheduled_ = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            scheduled_ = false;
            render();
        },
        Qt::QueuedConnection);
}

Mesh ExplorerBridge::saturationShade(const ps::View& v) const {
    Mesh mesh;
    if (saturated_.empty() || explorer_.curves().empty()) return mesh;
    const auto& x = *explorer_.curves().front().x;
    const auto r = plot::visibleSlice(x, v.x0, v.x1);
    const double sx = width_ / (v.x1 - v.x0);
    double from = 0.0, to = -1.0;  // the open stretch in pixels
    const auto flush = [&] {
        if (to >= 0.0 && to > 0.0 && from < width_)
            addRect(mesh, std::max(from, 0.0), 0.0, std::min(std::max(to, from + 1.0), width_), height_, kSaturatedShade);
        to = -1.0;
    };
    for (std::size_t i = r.begin; i < r.end && i < saturated_.size(); ++i) {
        if (!(saturated_[i] > 0.5)) continue;
        const double a = (x[i] - v.x0) * sx;
        const double b = i + 1 < x.size() ? (x[i + 1] - v.x0) * sx : a + 1.0;
        if (to < 0.0 || a > to + 1.0) {  // a gap of more than a pixel: a new stretch
            flush();
            from = a;
        }
        to = b;
    }
    flush();
    return mesh;
}

void ExplorerBridge::render() {
    if (!open_) return;
    QElapsedTimer timer;
    timer.start();
    x_ticks_.clear();
    y_ticks_.clear();
    right_ticks_.clear();
    hline_px_.clear();
    readout_.clear();
    cursor_px_ = -1.0;
    curves_.clear();
    const auto& curves = explorer_.curves();
    has_data_ = std::any_of(curves.begin(), curves.end(), [](const auto& c) { return !c.x->empty(); });
    saturated_shown_ = false;
    if (width_ < 2 || height_ < 2) {
        Q_EMIT viewChanged();
        Q_EMIT updated();
        return;
    }
    const ps::View v = explorer_.view();
    const double sx = width_ / std::max(v.x1 - v.x0, 1e-12), sy = height_ / std::max(v.y1 - v.y0, 1e-12);
    const auto px = [&](double x) { return (x - v.x0) * sx; };
    const auto py = [&](double y) { return height_ - (y - v.y0) * sy; };

    const auto [yt, ystep] = graph::niceTicks(v.y0, v.y1, std::max(2, static_cast<int>(height_ / 48)));
    for (double t : yt) y_ticks_ << tick(py(t), graph::formatTick(t, ystep));
    if (const auto factor = explorer_.rightFactor())
        for (double t : yt) right_ticks_ << tick(py(t), graph::formatTick(t / *factor, ystep / *factor));
    const auto [xt, xstep] = graph::niceTicks(v.x0, v.x1, std::max(2, static_cast<int>(width_ / 90)));
    for (double t : xt) x_ticks_ << tick(px(t), graph::formatTick(t, xstep));
    for (double h : explorer_.hlines())
        if (h >= v.y0 && h <= v.y1) hline_px_ << py(h);

    Mesh shade = saturationShade(v);
    saturated_shown_ = !shade.empty();
    curves_.push_back(std::move(shade));  // first: below the curves

    // at most two points per device pixel column, columns fixed in x so curves do not shimmer
    const int columns = std::max(1, static_cast<int>(width_ * std::max(dpr_, 1.0)));
    // the column width moves in steps of 2^(1/4), so the column edges stay at the same times while the
    // span grows (a live whole-run view) and noisy stretches do not shimmer
    const double raw = (v.x1 - v.x0) / columns;
    const double column = std::exp2(std::ceil(std::log2(raw) * 4.0) / 4.0);
    const double origin = std::floor(v.x0 / column) * column;
    for (std::size_t k = 0; k < curves.size(); ++k) {
        const auto& c = curves[k];
        const Rgba color = k < colors_.size() ? rgba(colors_[k])
                           : style_.colors.empty() ? Rgba{128, 128, 128, 255}
                                                   : style_.colors[k % style_.colors.size()];
        const auto r = plot::visibleSlice(*c.x, v.x0, v.x1);
        Mesh mesh;
        if (c.dots) {
            for (std::size_t i = r.begin; i < r.end && i < c.y.size(); ++i) {
                const double x = px((*c.x)[i]), y = py(c.y[i] * c.factor);
                if (std::isfinite(y) && x > -4 && x < width_ + 4 && y > -4 && y < height_ + 4)
                    addRect(mesh, x - 3.5, y - 3.5, x + 3.5, y + 3.5, color);
            }
        } else {
            const auto [xs, ys] = plot::downsampleMinmax(*c.x, c.y, r, origin, origin + column * (columns + 1), columns + 1);
            std::vector<double> qx, qy;
            std::vector<char> breaks;
            qx.reserve(xs.size());
            qy.reserve(xs.size());
            breaks.reserve(xs.size());
            const auto add = [&](double x, double y, bool start) {
                qx.push_back(x);
                qy.push_back(y);
                breaks.push_back(start ? 1 : 0);
            };
            for (const auto& run : plot::finiteRuns(ys, c.wrap)) {
                const std::size_t first = qx.size();
                for (std::size_t i = run.begin; i < run.end; ++i) {
                    const double x = std::clamp(px(xs[i]), -kFarPx, kFarPx);
                    double y = std::clamp(py(ys[i] * c.factor), -kFarPx, kFarPx);
                    // a column's (min, max) pair: continue from the end nearer to the line so far
                    if (i + 1 < run.end && xs[i + 1] == xs[i]) {
                        double y2 = std::clamp(py(ys[i + 1] * c.factor), -kFarPx, kFarPx);
                        if (qx.size() > first && std::abs(y2 - qy.back()) < std::abs(y - qy.back())) std::swap(y, y2);
                        sharp(qx, qy, breaks, first, x, y);
                        add(x, y, qx.size() == first);
                        sharp(qx, qy, breaks, first, x, y2);
                        add(x, y2, false);
                        ++i;
                        continue;
                    }
                    sharp(qx, qy, breaks, first, x, y);
                    add(x, y, qx.size() == first);
                }
            }
            mesh = graph::stroke(qx, qy, style_.width, style_.feather, color, c.dashed ? 4.0 * style_.width : 0.0, &breaks);
        }
        curves_.push_back(std::move(mesh));
    }

    if (const auto at = explorer_.cursor(); at && *at >= v.x0 && *at <= v.x1) {
        cursor_px_ = px(*at);
        const std::string head = (x_label_ == "s" ? "t = " : x_label_.toStdString() + " = ") + plot::formatReadout(*at)
                                 + (x_label_ == "s" ? " s" : "");
        readout_ << QVariantMap{{"text", QString::fromStdString(head)}, {"index", -1}};
        for (std::size_t k = 0; k < curves.size(); ++k) {
            const auto& c = curves[k];
            const std::string value = plot::formatReadout(plot::valueAt(*c.x, c.y, *at));
            const std::string text = c.label.empty() ? value : c.label + ": " + value;
            readout_ << QVariantMap{{"text", QString::fromStdString(text)}, {"index", static_cast<int>(k)}};
        }
    }
    render_ms_ = timer.nsecsElapsed() * 1e-6;
    Q_EMIT viewChanged();
    Q_EMIT updated();
}

// ------------------------------------------------------------------- files
QString ExplorerBridge::fileName(const QString& suffix) const {
    return QString::fromStdString(plot::slug(title_.toStdString())) + suffix;
}

bool ExplorerBridge::write(const QUrl& url, const QByteArray& bytes) {
    // a local path, or the address itself (Android content:// documents)
    QFile file(url.isLocalFile() ? url.toLocalFile() : url.toString());
    const bool ok = file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size()
                    && file.flush();
    if (!ok) Q_EMIT sim_->message("error", QStringLiteral("Could not save: %1").arg(file.errorString()));
    return ok;
}

bool ExplorerBridge::saveData(const QUrl& url) {
    if (!has_data_) {
        Q_EMIT sim_->message("info", QStringLiteral("No data to save yet"));
        return false;
    }
    const std::string x_name = x_label_ == "s" ? "t_s" : x_label_.toStdString();
    const bool ok = write(url, QByteArray::fromStdString(plot::curvesCsv(explorer_.curves(), x_name)));
    if (ok) Q_EMIT sim_->message("info", QStringLiteral("Graph data saved"));
    return ok;
}

bool ExplorerBridge::saveImage(const QImage& image, const QUrl& url) {
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    if (image.isNull() || !image.save(&buffer, "PNG")) {
        Q_EMIT sim_->message("error", QStringLiteral("Could not encode the image"));
        return false;
    }
    const bool ok = write(url, png);
    if (ok) Q_EMIT sim_->message("info", QStringLiteral("Graph saved as image"));
    return ok;
}

}  // namespace app
