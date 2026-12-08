import QtQuick
import QtQml
import Qt.labs.platform 1.1 as Native
import PendulumApp 1.0

// The system menu bar of the desktop app (macOS by default): the actions of AppMenu.qml in
// the native File / Simulation / View / Go menus with their key equivalents. It lives in the
// C++ app's desktop resources only (not in the shared QML and not in the Android build) and
// is loaded by Shell.qml when `files.nativeMenu` is true. The QML Shortcut items of the
// same keys are switched off while this menu is up (`shell.nativeMenuActive`), otherwise Qt
// reports every key as ambiguous. Space, F1, F5 and F6 stay Shortcuts: no menu item shows them.
Item {
    id: root
    property Item shell                         // set by the loader

    function quit() { Window.window.askExit = true }

    Native.MenuBar {
        window: Window.window

        Native.Menu {
            title: "File"
            Native.MenuItem { text: "Open Configuration…"; shortcut: StandardKey.Open; onTriggered: files.ask("openConfig") }
            Native.Menu {
                id: recentMenu
                title: "Open Recent"
                enabled: files.recent.length > 0
                Instantiator {
                    model: files.recent
                    delegate: Native.MenuItem {
                        required property var modelData
                        text: modelData.name
                        onTriggered: files.openRecent(modelData.url)
                    }
                    onObjectAdded: (index, object) => recentMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => recentMenu.removeItem(object)
                }
                Native.MenuSeparator {}
                Native.MenuItem { text: "Clear Menu"; onTriggered: files.clearRecent() }
            }
            Native.MenuSeparator {}
            Native.MenuItem { text: "Save Configuration"; shortcut: StandardKey.Save; onTriggered: files.ask("saveConfig") }
            Native.MenuItem { text: "Save Configuration As…"; shortcut: StandardKey.SaveAs; onTriggered: files.ask("saveConfigAs") }
            Native.MenuSeparator {}
            Native.MenuItem { text: "Load Experiment Runs…"; onTriggered: files.ask("openRuns") }
            Native.MenuItem {
                text: "Save Experiment Runs…"
                enabled: experiments.runs.length > 0
                onTriggered: files.ask("saveRuns")
            }
            Native.MenuSeparator {}
            Native.Menu {
                id: scenarioMenu
                title: "New from Scenario"
                Instantiator {
                    model: scenarios.items
                    delegate: Native.MenuItem {
                        required property var modelData
                        text: modelData.name
                        onTriggered: scenarios.load(modelData.key)
                    }
                    onObjectAdded: (index, object) => scenarioMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => scenarioMenu.removeItem(object)
                }
            }
            Native.MenuSeparator {}
            Native.MenuItem {                   // moved by Qt to the application menu
                text: "Quit"
                role: Native.MenuItem.QuitRole
                shortcut: StandardKey.Quit
                onTriggered: root.quit()
            }
        }

        Native.Menu {
            title: "Simulation"
            Native.MenuItem { text: sim.running ? "Pause" : "Start"; onTriggered: sim.toggle() }
            Native.MenuItem { text: "Reset"; shortcut: "Ctrl+R"; onTriggered: sim.reset() }
            Native.MenuItem { text: "Restart"; shortcut: "Ctrl+Shift+R"; onTriggered: sim.restart() }
            Native.MenuItem { text: "Step"; shortcut: "F7"; onTriggered: sim.step() }
            Native.MenuSeparator {}
            Native.MenuItem { text: "Push Left"; shortcut: "Ctrl+Left"; onTriggered: root.shell.pushButton(-1) }
            Native.MenuItem { text: "Push Right"; shortcut: "Ctrl+Right"; onTriggered: root.shell.pushButton(1) }
        }

        Native.Menu {
            title: "View"
            onAboutToShow: followCart.checked = Settings.followCart
            Native.MenuItem { text: "Fit View"; shortcut: "Ctrl+0"; onTriggered: root.shell.fitView() }
            Native.MenuItem {
                id: followCart
                text: "Follow Cart"
                checkable: true
                checked: Settings.followCart
                onTriggered: Settings.followCart = !Settings.followCart
            }
        }

        Native.Menu {
            title: "Go"
            Native.MenuItem { text: "Simulate"; shortcut: "Ctrl+1"; enabled: root.shell.navigable; onTriggered: App.screen = "simulate" }
            Native.MenuItem { text: "Graphs"; shortcut: "Ctrl+2"; enabled: root.shell.navigable; onTriggered: App.screen = "graphs" }
            Native.MenuItem { text: "Controller"; shortcut: "Ctrl+3"; enabled: root.shell.navigable; onTriggered: App.screen = "controller" }
            Native.MenuItem { text: "Model"; shortcut: "Ctrl+4"; enabled: root.shell.navigable; onTriggered: App.screen = "model" }
            Native.MenuItem { text: "Auto-tune"; shortcut: "Ctrl+5"; enabled: root.shell.navigable; onTriggered: App.screen = "autotune" }
            Native.MenuItem { text: "Experiments"; shortcut: "Ctrl+6"; enabled: root.shell.navigable; onTriggered: App.screen = "experiments" }
            Native.MenuItem { text: "Settings"; shortcut: "Ctrl+7"; enabled: root.shell.navigable; onTriggered: App.screen = "settings" }
        }

        Native.Menu {
            title: "Help"
            Native.MenuItem {                   // moved by Qt to the application menu
                text: "About"
                role: Native.MenuItem.AboutRole
                onTriggered: root.shell.aboutOpen = true
            }
        }
    }
}
