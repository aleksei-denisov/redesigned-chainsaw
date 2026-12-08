#include "backend/files.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QSettings>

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
        if (loading_) return;
        forget();
        // the other bridges (the experiment form) take the new configuration in their own
        // handlers of this signal: look at the result after they have all run
        QMetaObject::invokeMethod(this, [this] { baseline_ = snapshot(); }, Qt::QueuedConnection);
    });
    baseline_ = snapshot();
}

std::string FilesBridge::snapshot() const {
    pendulum::AppConfig cfg = sim_->session.config;
    cfg.experiment = experiments_->settings();  // the experiment form is edited apart from the session
    return pendulum::io::toJson(cfg).dump();
}

bool FilesBridge::unsaved() const { return snapshot() != baseline_; }

QVariantList FilesBridge::recent() const {
    QVariantList out;
    for (const QString& text : QSettings().value("quick/recent_configs").toStringList()) {
        const QUrl url(text);
        out.push_back(QVariantMap{{"name", fileio::displayName(url)}, {"url", url}});
    }
    return out;
}

void FilesBridge::remember(const QUrl& url) {
    QStringList list = QSettings().value("quick/recent_configs").toStringList();
    list.removeAll(url.toString());
    list.prepend(url.toString());
    while (list.size() > kMaxRecent) list.removeLast();
    QSettings().setValue("quick/recent_configs", list);
    Q_EMIT recentChanged();
}

void FilesBridge::drop(const QUrl& url) {
    QStringList list = QSettings().value("quick/recent_configs").toStringList();
    if (list.removeAll(url.toString()) == 0) return;
    QSettings().setValue("quick/recent_configs", list);
    Q_EMIT recentChanged();
}

void FilesBridge::clearRecent() {
    QSettings().remove("quick/recent_configs");
    Q_EMIT recentChanged();
}

bool FilesBridge::openRecent(const QUrl& url) {
    if (openConfig(url)) return true;
    drop(url);  // moved or deleted: do not offer it again
    return false;
}

QString FilesBridge::configName() const { return path_.isEmpty() ? QString() : fileio::displayName(path_); }

QString FilesBridge::version() const { return QCoreApplication::applicationVersion(); }

bool FilesBridge::nativeMenu() {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    return false;
#else
    const QByteArray forced = qgetenv("PENDULUM_NATIVE_MENU").trimmed().toLower();
    if (!forced.isEmpty()) return forced == "1" || forced == "true" || forced == "on";
#  ifdef Q_OS_MACOS
    return true;
#  else
    return false;
#  endif
#endif
}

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
    baseline_ = snapshot();
    remember(url);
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
        Q_EMIT askCancelled();
        return false;
    }
    baseline_ = pendulum::io::toJson(cfg).dump();
    remember(url);
    if (path_ != url) {
        path_ = url;
        Q_EMIT configPathChanged();
    }
    Q_EMIT sim_->message("info", QStringLiteral("Saved %1").arg(fileio::displayName(url)));
    Q_EMIT configSaved();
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
