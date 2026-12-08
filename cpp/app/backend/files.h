#pragma once
// QML context object `files` (C++ app only; the Python app has no such object): configuration
// files and the About card. Experiment runs have their own file functions on `experiments`.
// Desktop reference: ui/main_window.py (Open / Save / Save as, config_path).
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QString>
#include <QUrl>

namespace app {

class SimulationBridge;
class ExperimentsBridge;

class FilesBridge : public QObject {
    Q_OBJECT
    /// File name of the configuration last opened or saved ("" for a built-in scenario or after
    /// another scenario was loaded); Save writes to it again.
    Q_PROPERTY(QString configName READ configName NOTIFY configPathChanged)
    /// Configuration files opened or saved lately, newest first: [{name, url}] (QSettings
    /// `quick/recent_configs`, at most kMaxRecent).
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    /// Use the system menu bar (Shell.qml loads NativeMenuBar.qml): default on macOS, never on
    /// Android or iOS; PENDULUM_NATIVE_MENU=1 / 0 in the environment forces it on / off.
    Q_PROPERTY(bool nativeMenu READ nativeMenu CONSTANT)
public:
    FilesBridge(SimulationBridge* sim, ExperimentsBridge* experiments, QObject* parent = nullptr);

    static constexpr int kMaxRecent = 8;

    QString configName() const;
    QVariantList recent() const;
    QString version() const;
    QString qtVersion() const;
    static bool nativeMenu();

    Q_INVOKABLE bool openConfig(const QUrl& url);
    Q_INVOKABLE bool saveConfig(const QUrl& url);
    /// Writes to the file of the last open / save; false when there is none (ask for a file).
    Q_INVOKABLE bool saveCurrent();
    Q_INVOKABLE QString suggestedConfigName() const;
    /// Menu, shortcuts and buttons ask for a file action by name; the dialogs live in QML
    /// (`FileDialogs.qml`), which answers the `asked` signal and calls the functions above:
    /// openConfig, saveConfig (writes to the current file, else asks like saveConfigAs),
    /// saveConfigAs, openRuns, saveRuns, exportRun (`index` = run).
    Q_INVOKABLE void ask(const QString& what, int index = -1);
    /// Opens an entry of `recent`; one that cannot be opened any more is dropped from the list.
    Q_INVOKABLE bool openRecent(const QUrl& url);
    Q_INVOKABLE void clearRecent();
    /// True when the configuration (with the experiment settings) differs from what was last
    /// opened, saved or loaded as a scenario. The exit dialog asks before such edits are lost.
    Q_INVOKABLE bool unsaved() const;
    /// The file dialog was closed without a choice (FileDialogs.qml).
    Q_INVOKABLE void pickerRejected() { Q_EMIT askCancelled(); }

Q_SIGNALS:
    void configPathChanged();
    void asked(const QString& what, int index);
    void recentChanged();
    void configSaved();    ///< a save succeeded (the exit dialog waits for it)
    void askCancelled();   ///< the save did not happen: dialog rejected or writing failed

private:
    void forget();
    std::string snapshot() const;
    void remember(const QUrl& url);
    void drop(const QUrl& url);

    SimulationBridge* sim_;
    ExperimentsBridge* experiments_;
    QUrl path_;
    std::string baseline_;   ///< snapshot() when the configuration was last opened, saved or replaced
    bool loading_ = false;
};

}  // namespace app
