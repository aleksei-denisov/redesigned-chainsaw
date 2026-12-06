// The `explorer` bridge: the long recording of a live run, freeze and resume, reset, saving
// CSV and PNG, experiment runs and small charts. Headless.
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <functional>
#include <memory>

#include "backend/autotune.h"
#include "backend/experiments.h"
#include "backend/explorer.h"
#include "backend/graphmath.h"
#include "backend/parameters.h"
#include "backend/simulation.h"
#include "pendulum/simulation/scenarios.hpp"

using namespace app;

namespace {

QGuiApplication& qapp() {
    if (auto* a = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) return *a;
    static int argc = 1;
    static char name[] = "pendulum_app_tests";
    static char* argv[] = {name, nullptr};
    static QGuiApplication a(argc, argv);
    return a;
}

bool waitFor(const std::function<bool()>& done, int timeout_ms = 60000) {
    for (int t = 0; t < timeout_ms && !done(); t += 5) {
        QThread::msleep(5);
        QCoreApplication::processEvents();
    }
    return done();
}

struct ExplorerTest : ::testing::Test {
    void SetUp() override {
        qapp();
        QCoreApplication::setOrganizationName("adenisov-tests");
        sim = std::make_unique<SimulationBridge>(pendulum::scenario("single_cart_full"));
        graphs = std::make_unique<GraphsBridge>(sim.get());
        controller = std::make_unique<ControllerBridge>(sim.get());
        autotune = std::make_unique<AutotuneBridge>(sim.get(), controller.get());
        experiments = std::make_unique<ExperimentsBridge>(sim.get(), controller.get());
        explorer = std::make_unique<ExplorerBridge>(sim.get(), graphs.get(), experiments.get(), autotune.get());
        explorer->setSize(1000, 500);
    }
    void TearDown() override {
        graphs->shutdown();
        explorer.reset();
        experiments.reset();
        autotune.reset();
        controller.reset();
        graphs.reset();
        sim.reset();
    }
    /// Advance the paused simulation; in chunks the 30 s live buffer can hold.
    void run(double seconds) {
        const double dt = sim->session.config.simulation.dt;
        long left = std::lround(seconds / dt);
        while (left > 0) {
            const long n = std::min<long>(left, std::lround(20.0 / dt));
            const long target = sim->host().stats().steps + n;
            sim->host().send(cmd::Steps{static_cast<int>(n)});
            ASSERT_TRUE(waitFor([&] { return sim->host().stats().steps >= target; }));
            left -= n;
        }
    }
    const std::vector<double>& t() const { return *explorer->state().curves().front().x; }

    std::unique_ptr<SimulationBridge> sim;
    std::unique_ptr<GraphsBridge> graphs;
    std::unique_ptr<ControllerBridge> controller;
    std::unique_ptr<AutotuneBridge> autotune;
    std::unique_ptr<ExperimentsBridge> experiments;
    std::unique_ptr<ExplorerBridge> explorer;
};

QByteArray readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

}  // namespace

TEST_F(ExplorerTest, KeepsTheWholeRunFreezesAndFollows) {
    run(50.0);  // more than the 30 s live buffer
    explorer->openGraph("control", {QColor(Qt::blue), QColor(Qt::red)});
    ASSERT_TRUE(explorer->isOpen());
    EXPECT_TRUE(explorer->live());
    EXPECT_EQ(explorer->legend().size(), 3);
    EXPECT_NEAR(t().front(), 0.0, 1e-9);
    EXPECT_NEAR(t().back(), 50.0, 0.01);
    EXPECT_NEAR(explorer->state().view().x0, 40.0, 0.01);  // the card's 10 s window

    explorer->setLive(false);
    const auto frozen = t().size();
    run(10.0);
    explorer->pull();
    EXPECT_EQ(t().size(), frozen);  // frozen, while the simulation ran on
    explorer->setLive(true);
    EXPECT_NEAR(t().back(), 60.0, 0.01);
    EXPECT_NEAR(explorer->state().view().x1, 60.0, 0.01);

    sim->reset();
    ASSERT_TRUE(waitFor([&] { return sim->host().stats().t == 0.0; }));
    run(2.0);
    explorer->pull();
    EXPECT_LT(t().back(), 2.1);  // a new recording
    explorer->close();
    EXPECT_FALSE(explorer->isOpen());
}

TEST_F(ExplorerTest, DrawsReadsAndSaves) {
    run(5.0);
    explorer->openGraph("angle", {QColor(Qt::blue)});
    explorer->render();
    EXPECT_TRUE(explorer->hasData());
    EXPECT_FALSE(explorer->yTicks().isEmpty());
    EXPECT_FALSE(explorer->xTicks().isEmpty());
    ASSERT_GE(explorer->curves().size(), 2u);  // saturation shade, then the curve
    EXPECT_FALSE(explorer->curves()[1].empty());
    explorer->touches({QVariantMap{{"id", 1}, {"x", 800.0}, {"y", 100.0}}});
    explorer->touches({});
    explorer->render();
    EXPECT_NEAR(explorer->cursorX(), 800.0, 1.0);
    EXPECT_EQ(explorer->readout().size(), 2);

    QTemporaryDir dir;
    EXPECT_EQ(explorer->fileName(".csv"), "angle.csv");
    ASSERT_TRUE(explorer->saveData(QUrl::fromLocalFile(dir.filePath("a.csv"))));
    const QByteArray csv = readAll(dir.filePath("a.csv"));
    EXPECT_TRUE(csv.startsWith("t_s,"));
    EXPECT_GE(csv.count('\n'), 1000);  // 5 s at 200 Hz
    QImage image(20, 10, QImage::Format_ARGB32);
    image.fill(Qt::red);
    ASSERT_TRUE(explorer->saveImage(image, QUrl::fromLocalFile(dir.filePath("a.png"))));
    EXPECT_EQ(QImage(dir.filePath("a.png")).size(), QSize(20, 10));
    EXPECT_FALSE(explorer->saveData(QUrl::fromLocalFile(dir.filePath("no/such/dir.csv"))));
}

TEST_F(ExplorerTest, ATileWithTwoUnitsHasARightAxis) {
    run(5.0);
    graph::Spec spec;
    spec.signals = {"theta1", "x"};
    explorer->openView(graphs->tileView("tile", spec), {QColor(Qt::blue), QColor(Qt::red)});
    ASSERT_TRUE(explorer->isOpen());
    explorer->render();
    EXPECT_TRUE(explorer->state().rightFactor().has_value());
    EXPECT_EQ(explorer->rightTicks().size(), explorer->yTicks().size());
}

TEST_F(ExplorerTest, ExperimentRunsAndSmallCharts) {
    experiments->run();
    ASSERT_TRUE(waitFor([&] {
        experiments->poll();
        return !experiments->running();
    }));
    explorer->openExperiment("error", "Control error θ1", "°", {QColor(Qt::green)}, {1.0, -1.0});
    ASSERT_TRUE(explorer->isOpen());
    EXPECT_FALSE(explorer->canFollow());
    EXPECT_GT(t().size(), 600u);  // every sample, not the thinned card
    explorer->render();
    EXPECT_EQ(explorer->hlines().size(), 2);

    explorer->openSeries("Candidates", "N", "candidate",
                         {QVariantMap{{"ys", QVariantList{1.0, std::nan(""), 3.0}}, {"dots", true},
                                      {"color", QColor(Qt::black)}}},
                         {});
    explorer->render();
    EXPECT_EQ(t().size(), 3u);
    EXPECT_EQ(explorer->curves().back().vertices.size(), 8u);  // two dots, the NaN skipped
}

TEST_F(ExplorerTest, ThirtyMinuteRecording) {
    sim->applyOperations({});
    run(1800.0);
    QElapsedTimer timer;
    timer.start();
    explorer->openGraph("control", {QColor(Qt::blue)});
    const double open_ms = timer.nsecsElapsed() * 1e-6;
    EXPECT_GE(t().size(), 350'000u);
    explorer->fit();
    explorer->render();
    const double all_ms = explorer->lastMs();
    explorer->setLive(false);
    explorer->wheel(500, 250, 20, false);
    explorer->render();
    std::printf("30 min recording: open %.1f ms, draw everything %.2f ms, draw zoomed %.2f ms\n", open_ms, all_ms,
                explorer->lastMs());
}

// A controller that flips between the actuator limits at the sample rate gets a warning, once.
TEST(ChatterWarning, ShownForTheContinuousDesignOnly) {
    qapp();
    QCoreApplication::setOrganizationName("adenisov-tests");
    const auto run = [](const pendulum::AppConfig& cfg) {
        SimulationBridge sim(cfg);
        int chatter = 0;
        QObject::connect(&sim, &SimulationBridge::message, [&](const QString& kind, const QString& text) {
            if (kind == "warning" && text.contains("controller rate")) ++chatter;
        });
        sim.setSpeed(8.0);
        sim.setRunning(true);
        for (int i = 0; i < 400; ++i) {  // about 2 s of wall time = 16 s of simulated time at 8x
            QThread::msleep(5);
            sim.advance();
            QCoreApplication::processEvents();
        }
        return chatter;
    };
    EXPECT_EQ(run(pendulum::classicScenario("double_fixed_lqr")), 1);
    EXPECT_EQ(run(pendulum::scenario("double_fixed_lqr")), 0);
}

// A dashed curve that scrolls keeps its dashes on the data: shifting x and the offset together
// draws the same segments (before, the dashes stayed on the screen and crawled along the line).
TEST(Dashes, StayOnTheDataWhileScrolling) {
    std::vector<double> x, y, shifted;
    for (int i = 0; i < 200; ++i) {
        x.push_back(i * 1.7);
        y.push_back(10.0);
        shifted.push_back(i * 1.7 - 123.4);
    }
    const auto a = graph::stroke(x, y, 2.0, 1.0, {255, 0, 0, 255}, 8.0, nullptr, 0.0);
    const auto b = graph::stroke(shifted, y, 2.0, 1.0, {255, 0, 0, 255}, 8.0, nullptr, 123.4);
    EXPECT_EQ(a.indices, b.indices);
    EXPECT_LT(a.indices.size(), 18u * 199u);  // dashed: some segments are left out
}

// The rubber-band punch: the push force along the flight, at the point that was hit.
TEST(Punch, KnocksThePendulumAlongTheFlight) {
    qapp();
    QCoreApplication::setOrganizationName("adenisov-tests");
    auto cfg = pendulum::scenario("single_cart_full");
    cfg.controller.enabled = false;
    const auto run = [&](bool punch, double dx, double dy) {
        SimulationBridge sim(cfg);
        QString text;
        QObject::connect(&sim, &SimulationBridge::message, [&](const QString&, const QString& t) { text = t; });
        if (punch) sim.punchAt(dx, dy, 0, 0.7);
        sim.setRunning(true);
        for (int i = 0; i < 100; ++i) {
            QThread::msleep(2);
            sim.advance();
            QCoreApplication::processEvents();
        }
        sim.setRunning(false);
        return std::make_pair(sim.th1(), text);
    };
    const auto [still, none] = run(false, 0, 0);
    const auto [right, msg] = run(true, 1.0, -0.3);  // to the right and up on the screen
    const auto [left, msg2] = run(true, -1.0, -0.3);
    EXPECT_TRUE(msg.startsWith("Punch 2.50 N at +17°")) << msg.toStdString();
    EXPECT_GT(right, still);
    EXPECT_LT(left, still);
    (void)none;
    (void)msg2;
}
