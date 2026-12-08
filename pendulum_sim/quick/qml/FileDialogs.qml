import QtCore
import QtQuick
import QtQuick.Dialogs

// The system file dialogs for configurations and experiment runs (C++ app only: the Python
// app has no `files` object, and AppMenu.qml, which loads this, is created only with it).
// Menu, shortcuts and buttons call files.ask(...); the answer is the `asked` signal.
// While a dialog is open the app may go to the background (Android): explorer.picking tells
// the app not to stop a running search for that.
Item {
    function start(dialog, name) {
        explorer.picking = true
        var folder = StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        dialog.currentFolder = folder
        if (name !== undefined)
            dialog.selectedFile = folder + "/" + name
        dialog.open()
    }

    Connections {
        target: files
        function onAsked(what, index) {
            if (what === "openConfig") start(openConfig)
            else if (what === "saveConfigAs") start(saveConfig, files.suggestedConfigName())
            else if (what === "openRuns") start(openRuns)
            else if (what === "saveRuns") start(saveRuns, "experiments.json")
            else if (what === "exportRun") { exportRun.run = index; start(exportRun, experiments.suggestedCsvName(index)) }
        }
    }

    component Open: FileDialog {
        fileMode: FileDialog.OpenFile
        onRejected: explorer.picking = false
    }
    component Save: FileDialog {
        fileMode: FileDialog.SaveFile
        onRejected: { explorer.picking = false; files.pickerRejected() }   // the exit dialog waits for a save
    }

    Open {
        id: openConfig
        title: "Open configuration"
        nameFilters: ["Configuration (*.json)"]
        onAccepted: { explorer.picking = false; files.openConfig(selectedFile) }
    }
    Save {
        id: saveConfig
        title: "Save configuration"
        defaultSuffix: "json"
        nameFilters: ["Configuration (*.json)"]
        onAccepted: { explorer.picking = false; files.saveConfig(selectedFile) }
    }
    Open {
        id: openRuns
        title: "Load experiment runs"
        nameFilters: ["Experiment runs (*.json)"]
        onAccepted: { explorer.picking = false; experiments.loadRuns(selectedFile) }
    }
    Save {
        id: saveRuns
        title: "Save experiment runs"
        defaultSuffix: "json"
        nameFilters: ["Experiment runs (*.json)"]
        onAccepted: { explorer.picking = false; experiments.saveRuns(selectedFile) }
    }
    Save {
        id: exportRun
        property int run: -1
        title: "Export the run as CSV"
        defaultSuffix: "csv"
        nameFilters: ["CSV (*.csv)"]
        onAccepted: { explorer.picking = false; experiments.exportCsv(run, selectedFile) }
    }
}
