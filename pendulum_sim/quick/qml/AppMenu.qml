import QtQuick
import PendulumApp 1.0
import Instrument 1.0

// Desktop extras of the C++ app (loaded by Shell.qml only when the `files` object exists):
// the menu (File / Simulation / View / Help, as in the desktop app), the keyboard shortcuts
// for files and quitting, the file dialogs and the About card. The shortcuts that need no
// file (run control, pushes, fit, screens) live in Shell.qml and work in both apps.
// The menu button is in the dock and shown in the wide layout only.
Item {
    id: root
    property Item shell                         // set by the loader
    property bool scenariosOpen: false          // the list of scenarios under File
    property bool recentOpen: false             // the recent configuration files under File

    readonly property bool open: shell && shell.menuOpen
    readonly property bool nativeMenu: shell && shell.nativeMenuActive
    readonly property real dockH: shell ? shell.dockHeight : 0
    readonly property var screenNames: ["simulate", "graphs", "controller", "model", "autotune", "experiments", "settings"]

    function close() { shell.menuOpen = false }
    function run(action) { close(); action() }
    function quit() { Window.window.askExit = true }
    // Ctrl is Cmd in Qt on the Mac
    function keys(text) { return Qt.platform.os === "osx" ? text.replace("Ctrl+", "⌘").replace("Shift+", "⇧") : text }

    FileDialogs { id: dialogs }

    // ---- shortcuts for files and quitting
    Shortcut { enabled: !nativeMenu; sequences: [StandardKey.Open]; onActivated: files.ask("openConfig") }
    Shortcut { enabled: !nativeMenu; sequences: [StandardKey.Save]; onActivated: files.ask("saveConfig") }
    Shortcut { enabled: !nativeMenu; sequences: [StandardKey.SaveAs]; onActivated: files.ask("saveConfigAs") }
    Shortcut { enabled: !nativeMenu; sequence: "Ctrl+Q"; onActivated: root.quit() }
    Shortcut { sequence: "F1"; onActivated: shell.aboutOpen = true }
    Shortcut { sequence: "Esc"; enabled: root.open || (shell && shell.aboutOpen)
        onActivated: { root.close(); shell.aboutOpen = false } }

    // ---- the menu
    component Entry: Rectangle {
        id: entry
        property string label
        property string hint
        property bool marked: false
        signal activated()
        width: parent ? parent.width : 280
        height: 34
        radius: 8
        color: tap.pressed || hover.hovered ? Theme.accentSoft : "transparent"
        opacity: enabled ? 1 : 0.4
        Text {
            x: 12
            width: parent.width - 24 - (entry.hint.length ? 90 : 0)
            elide: Text.ElideRight
            anchors.verticalCenter: parent.verticalCenter
            text: (entry.marked ? "✓  " : "") + entry.label
            color: Theme.text
            font.family: Theme.uiFont
            font.pixelSize: 14
        }
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: root.keys(entry.hint)
            color: Theme.textMuted
            font.family: Theme.monoFont
            font.pixelSize: 12
        }
        HoverHandler { id: hover }
        TapHandler { id: tap; onTapped: entry.activated() }
    }
    component Heading: Text {
        width: parent ? parent.width : 280
        topPadding: 8
        leftPadding: 12
        color: Theme.textMuted
        font.family: Theme.uiFont
        font.pixelSize: 12
        font.weight: Font.DemiBold
    }

    MouseArea {                                  // a click outside closes the menu
        anchors.fill: parent
        visible: root.open
        onClicked: root.close()
    }
    Card {
        id: menu
        visible: root.open
        z: 2
        readonly property real column: 310
        width: 2 * column + 3 * 8
        height: Math.min(Math.max(left.implicitHeight, right.implicitHeight) + 16,
                         root.height - dockH - 3 * Theme.gap - Theme.pad)
        anchors.left: parent.left
        anchors.leftMargin: Theme.pad
        anchors.bottom: parent.bottom
        anchors.bottomMargin: dockH + 2 * Theme.gap
        radius: Theme.radiusCard
        border.color: Theme.accent
        TapHandler {}
        Flickable {                              // two columns; scrolls if the window is too low
            anchors.fill: parent
            anchors.margins: 8
            contentHeight: Math.max(left.implicitHeight, right.implicitHeight)
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            Row {
                spacing: 8
                Column {
                    id: left
                    width: menu.column
                    Heading { text: "File" }
                    Entry { label: "Open configuration…"; hint: "Ctrl+O"; onActivated: root.run(() => files.ask("openConfig")) }
                    Entry {                      // opens the list below; the menu stays
                        label: "Open recent"
                        hint: root.recentOpen ? "▾" : "▸"
                        enabled: files.recent.length > 0
                        onActivated: root.recentOpen = !root.recentOpen
                    }
                    Repeater {
                        model: root.recentOpen ? files.recent : []
                        Entry {
                            required property var modelData
                            width: left.width
                            label: modelData.name
                            onActivated: root.run(() => files.openRecent(modelData.url))
                        }
                    }
                    Entry {
                        visible: root.recentOpen && files.recent.length > 0
                        label: "Clear the list"
                        onActivated: files.clearRecent()
                    }
                    Entry { label: "Save configuration"; hint: "Ctrl+S"; onActivated: root.run(() => files.ask("saveConfig")) }
                    Entry { label: "Save configuration as…"; hint: "Ctrl+Shift+S"; onActivated: root.run(() => files.ask("saveConfigAs")) }
                    Entry { label: "Load experiment runs…"; onActivated: root.run(() => files.ask("openRuns")) }
                    Entry {
                        label: "Save experiment runs…"
                        enabled: experiments.runs.length > 0
                        onActivated: root.run(() => files.ask("saveRuns"))
                    }
                    Entry {                      // opens the list below; the menu stays
                        label: "New from scenario"
                        hint: root.scenariosOpen ? "▾" : "▸"
                        onActivated: root.scenariosOpen = !root.scenariosOpen
                    }
                    Repeater {
                        model: root.scenariosOpen ? scenarios.items : []
                        Entry {
                            required property var modelData
                            width: left.width
                            label: modelData.name
                            marked: modelData.name === sim.scenarioName
                            onActivated: root.run(() => scenarios.load(modelData.key))
                        }
                    }
                }
                Column {
                    id: right
                    width: menu.column
                    Heading { text: "Simulation" }
                    Entry { label: sim.running ? "Pause" : "Start"; hint: "Space"; onActivated: root.run(() => sim.toggle()) }
                    Entry { label: "Reset"; hint: "Ctrl+R"; onActivated: root.run(() => sim.reset()) }
                    Entry { label: "Restart"; hint: "Ctrl+Shift+R"; onActivated: root.run(() => sim.restart()) }
                    Entry { label: "Step"; hint: "F7"; onActivated: root.run(() => sim.step()) }
                    Entry { label: "Push left"; hint: "Ctrl+Left"; onActivated: root.run(() => shell.pushButton(-1)) }
                    Entry { label: "Push right"; hint: "Ctrl+Right"; onActivated: root.run(() => shell.pushButton(1)) }
                    Heading { text: "View" }
                    Entry { label: "Fit view"; hint: "Ctrl+0"; onActivated: root.run(() => shell.fitView()) }
                    Entry {
                        label: "Follow cart"
                        marked: Settings.followCart
                        onActivated: root.run(() => Settings.followCart = !Settings.followCart)
                    }
                    Heading { text: "Help" }
                    Entry { label: "About"; hint: "F1"; onActivated: root.run(() => shell.aboutOpen = true) }
                    Entry { label: "Quit"; hint: "Ctrl+Q"; onActivated: root.run(root.quit) }
                }
            }
        }
    }

    // ---- About
    Rectangle {
        anchors.fill: parent
        visible: shell && shell.aboutOpen
        z: 3
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.35)
        TapHandler { onTapped: shell.aboutOpen = false }
        Card {
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Theme.pad, 460)
            height: aboutColumn.implicitHeight + 2 * Theme.pad
            TapHandler {}
            Column {
                id: aboutColumn
                x: Theme.pad
                y: Theme.pad
                width: parent.width - 2 * Theme.pad
                spacing: Theme.gap
                Text {
                    text: "Inverted Pendulum Simulator"
                    color: Theme.text
                    font.family: Theme.uiFont
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                }
                Mono { text: "version " + files.version + " · Qt " + files.qtVersion + " · " + Qt.platform.os; color: Theme.textMuted }
                Body {
                    width: parent.width
                    color: Theme.textMuted
                    text: "One to three segments on a cart or a fixed pivot, multi-loop PID with LQR seeding, "
                          + "experiments, robust auto-tune and a graph analyser. The simulation core is C++20 and "
                          + "Qt-free; this interface is Qt Quick, the same QML as on Android."
                }
                Mono { text: "github.com/aleksei-denisov/redesigned-chainsaw"; color: Theme.textMuted; font.pixelSize: 12 }
                Row {
                    anchors.right: parent.right
                    Btn { text: "Close"; filled: true; onClicked: shell.aboutOpen = false }
                }
            }
        }
    }
}
