#pragma once
// QML context object `files` (C++ app only; the Python app has no such object): configuration
// files and the About card. Experiment runs have their own file functions on `experiments`.
// Desktop reference: ui/main_window.py (Open / Save / Save as, config_path).
#include <QObject>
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
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
public:
    FilesBridge(SimulationBridge* sim, ExperimentsBridge* experiments, QObject* parent = nullptr);

    QString configName() const;
    QString version() const;
    QString qtVersion() const;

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

Q_SIGNALS:
    void configPathChanged();
    void asked(const QString& what, int index);

private:
    void forget();

    SimulationBridge* sim_;
    ExperimentsBridge* experiments_;
    QUrl path_;
    bool loading_ = false;
};

}  // namespace app
