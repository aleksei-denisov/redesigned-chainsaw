// Files bridges (backend/files, backend/fileio, experiment files): open and save a
// configuration, save, load and export experiment runs; also through the staged path that
// content:// documents use on Android. Headless.
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>

#include "backend/experiments.h"
#include "backend/fileio.h"
#include "backend/files.h"
#include "backend/parameters.h"
#include "backend/simulation.h"
#include "pendulum/simulation/scenarios.hpp"

using namespace app;

namespace {

QGuiApplication& qapp() {
    static int argc = 1;
    static char name[] = "pendulum_app_tests";
    static char* argv[] = {name, nullptr};
    static QGuiApplication a(argc, argv);
    return a;
}

bool waitFor(const std::function<bool()>& done, int timeout_ms = 60000) {
    for (int t = 0; t < timeout_ms && !done(); t += 20) {
        QThread::msleep(20);
        QCoreApplication::processEvents();
    }
    return done();
}

/// Counts a signal (the Qt Test module is not linked).
struct Count {
    template <typename Obj, typename Sig>
    Count(Obj* o, Sig sig) { QObject::connect(o, sig, [this] { ++count; }); }
    int count = 0;
};

struct Files : ::testing::Test {
    void SetUp() override {
        qapp();
        QCoreApplication::setOrganizationName("adenisov-tests");
        QSettings().remove("quick/recent_configs");
        sim = std::make_unique<SimulationBridge>(pendulum::scenario("single_cart_full"));
        controller = std::make_unique<ControllerBridge>(sim.get());
        experiments = std::make_unique<ExperimentsBridge>(sim.get(), controller.get());
        files = std::make_unique<FilesBridge>(sim.get(), experiments.get());
        QObject::connect(sim.get(), &SimulationBridge::message,
                         [this](const QString& k, const QString& t) { messages.push_back((k + ": " + t).toStdString()); });
    }
    void TearDown() override {
        files.reset();
        experiments.reset();
        controller.reset();
        sim.reset();
    }
    QUrl local(const QString& name) { return QUrl::fromLocalFile(dir.filePath(name)); }
    static std::string slurp(const QString& path) {
        std::ifstream in(path.toStdString());
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
    bool saidError() const {
        for (const auto& m : messages)
            if (m.rfind("error:", 0) == 0) return true;
        return false;
    }
    void runOnce(const char* name) {
        experiments->form()->apply("duration", 2.0);
        experiments->setName(name);
        experiments->run();
        ASSERT_TRUE(waitFor([&] { return !experiments->running(); }));
    }
    QTemporaryDir dir;
    std::unique_ptr<SimulationBridge> sim;
    std::unique_ptr<ControllerBridge> controller;
    std::unique_ptr<ExperimentsBridge> experiments;
    std::unique_ptr<FilesBridge> files;
    std::vector<std::string> messages;
};

}  // namespace

TEST_F(Files, ConfigurationRoundTripsThroughAFile) {
    const double kp = sim->session.config.controller.loops[0].kp;
    controller->form()->apply("loop0.kp", kp * 1.5);
    experiments->form()->apply("duration", 7.0);
    EXPECT_FALSE(files->saveCurrent());  // no file yet: the interface asks for one
    EXPECT_TRUE(files->saveConfig(local("mine.json")));
    EXPECT_EQ(files->configName(), "mine.json");

    sim->load(pendulum::scenario("double_cart_lqr"));  // something else
    EXPECT_EQ(sim->session.config.plant.nSegments(), 2);
    EXPECT_TRUE(files->openConfig(local("mine.json")));
    EXPECT_EQ(sim->session.config.plant.nSegments(), 1);
    EXPECT_DOUBLE_EQ(sim->session.config.controller.loops[0].kp, kp * 1.5);
    EXPECT_DOUBLE_EQ(experiments->settings().duration, 7.0);  // the experiment form comes along
    EXPECT_EQ(files->configName(), "mine.json");
    EXPECT_FALSE(saidError());
}

TEST_F(Files, ALaterSaveWritesToTheSameFileAndAnotherScenarioForgetsIt) {
    ASSERT_TRUE(files->saveConfig(local("a.json")));
    QFile::remove(dir.filePath("a.json"));
    EXPECT_TRUE(files->saveCurrent());
    EXPECT_TRUE(QFile::exists(dir.filePath("a.json")));
    sim->load(pendulum::scenario("triple_cart_lqr"));  // a built-in scenario replaces the configuration
    EXPECT_TRUE(files->configName().isEmpty());
    EXPECT_FALSE(files->saveCurrent());                 // would have overwritten a.json with the wrong thing
    EXPECT_EQ(files->suggestedConfigName().endsWith(".json"), true);
}

TEST_F(Files, AskingForAFileActionOpensADialogOnlyWhenNeeded) {
    std::vector<std::pair<QString, int>> asked;
    QObject::connect(files.get(), &FilesBridge::asked,
                     [&](const QString& what, int i) { asked.emplace_back(what, i); });
    files->ask("saveConfig");  // no file yet: the same as Save as
    ASSERT_EQ(asked.size(), 1u);
    EXPECT_EQ(asked[0].first, "saveConfigAs");
    ASSERT_TRUE(files->saveConfig(local("known.json")));
    files->ask("saveConfig");  // a file is known: written without a dialog
    EXPECT_EQ(asked.size(), 1u);
    files->ask("exportRun", 3);
    ASSERT_EQ(asked.size(), 2u);
    EXPECT_EQ(asked[1].first, "exportRun");
    EXPECT_EQ(asked[1].second, 3);
}

TEST_F(Files, ABadFileIsReportedAndNothingChanges) {
    {
        std::ofstream(dir.filePath("bad.json").toStdString()) << "{ not json";
    }
    const auto name = sim->session.config.name;
    EXPECT_FALSE(files->openConfig(local("bad.json")));
    EXPECT_FALSE(files->openConfig(local("missing.json")));
    EXPECT_TRUE(saidError());
    EXPECT_EQ(sim->session.config.name, name);
    EXPECT_TRUE(files->configName().isEmpty());
}

TEST_F(Files, ExperimentRunsSaveLoadAndExport) {
    runOnce("first");
    runOnce("second");
    ASSERT_EQ(experiments->results().size(), 2u);
    EXPECT_FALSE(experiments->exportCsv(5, local("x.csv")));  // no such run
    EXPECT_TRUE(experiments->saveRuns(local("runs.json")));
    EXPECT_TRUE(experiments->exportCsv(1, local("second.csv")));
    const auto csv = slurp(dir.filePath("second.csv"));
    EXPECT_EQ(csv.rfind("t,x,xd,theta1_deg,omega1_dps", 0), 0u) << csv.substr(0, 60);
    EXPECT_EQ(experiments->suggestedCsvName(1), "second.csv");

    experiments->clear();
    EXPECT_TRUE(experiments->results().empty());
    EXPECT_TRUE(experiments->loadRuns(local("runs.json")));
    ASSERT_EQ(experiments->results().size(), 2u);
    EXPECT_EQ(experiments->results()[0].name, "first");
    EXPECT_EQ(experiments->results()[1].name, "second");
    EXPECT_EQ(experiments->placeholder(), "Run 3");      // new runs carry on after the loaded ones
    EXPECT_NE(experiments->runs()[0].toMap()["color"], experiments->runs()[1].toMap()["color"]);

    EXPECT_TRUE(experiments->loadRuns(local("runs.json")));  // loading appends
    EXPECT_EQ(experiments->results().size(), 4u);
    EXPECT_FALSE(saidError());
}

TEST_F(Files, NothingToSaveAndNotARunsFile) {
    EXPECT_FALSE(experiments->saveRuns(local("none.json")));
    EXPECT_FALSE(QFile::exists(dir.filePath("none.json")));
    ASSERT_TRUE(files->saveConfig(local("config.json")));  // a valid configuration is not a runs file
    EXPECT_FALSE(experiments->loadRuns(local("config.json")));
    EXPECT_TRUE(saidError());
}

TEST_F(Files, StagedPathForDocumentsThatAreNotLocalFiles) {
    // an address without the file scheme is handled like a content:// document: it goes
    // through a temporary file and QFile
    const QUrl doc(dir.filePath("doc.json"));
    ASSERT_FALSE(doc.isLocalFile());
    EXPECT_TRUE(files->saveConfig(doc));
    EXPECT_FALSE(slurp(dir.filePath("doc.json")).empty());
    sim->load(pendulum::scenario("double_cart_lqr"));
    EXPECT_TRUE(files->openConfig(doc));
    EXPECT_EQ(sim->session.config.plant.nSegments(), 1);

    runOnce("staged");
    EXPECT_TRUE(experiments->saveRuns(QUrl(dir.filePath("runs.json"))));
    experiments->clear();
    EXPECT_TRUE(experiments->loadRuns(QUrl(dir.filePath("runs.json"))));
    EXPECT_EQ(experiments->results().size(), 1u);
    EXPECT_FALSE(saidError());
}

TEST_F(Files, RecentFilesAreRemembered) {
    EXPECT_TRUE(files->recent().isEmpty());
    ASSERT_TRUE(files->saveConfig(local("one.json")));
    ASSERT_TRUE(files->saveConfig(local("two.json")));
    ASSERT_TRUE(files->openConfig(local("one.json")));  // opening moves it to the front
    auto names = [&] {
        QStringList out;
        for (const auto& v : files->recent()) out << v.toMap()["name"].toString();
        return out;
    };
    EXPECT_EQ(names(), (QStringList{"one.json", "two.json"}));
    EXPECT_EQ(files->recent()[0].toMap()["url"].toUrl(), local("one.json"));

    Count spy(files.get(), &FilesBridge::recentChanged);
    for (int i = 0; i < FilesBridge::kMaxRecent + 3; ++i) ASSERT_TRUE(files->saveConfig(local(QString("f%1.json").arg(i))));
    EXPECT_EQ(files->recent().size(), FilesBridge::kMaxRecent);  // the oldest fall off
    EXPECT_EQ(names().first(), QString("f%1.json").arg(FilesBridge::kMaxRecent + 2));
    EXPECT_GT(spy.count, 0);

    files->clearRecent();
    EXPECT_TRUE(files->recent().isEmpty());
}

TEST_F(Files, ARecentFileThatIsGoneIsDropped) {
    ASSERT_TRUE(files->saveConfig(local("gone.json")));
    ASSERT_TRUE(files->saveConfig(local("stays.json")));
    QFile::remove(dir.filePath("gone.json"));
    EXPECT_FALSE(files->openRecent(local("gone.json")));
    EXPECT_TRUE(saidError());
    ASSERT_EQ(files->recent().size(), 1);
    EXPECT_EQ(files->recent()[0].toMap()["name"].toString(), "stays.json");
    EXPECT_TRUE(files->openRecent(local("stays.json")));
}

TEST_F(Files, UnsavedEditsAreNoticedUntilSavedOrReplaced) {
    EXPECT_FALSE(files->unsaved());                      // a scenario just as it starts
    const double kp = sim->session.config.controller.loops[0].kp;
    controller->form()->apply("loop0.kp", kp * 2);
    EXPECT_TRUE(files->unsaved());
    controller->form()->apply("loop0.kp", kp);            // edited back: nothing to lose
    EXPECT_FALSE(files->unsaved());

    experiments->form()->apply("duration", 9.0);          // the experiment settings count as well
    EXPECT_TRUE(files->unsaved());

    Count saved(files.get(), &FilesBridge::configSaved);
    ASSERT_TRUE(files->saveConfig(local("s.json")));
    EXPECT_EQ(saved.count, 1);
    EXPECT_FALSE(files->unsaved());

    controller->form()->apply("loop0.kp", kp * 3);
    EXPECT_TRUE(files->unsaved());
    sim->load(pendulum::scenario("double_cart_lqr"));     // another scenario replaces the edits
    QCoreApplication::processEvents();
    EXPECT_FALSE(files->unsaved());

    controller->form()->apply("loop0.kp", sim->session.config.controller.loops[0].kp * 2);
    ASSERT_TRUE(files->unsaved());
    ASSERT_TRUE(files->openConfig(local("s.json")));      // so does opening a file
    EXPECT_FALSE(files->unsaved());
}

TEST_F(Files, AFailedOrCancelledSaveIsAnnounced) {
    Count cancelled(files.get(), &FilesBridge::askCancelled);
    Count saved(files.get(), &FilesBridge::configSaved);
    EXPECT_FALSE(files->saveConfig(QUrl::fromLocalFile(dir.filePath("no/such/folder/x.json"))));
    EXPECT_EQ(cancelled.count, 1);
    files->pickerRejected();
    EXPECT_EQ(cancelled.count, 2);
    EXPECT_EQ(saved.count, 0);
}

TEST(FileIo, TheNativeMenuFollowsThePlatformAndCanBeForced) {
    qunsetenv("PENDULUM_NATIVE_MENU");
#ifdef Q_OS_MACOS
    EXPECT_TRUE(FilesBridge::nativeMenu());
#else
    EXPECT_FALSE(FilesBridge::nativeMenu());
#endif
    qputenv("PENDULUM_NATIVE_MENU", "1");
    EXPECT_TRUE(FilesBridge::nativeMenu());
    qputenv("PENDULUM_NATIVE_MENU", "0");
    EXPECT_FALSE(FilesBridge::nativeMenu());
    qunsetenv("PENDULUM_NATIVE_MENU");
}

TEST(FileIo, DisplayNames) {
    EXPECT_EQ(fileio::displayName(QUrl::fromLocalFile("/tmp/some dir/a.json")), "a.json");
    EXPECT_EQ(fileio::displayName(QUrl("content://com.android.providers.externalstorage.documents/document/"
                                       "primary%3ADocuments%2Frun%201.csv")),
              "run 1.csv");
}
