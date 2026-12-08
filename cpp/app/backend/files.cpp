#include "backend/files.h"

#include <QCoreApplication>

#include "backend/experiments.h"
#include "backend/fileio.h"
#include "backend/simulation.h"
#include "pendulum/io/config_json.hpp"
#include "pendulum/session/plot.hpp"

namespace app {

FilesBridge::FilesBridge(SimulationBridge* sim, ExperimentsBridge* experiments, QObject* parent)
    : QObject(parent), sim_(sim), experiments_(experiments) {
    // another scenario replaced the configuration: Save must not overwrite the old file
    connect(sim_, &SimulationBridge::configChanged, this, [this] {
        if (!loading_) forget();
    });
}

QString FilesBridge::configName() const { return path_.isEmpty() ? QString() : fileio::displayName(path_); }

QString FilesBridge::version() const { return QCoreApplication::applicationVersion(); }

QString FilesBridge::qtVersion() const { return QString::fromLatin1(qVersion()); }

void FilesBridge::forget() {
    if (path_.isEmpty()) return;
    path_.clear();
    Q_EMIT configPathChanged();
}

bool FilesBridge::openConfig(const QUrl& url) {
    pendulum::AppConfig cfg;
    QString error;
    if (!fileio::read(url, [&](const std::string& path) { cfg = pendulum::io::loadConfig(path); }, &error)) {
        Q_EMIT sim_->message("error", QStringLiteral("Could not open the configuration: %1").arg(error));
        return false;
    }
    loading_ = true;
    const bool ok = sim_->load(cfg);
    loading_ = false;
    if (!ok) return false;  // the bridge already reported why
    path_ = url;
    Q_EMIT configPathChanged();
    Q_EMIT sim_->message("info", QStringLiteral("Opened %1").arg(fileio::displayName(url)));
    return true;
}

bool FilesBridge::saveConfig(const QUrl& url) {
    pendulum::AppConfig cfg = sim_->session.config;
    cfg.experiment = experiments_->settings();  // the experiment form is edited apart from the session
    QString error;
    if (!fileio::write(url, [&](const std::string& path) { pendulum::io::saveConfig(cfg, path); }, &error)) {
        Q_EMIT sim_->message("error", QStringLiteral("Could not save the configuration: %1").arg(error));
        return false;
    }
    if (path_ != url) {
        path_ = url;
        Q_EMIT configPathChanged();
    }
    Q_EMIT sim_->message("info", QStringLiteral("Saved %1").arg(fileio::displayName(url)));
    return true;
}

bool FilesBridge::saveCurrent() { return !path_.isEmpty() && saveConfig(path_); }

void FilesBridge::ask(const QString& what, int index) {
    if (what == "saveConfig" && saveCurrent()) return;  // a file is known: just write it
    Q_EMIT asked(what == "saveConfig" ? QStringLiteral("saveConfigAs") : what, index);
}

QString FilesBridge::suggestedConfigName() const {
    if (!path_.isEmpty()) return fileio::displayName(path_);
    const auto slug = pendulum::session::plot::slug(sim_->session.config.name);
    return QString::fromStdString(slug.empty() ? "my_configuration" : slug) + QStringLiteral(".json");
}

}  // namespace app
