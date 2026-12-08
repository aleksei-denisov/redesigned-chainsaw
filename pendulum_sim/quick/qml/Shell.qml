import QtQuick
import QtQuick.Layouts
import PendulumApp 1.0
import Instrument 1.0

// App shell: the screens (each built when first opened) and the bottom dock with the
// navigation tabs and the run controls. Every vsync goes to frames.vsync() (frame
// pacing decides whether a new frame is shown).
Item {
    id: shell
    focus: true
    readonly property bool wide: width >= height
    property bool reportOpen: false
    property bool menuOpen: false             // the desktop menu and About (AppMenu.qml, C++ app)
    property bool aboutOpen: false
    readonly property real dockHeight: dock.height
    readonly property bool hasFiles: typeof files !== "undefined"
    // the system menu bar (C++ desktop app): when it is up, it owns the key equivalents
    readonly property bool nativeMenuActive: nativeMenuLoader.status === Loader.Ready
    signal fitView()                          // Ctrl+0 and the menu: the pendulum view fits again
    readonly property bool navigable: !bench.running && !autotune.busy
    property bool pushForceOpen: false
    // Left / Right: push at Settings.pushHeight (share of the pendulum's length from the pivot)
    function pushButton(direction) {
        var h = Settings.pushHeight
        var lens = sim.lengths, total = 0
        for (var i = 0; i < lens.length; ++i) total += lens[i]
        if (h >= 0.999 || total <= 0) {
            sim.push(direction)
            return
        }
        var at = h * total
        for (var j = 0; j < lens.length; ++j) {
            if (at <= lens[j] || j === lens.length - 1) {
                sim.pushAt(direction, j, Math.min(1, at / lens[j]))
                return
            }
            at -= lens[j]
        }
    }
    // the full-screen graph explorer (C++ app only: the Python app has no `explorer`)
    readonly property bool hasExplorer: typeof explorer !== "undefined"
    readonly property bool exploring: hasExplorer && explorer.open

    Keys.onBackPressed: (event) => {
        event.accepted = true
        if (exploring)
            explorer.close()
        else if (reportOpen)
            reportOpen = false
        else if (pushForceOpen)
            pushForceOpen = false
        else if (panel.selected.length)
            panel.selected = ""                 // close the tile editor …
        else if (panel.editing)
            panel.editing = false               // … then leave the panel's edit mode
        else
            App.back()
    }

    // keyboard shortcuts (both apps); the same keys as the desktop app
    Shortcut { sequence: "Space"; onActivated: sim.toggle() }
    Shortcut { sequence: "F5"; onActivated: sim.start() }
    Shortcut { sequence: "F6"; onActivated: sim.pause() }
    Shortcut { sequence: "Ctrl+R"; enabled: !shell.nativeMenuActive; onActivated: sim.reset() }
    Shortcut { sequence: "Ctrl+Shift+R"; enabled: !shell.nativeMenuActive; onActivated: sim.restart() }
    Shortcut { sequence: "F7"; enabled: !shell.nativeMenuActive; onActivated: sim.step() }
    Shortcut { sequence: "Ctrl+Left"; enabled: !shell.nativeMenuActive; onActivated: shell.pushButton(-1) }
    Shortcut { sequence: "Ctrl+Right"; enabled: !shell.nativeMenuActive; onActivated: shell.pushButton(1) }
    Shortcut { sequence: "Ctrl+0"; enabled: !shell.nativeMenuActive; onActivated: shell.fitView() }
    // Ctrl+1 … Ctrl+7: the screens (a Shortcut is no Item, so no Repeater)
    Shortcut { sequence: "Ctrl+1"; enabled: shell.navigable && !shell.nativeMenuActive; onActivated: App.screen = "simulate" }
    Shortcut { sequence: "Ctrl+2"; enabled: shell.navigable && !shell.nativeMenuActive; onActivated: App.screen = "graphs" }
    Shortcut { sequence: "Ctrl+3"; enabled: shell.navigable && !shell.nativeMenuActive; onActivated: App.screen = "controller" }
    Shortcut { sequence: "Ctrl+4"; enabled: shell.navigable && !shell.nativeMenuActive; onActivated: App.screen = "model" }
    Shortcut { sequence: "Ctrl+5"; enabled: shell.navigable && !shell.nativeMenuActive; onActivated: App.screen = "autotune" }
    Shortcut { sequence: "Ctrl+6"; enabled: shell.navigable && !shell.nativeMenuActive; onActivated: App.screen = "experiments" }
    Shortcut { sequence: "Ctrl+7"; enabled: shell.navigable && !shell.nativeMenuActive; onActivated: App.screen = "settings" }

    // the frame loop (Main.qml's FrameAnimation calls these)
    readonly property bool framesContinuous: frames.continuous     // at the display rate
    function vsync() { frames.vsync() }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: Theme.gap
        visible: !shell.exploring               // nothing underneath is drawn or computed

        Item {
            id: screens
            Layout.fillWidth: true
            Layout.fillHeight: true

            Repeater {
                model: App.screens
                Loader {
                    id: screenLoader
                    required property string modelData
                    readonly property bool current: App.screen === modelData
                    property bool visited: false
                    anchors.fill: parent
                    active: current || visited
                    visible: current
                    source: modelData === "simulate" ? "SimulateScreen.qml"
                          : modelData === "graphs" ? "GraphsScreen.qml"
                          : modelData === "controller" ? "ControllerScreen.qml"
                          : modelData === "model" ? "ModelScreen.qml"
                          : modelData === "autotune" ? "AutotuneScreen.qml"
                          : modelData === "experiments" ? "ExperimentsScreen.qml" : "SettingsScreen.qml"
                    onCurrentChanged: if (current) visited = true
                    Component.onCompleted: if (current) visited = true
                    onLoaded: item.shown = Qt.binding(() => screenLoader.current && shell.visible && !shell.exploring)
                }
            }
        }

        // ------------------------------------------------------------------ dock
        Card {
            id: dock
            Layout.fillWidth: true
            Layout.preferredHeight: dockGrid.implicitHeight + 24
            GridLayout {
                id: dockGrid
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 12
                columns: 1                      // screens on the first row, simulation controls on the second
                rowSpacing: 10
                columnSpacing: 10

                Flickable {                     // screen buttons; scroll sideways if they do not fit
                    id: navFlick
                    Layout.fillWidth: true
                    Layout.preferredWidth: navRow.implicitWidth
                    Layout.maximumWidth: navRow.implicitWidth
                    implicitHeight: navRow.implicitHeight
                    contentWidth: navRow.implicitWidth
                    flickableDirection: Flickable.HorizontalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: contentWidth > width + 1
                    clip: true
                    Row {
                        id: navRow
                        spacing: 6
                        Repeater {
                            model: [["simulate", "Simulate"], ["graphs", "Graphs"], ["controller", "Controller"],
                                    ["model", "Model"], ["autotune", "Auto-tune"], ["experiments", "Experiments"],
                                    ["settings", "Settings"]]
                            Btn {
                                required property var modelData
                                text: modelData[1]
                                active: App.screen === modelData[0]
                                enabled: !bench.running && !autotune.busy
                                onClicked: App.screen = modelData[0]
                            }
                        }
                        Btn {                       // the desktop menu (C++ app, wide layout)
                            text: "Menu"
                            visible: shell.hasFiles && shell.wide && !shell.nativeMenuActive
                            active: shell.menuOpen
                            onClicked: shell.menuOpen = !shell.menuOpen
                        }
                    }
                }
                Row {
                    spacing: 6
                    Layout.alignment: Qt.AlignLeft
                    // pushes only where the pendulum or its graphs are in view
                    readonly property bool pushHere: App.screen === "simulate" || App.screen === "graphs"
                    Caption { text: "Push"; visible: parent.pushHere; anchors.verticalCenter: parent.verticalCenter; rightPadding: 2 }
                    Btn { text: "Left"; visible: parent.pushHere; onClicked: shell.pushButton(-1) }
                    Btn { text: "Right"; visible: parent.pushHere; onClicked: shell.pushButton(1) }
                    Btn {                                 // push strength (tap: presets / typed)
                        visible: parent.pushHere
                        text: Number(sim.pushForce.toPrecision(3)) + " N · "
                              + (Settings.pushHeight >= 0.999 ? "tip" : Math.round(Settings.pushHeight * 100) + " %")
                        active: shell.pushForceOpen
                        onClicked: shell.pushForceOpen = !shell.pushForceOpen
                    }
                    Item { width: 6; height: 1; visible: parent.pushHere }
                    Btn { text: "Reset"; onClicked: sim.reset() }
                    Btn { text: "Step"; onClicked: sim.step() }
                    Btn {
                        text: sim.speed + "×"
                        onClicked: {
                            var s = sim.speeds
                            var i = s.indexOf(sim.speed)
                            sim.speed = s[(i + 1) % s.length]
                        }
                    }
                    Btn {
                        text: sim.running ? "Pause" : "Play"
                        filled: true
                        implicitWidth: 96
                        onClicked: sim.toggle()
                    }
                }
            }
        }
    }

    // ------------------------------------------------- menu, About, file dialogs (C++ app)
    Loader {                                  // the system menu bar, if wanted and available
        id: nativeMenuLoader
        active: shell.hasFiles && files.nativeMenu
        source: active ? "NativeMenuBar.qml" : ""
        onLoaded: item.shell = shell
    }
    Loader {
        anchors.fill: parent
        active: shell.hasFiles
        source: active ? "AppMenu.qml" : ""
        z: 10
        onLoaded: item.shell = shell
    }

    // ------------------------------------------------------- graph explorer
    Loader {
        anchors.fill: parent
        active: shell.exploring
        source: active ? "GraphExplorer.qml" : ""
    }

    // ------------------------------------------------------------------ toast
    Rectangle {
        id: toast
        property string text
        anchors.horizontalCenter: parent.horizontalCenter
        y: shell.exploring ? parent.height - height - 40 : dock.y + Theme.pad - height - Theme.gap
        width: Math.min(toastText.implicitWidth + 32, parent.width - 2 * Theme.pad)
        height: toastText.implicitHeight + 20
        radius: Theme.radiusButton
        color: Theme.text
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.fade } }
        Text {
            id: toastText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, toast.parent.width - 2 * Theme.pad - 32)
            text: toast.text
            color: Theme.surface
            font.family: Theme.uiFont
            font.pixelSize: 14
            wrapMode: Text.Wrap
        }
        Timer { id: toastTimer; onTriggered: toast.opacity = 0 }
        Connections {
            target: sim
            function onMessage(kind, text) {
                toast.text = text
                toast.opacity = 1
                toastTimer.interval = kind === "error" ? 6000 : 2500
                toastTimer.restart()
            }
        }
    }

    // ------------------------------------------------------- debug overlay
    Rectangle {
        visible: Settings.overlay
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.pad + 8
        width: overlayText.implicitWidth + 16
        height: overlayText.implicitHeight + 12
        radius: 8
        color: Theme.surface
        border.color: Theme.border
        opacity: 0.92
        Mono {
            id: overlayText
            x: 8
            y: 6
            font.pixelSize: 11
            text: sim.fpsText + " · " + frames.statsText
                  + (shell.exploring ? " · graph " + explorer.drawMs.toFixed(1) + " ms" : "")
        }
    }

    // ----------------------------------------------------------- push strength
    Card {
        id: pushSheet
        visible: shell.pushForceOpen
        z: 5
        width: Math.min(560, shell.width - 2 * Theme.pad)
        anchors.right: parent.right
        anchors.rightMargin: Theme.pad
        anchors.bottom: parent.bottom
        anchors.bottomMargin: dock.height + 2 * Theme.gap
        implicitHeight: pushCol.implicitHeight + 28
        radius: Theme.radiusCard
        border.color: Theme.accent
        TapHandler {}                             // keep taps here
        Column {
            id: pushCol
            x: 14
            y: 14
            width: parent.width - 28
            spacing: 10
            Row {
                width: parent.width
                Caption { text: "Push force"; width: parent.width - doneBtn.width }
                Btn { id: doneBtn; text: "Done"; filled: true; onClicked: shell.pushForceOpen = false }
            }
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: [0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 50, 100, 200]
                    Btn {
                        required property real modelData
                        text: modelData + " N"
                        textSize: 14
                        implicitHeight: 42
                        active: Math.abs(sim.pushForce - modelData) < 1e-9
                        onClicked: sim.pushForce = modelData
                    }
                }
            }
            Row {
                spacing: 8
                Field {
                    id: forceField
                    width: 140
                    mono: true
                    placeholder: "other"
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    onAccepted: {
                        var v = parseFloat(text.replace(",", "."))
                        if (!isNaN(v) && v > 0)
                            sim.pushForce = Math.min(v, 1000)
                        text = ""
                    }
                }
                Mono { text: "N"; height: Theme.touch; verticalAlignment: Text.AlignVCenter; color: Theme.textMuted }
            }
            Caption { text: "Height of the Left / Right push (from the pivot)" }
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: [0.25, 0.5, 0.75, 1.0]
                    Btn {
                        required property real modelData
                        text: modelData >= 1 ? "Tip" : Math.round(modelData * 100) + " %"
                        textSize: 14
                        implicitHeight: 42
                        active: Math.abs(Settings.pushHeight - modelData) < 1e-9
                        onClicked: Settings.pushHeight = modelData
                    }
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "A 0.1 s pulse. Left / Right push at the height above; tap the pendulum to push that "
                      + "point away from your finger. " + (typeof sim.punchAt === "function"
                      ? "Drag anywhere: a rubber band that punches the pendulum where the weight hits it."
                      : "Drag it to pull that point.")
                color: Theme.textMuted
                font.family: Theme.uiFont
                font.pixelSize: 13
            }
        }
    }

    // ------------------------------------------------- side-panel tile editor
    TileEditor {
        anchors.fill: parent
    }

    // -------------------------------------------------------- report sheet
    Connections {
        target: bench
        function onFinished() { shell.reportOpen = true }
        function onShowRequested() { shell.reportOpen = true }
    }
    Rectangle {
        anchors.fill: parent
        visible: shell.reportOpen
        color: Theme.background
        TapHandler {}
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.pad
            spacing: Theme.gap
            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: "Performance report"
                    color: Theme.text
                    font.family: Theme.uiFont
                    font.pixelSize: Theme.title
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                Btn { text: bench.copied ? "Copied" : "Copy report"; filled: true; onClicked: bench.copy() }
                Btn { text: "Close"; onClicked: shell.reportOpen = false }
            }
            Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                Flickable {
                    anchors.fill: parent
                    anchors.margins: 14
                    contentWidth: reportText.implicitWidth
                    contentHeight: reportText.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    Mono { id: reportText; text: bench.report; font.pixelSize: 12 }
                }
            }
        }
    }
}
