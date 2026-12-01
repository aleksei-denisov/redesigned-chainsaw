#pragma once
// QML context object `explorer`: one graph over the whole window (mobile/plot_view.py,
// GraphExplorer). The behaviour (view range, Live / Scroll / Fit / Now, gestures, read-out)
// is pendulum::session::Explorer; this bridge feeds it – the long recording of the running
// simulation, experiment runs or auto-tune charts – turns the visible part into triangles
// (a LineSource for GraphLines) with axis ticks, and saves PNG and CSV. New in C++:
// 30 minutes of history, and stretches with the actuator at its limit are shaded.
#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

#include "graphs.h"
#include "pendulum/session/explorer.hpp"

namespace app {

class SimulationBridge;
class ExperimentsBridge;
class AutotuneBridge;

class ExplorerBridge : public LineSource {
    Q_OBJECT
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    Q_PROPERTY(QString title READ title NOTIFY openChanged)
    Q_PROPERTY(QString unit READ unit NOTIFY openChanged)
    Q_PROPERTY(QString xLabel READ xLabel NOTIFY openChanged)
    Q_PROPERTY(QVariantList legend READ legend NOTIFY openChanged)
    Q_PROPERTY(QVariantList colors READ colors NOTIFY openChanged)
    Q_PROPERTY(bool canFollow READ canFollow NOTIFY openChanged)
    Q_PROPERTY(bool live READ live NOTIFY buttonsChanged)
    Q_PROPERTY(bool scroll READ scroll NOTIFY buttonsChanged)
    Q_PROPERTY(bool hasData READ hasData NOTIFY viewChanged)
    Q_PROPERTY(QVariantList xTicks READ xTicks NOTIFY viewChanged)
    Q_PROPERTY(QVariantList yTicks READ yTicks NOTIFY viewChanged)
    Q_PROPERTY(QVariantList rightTicks READ rightTicks NOTIFY viewChanged)
    Q_PROPERTY(QVariantList hlines READ hlines NOTIFY viewChanged)
    Q_PROPERTY(bool saturatedShown READ saturatedShown NOTIFY viewChanged)
    Q_PROPERTY(double cursorX READ cursorX NOTIFY viewChanged)
    Q_PROPERTY(QVariantList readout READ readout NOTIFY viewChanged)
    Q_PROPERTY(double drawMs READ lastMs NOTIFY viewChanged)
    Q_PROPERTY(bool picking READ picking WRITE setPicking NOTIFY pickingChanged)

public:
    ExplorerBridge(SimulationBridge* sim, GraphsBridge* graphs, ExperimentsBridge* experiments,
                   AutotuneBridge* autotune, QObject* parent = nullptr);

    bool isOpen() const { return open_; }
    QString title() const { return title_; }
    QString unit() const { return unit_; }
    QString xLabel() const { return x_label_; }
    QVariantList legend() const;
    QVariantList colors() const;
    bool canFollow() const { return explorer_.canFollow(); }
    bool live() const { return explorer_.live(); }
    bool scroll() const { return explorer_.scroll(); }
    bool hasData() const { return has_data_; }
    QVariantList xTicks() const { return x_ticks_; }       ///< {pos [px], text}
    QVariantList yTicks() const { return y_ticks_; }
    QVariantList rightTicks() const { return right_ticks_; } ///< second unit
    QVariantList hlines() const { return hline_px_; }      ///< y [px]
    bool saturatedShown() const { return saturated_shown_; }
    double cursorX() const { return cursor_px_; }          ///< px, -1: no read-out
    QVariantList readout() const { return readout_; }      ///< {text, index}, index -1: the time
    bool picking() const { return picking_; }
    void setPicking(bool on);

    // ----- opening
    /// A live graph (a Graphs card or a side-panel tile), curve colours in signal order.
    Q_INVOKABLE void openView(QObject* view, const QVariantList& colors);
    /// A Graphs-screen graph by key ("angle", "control", …).
    Q_INVOKABLE void openGraph(const QString& key, const QVariantList& colors);
    /// An experiment comparison plot with every sample; `run_colors` indexed by the run.
    Q_INVOKABLE void openExperiment(const QString& key, const QString& title, const QString& unit,
                                    const QVariantList& run_colors, const QVariantList& hlines);
    /// The auto-tune "before / after" response with every sample.
    Q_INVOKABLE void openPreview(const QVariantList& colors);
    /// Any small chart: [{ys, xs (optional), color, dots, label}].
    Q_INVOKABLE void openSeries(const QString& title, const QString& unit, const QString& x_label,
                                const QVariantList& series, const QVariantList& hlines);
    Q_INVOKABLE void close();

    // ----- buttons and gestures (pixels relative to the plot area)
    Q_INVOKABLE void setLive(bool on);
    Q_INVOKABLE void setScroll(bool on);
    Q_INVOKABLE void fit();
    Q_INVOKABLE void now();
    Q_INVOKABLE void touches(const QVariantList& points);  ///< [{id, x, y}] of all fingers down
    Q_INVOKABLE void touchCancel();
    Q_INVOKABLE void wheel(double x, double y, double notches, bool values);

    // ----- files
    Q_INVOKABLE QString fileName(const QString& suffix) const;  ///< "angle.csv"
    Q_INVOKABLE bool saveData(const QUrl& url);
    Q_INVOKABLE bool saveImage(const QImage& image, const QUrl& url);

    // LineSource
    void setSize(double width, double height) override;
    void setStyle(const graph::Style& style) override;

    void onFrame(double now);  ///< follow the run (about 30 times a second)
    void pull();               ///< new rows of the recording; public for tests
    void render();             ///< triangles, ticks and read-out of the current view; public for tests
    double lastMs() const { return render_ms_; }
    const pendulum::session::Explorer& state() const { return explorer_; }

Q_SIGNALS:
    void openChanged();
    void buttonsChanged();
    void viewChanged();
    void pickingChanged();

private:
    struct LiveSeries {
        int column;
        double scale;
        bool wrap;
    };
    void openSpec(const graph::Spec& spec, const QString& title, const QVariantList& colors);
    void openCurves(std::vector<pendulum::session::plot::Curve> curves, std::vector<QColor> colors,
                    std::vector<double> hlines, const QString& title, const QString& unit, const QString& x_label,
                    double min_span);
    void opened();
    void resetRecording();
    void schedule();  ///< render once, after the current events
    bool write(const QUrl& url, const QByteArray& bytes);
    graph::Mesh saturationShade(const pendulum::session::View& v) const;

    SimulationBridge* sim_;
    GraphsBridge* graphs_;
    ExperimentsBridge* experiments_;
    AutotuneBridge* autotune_;
    pendulum::session::Explorer explorer_;
    graph::Style style_;
    std::vector<QColor> colors_;
    bool open_ = false, has_data_ = false, saturated_shown_ = false, scheduled_ = false, picking_ = false;
    QString title_, unit_, x_label_;
    QVariantList x_ticks_, y_ticks_, right_ticks_, hline_px_, readout_;
    double cursor_px_ = -1.0, due_ = 0.0, render_ms_ = 0.0;
    // the live recording
    std::vector<LiveSeries> live_series_;
    pendulum::session::plot::Values saturated_;
    long recording_id_ = 0;
    std::size_t next_row_ = 0, base_row_ = 0;  ///< next row to read; row number of the first sample held
    QElapsedTimer clock_;
};

}  // namespace app
