import QtQuick
import PendulumApp 1.0
import Instrument 1.0

// Root window. Shows the loading screen on the very first frame; the app shell (and
// with it the Simulate screen) is built once the backend is ready and fades in. Only App and Settings exist when this file loads.
Window {
    id: root
    visible: true
    width: 1138
    height: 637
    title: "Pendulum Quick"
    color: Theme.background

    property int swaps: 0                 // frames presented (read by the performance test)
    property bool askExit: false          // set by Python on Back from the Simulate screen
    property bool shellReported: false
    // C++ app: edits not saved to a configuration file are offered a save before the exit
    property bool unsavedAtExit: false
    property bool exitAfterSave: false
    onAskExitChanged: if (askExit) unsavedAtExit = typeof files !== "undefined" && files.unsaved()

    onFrameSwapped: {
        swaps += 1
        if (swaps === 1)
            App.loadingFrame()
        else if (!shellReported && shell.status === Loader.Ready && loading.opacity === 0) {
            shellReported = true
            App.shellFrame()
        }
    }

    // Android Back that no item handled: navigate instead of closing
    onClosing: (close) => {
        if (App.ready && !exitDialog.confirmed) {
            close.accepted = false
            if (Qt.platform.os === "android")
                App.back()                              // Back goes up a level first
            else
                askExit = true                          // the desktop's close button asks right away
        }
    }

    // vsync-driven frame loop at the display rate (below it, frames are scheduled from
    // the last swap, see backend/frames.py); lives here because this file is loaded first
    FrameAnimation {
        running: shell.status === Loader.Ready && shell.item.framesContinuous
        onTriggered: shell.item.vsync()
    }

    // Built once the backend exists, i.e. after the loading screen's first frame.
    Loader {
        id: shell
        anchors.fill: parent
        active: App.ready
        source: "Shell.qml"
        opacity: status === Loader.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fade } }
        onLoaded: {
            item.forceActiveFocus()
            App.shellReady()
        }
        onStatusChanged: if (status === Loader.Error) App.shellFailed()
    }

    // ------------------------------------------------------------ loading screen
    Rectangle {
        id: loading
        anchors.fill: parent
        color: Theme.background
        visible: opacity > 0
        opacity: shell.status === Loader.Ready ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.fade } }

        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Theme.pad, 420)
            spacing: 14
            Text {
                text: "Inverted Pendulum"
                color: Theme.text
                font.family: Theme.uiFont
                font.pixelSize: 28
                font.weight: Font.DemiBold
            }
            Caption { text: "Simulator" }
            Rectangle {
                width: parent.width
                height: 4
                radius: 2
                color: Theme.border
                Rectangle {
                    width: parent.width * App.progress
                    height: parent.height
                    radius: 2
                    color: Theme.accent
                    Behavior on width { NumberAnimation { duration: Theme.fade } }
                }
            }
            Text {
                width: parent.width
                text: App.status
                color: Theme.textMuted
                font.family: Theme.uiFont
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
        }

        // safe mode: what the previous (unfinished) start recorded
        Rectangle {
            anchors.fill: parent
            anchors.margins: Theme.pad
            visible: App.previousReport.length > 0
            radius: Theme.radiusPanel
            color: Theme.surface
            border.color: Theme.border
            Text {
                id: previousTitle
                x: Theme.pad
                y: Theme.pad
                text: "The previous start did not finish"
                color: Theme.text
                font.family: Theme.uiFont
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: Theme.pad
                y: Theme.pad - 6
                spacing: 10
                Btn { text: App.previousCopied ? "Copied" : "Copy report"; filled: true; onClicked: App.copyPreviousReport() }
                Btn { text: "Continue"; onClicked: App.continueStart() }
            }
            Flickable {
                anchors.fill: parent
                anchors.margins: Theme.pad
                anchors.topMargin: 70
                clip: true
                contentWidth: width
                contentHeight: previousText.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                Text {
                    id: previousText
                    width: parent.width
                    text: App.previousReport
                    color: Theme.text
                    font.family: Theme.monoFont
                    font.pixelSize: 12
                    wrapMode: Text.WrapAnywhere
                }
            }
        }
    }

    // ------------------------------------------------------------- exit dialog
    Shortcut { sequence: "Esc"; enabled: root.askExit; onActivated: root.askExit = false }
    Rectangle {
        id: exitDialog
        property bool confirmed: false
        anchors.fill: parent
        visible: root.askExit
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.35)
        TapHandler { onTapped: root.askExit = false }
        Card {
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Theme.pad, 380)
            height: dialogColumn.implicitHeight + 2 * Theme.pad
            TapHandler {}                         // taps on the card do not close it
            Column {
                id: dialogColumn
                x: Theme.pad
                y: Theme.pad
                width: parent.width - 2 * Theme.pad
                spacing: Theme.gap
                Text {
                    text: root.unsavedAtExit ? "Save changes?" : "Exit the app?"
                    color: Theme.text
                    font.family: Theme.uiFont
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                }
                Body {
                    width: parent.width
                    color: Theme.textMuted
                    text: root.unsavedAtExit
                          ? "The configuration" + (files.configName.length ? " " + files.configName : "")
                            + " has changes that are not saved."
                          : "The simulation stops."
                }
                Row {
                    anchors.right: parent.right
                    spacing: 10
                    Btn { text: "Cancel"; onClicked: root.askExit = false }
                    Btn {
                        text: root.unsavedAtExit ? "Don't save" : "Exit"
                        filled: !root.unsavedAtExit
                        onClicked: {
                            exitDialog.confirmed = true
                            Qt.quit()
                        }
                    }
                    Btn {
                        visible: root.unsavedAtExit
                        text: "Save"
                        filled: true
                        onClicked: {
                            root.exitAfterSave = true
                            root.askExit = false
                            files.ask("saveConfig")       // exits when saved; asks again if it was cancelled
                        }
                    }
                }
            }
        }
    }

    Connections {                                 // the answer of the save started by the exit dialog
        target: typeof files !== "undefined" ? files : null
        function onConfigSaved() {
            if (root.exitAfterSave) {
                exitDialog.confirmed = true
                Qt.quit()
            }
        }
        function onAskCancelled() {
            if (root.exitAfterSave) {
                root.exitAfterSave = false
                root.askExit = true
            }
        }
    }
}
