import QtCore
import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import PendulumItems 1.0
import Instrument 1.0

// One graph over the whole window: Live / Scroll / Fit / Now / Image / Data / Close
// (behaviour: the `explorer` backend). Only the C++ app has this backend, so Shell.qml
// loads this file only when `explorer` exists. Pinch zooms (sideways: time, up/down:
// values), a drag pans, a tap reads values, a double tap fits; wheel on the desktop
// (Shift: values).
Rectangle {
    id: root
    color: Theme.background

    // on = green, off = red (as the first Android app)
    component Toggle: Rectangle {
        id: toggle
        property string label
        property bool on: false
        signal clicked()
        implicitWidth: caption.implicitWidth + 28
        implicitHeight: Theme.touch
        radius: Theme.radiusButton
        color: on ? Theme.success : Theme.danger
        Text {
            id: caption
            anchors.centerIn: parent
            text: toggle.label + (toggle.on ? ": on" : ": off")
            color: Theme.onAccent
            font.family: Theme.uiFont
            font.pixelSize: Theme.body
            font.weight: Font.DemiBold
        }
        TapHandler { onTapped: toggle.clicked() }
    }

    function colorOf(index) {
        var c = explorer.colors
        return index >= 0 && c.length ? c[index % c.length] : Theme.text
    }

    // ------------------------------------------------------------- saving
    property var grabbed: null                // keeps the grab result while the file is chosen
    MouseArea { anchors.fill: parent; onWheel: (w) => {} }     // nothing below gets input
    MultiPointTouchArea { anchors.fill: parent; mouseEnabled: false }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Toggle {
                    label: "Live"
                    visible: explorer.canFollow
                    on: explorer.live
                    onClicked: explorer.setLive(!explorer.live)
                }
                Toggle {
                    label: "Scroll"
                    visible: explorer.canFollow && explorer.live
                    on: explorer.scroll
                    onClicked: explorer.setScroll(!explorer.scroll)
                }
                Btn { text: "Fit"; implicitHeight: Theme.touch; onClicked: explorer.fit() }
                Btn { text: "Now"; implicitHeight: Theme.touch; onClicked: explorer.now() }
                Btn {
                    text: "Image"
                    implicitHeight: Theme.touch
                    onClicked: shot.grabToImage(function (result) {
                        root.grabbed = result
                        imageDialog.ask(explorer.fileName(".png"))
                    })
                }
                Btn { text: "Data"; implicitHeight: Theme.touch; onClicked: dataDialog.ask(explorer.fileName(".csv")) }
            }
            Btn {
                text: "Close"
                implicitHeight: Theme.touch
                Layout.alignment: Qt.AlignTop
                onClicked: explorer.close()
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Theme.radiusCard

            Item {
                id: shot                          // what "Image" saves
                anchors.fill: parent
                anchors.margins: 2

                Rectangle { anchors.fill: parent; color: Theme.surface; radius: Theme.radiusCard }

                Flow {
                    id: head
                    x: 12
                    y: 10
                    width: parent.width - 24
                    spacing: 14
                    Row {
                        spacing: 8
                        Text {
                            text: explorer.title
                            color: Theme.text
                            font.family: Theme.uiFont
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }
                        Mono {
                            anchors.verticalCenter: parent.verticalCenter
                            text: explorer.unit
                            color: Theme.textMuted
                            font.pixelSize: 12
                        }
                    }
                    Repeater {
                        model: explorer.legend
                        Row {
                            required property var modelData
                            spacing: 5
                            height: 22
                            Rectangle {
                                width: 14; height: 3
                                color: root.colorOf(modelData.index)
                                opacity: modelData.dashed ? 0.6 : 1.0
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Mono {
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.label
                                color: Theme.textMuted
                                font.pixelSize: 12
                            }
                        }
                    }
                    Row {
                        visible: explorer.saturatedShown
                        spacing: 5
                        height: 22
                        Rectangle {
                            width: 14; height: 12
                            color: "#40D92D20"
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Mono {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "actuator at its limit"
                            color: Theme.textMuted
                            font.pixelSize: 12
                        }
                    }
                }

                TextMetrics { id: labelWidth; font.family: Theme.monoFont; font.pixelSize: 11; text: "-00000.00" }

                Item {
                    id: area
                    anchors.fill: parent
                    anchors.topMargin: head.y + head.height + 8
                    anchors.bottomMargin: 26
                    anchors.leftMargin: 12 + labelWidth.width
                    anchors.rightMargin: explorer.rightTicks.length ? 14 + labelWidth.width : 14

                    Repeater {                    // second unit
                        model: explorer.rightTicks
                        Mono {
                            required property var modelData
                            x: area.width + 8
                            y: modelData.pos - height / 2
                            text: modelData.text
                            color: Theme.textMuted
                            font.pixelSize: 11
                        }
                    }
                    Repeater {
                        model: explorer.yTicks
                        Item {
                            required property var modelData
                            y: modelData.pos
                            Rectangle { width: area.width; height: 1; color: Theme.gridCenter }
                            Mono {
                                x: -width - 8
                                y: -height / 2
                                text: modelData.text
                                color: Theme.textMuted
                                font.pixelSize: 11
                            }
                        }
                    }
                    Repeater {
                        model: explorer.xTicks
                        Item {
                            required property var modelData
                            x: modelData.pos
                            Rectangle { width: 1; height: area.height; color: Theme.grid }
                            Mono {
                                x: -width / 2
                                y: area.height + 4
                                text: modelData.text
                                color: Theme.textMuted
                                font.pixelSize: 11
                            }
                        }
                    }
                    Mono {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 4
                        text: explorer.xLabel
                        color: Theme.textMuted
                        font.pixelSize: 11
                    }
                    Repeater {                    // dashed reference lines
                        model: explorer.hlines
                        Row {
                            required property real modelData
                            y: modelData
                            width: area.width
                            clip: true
                            spacing: 5
                            Repeater {
                                model: Math.ceil(area.width / 10)
                                Rectangle { width: 5; height: 1; color: Theme.textMuted }
                            }
                        }
                    }
                    GraphLines {
                        anchors.fill: parent
                        view: explorer
                        colors: explorer.colors
                        active: explorer.open
                    }
                    Body {
                        anchors.centerIn: parent
                        visible: !explorer.hasData
                        text: "No data yet"
                        color: Theme.textMuted
                    }

                    // ------------------------------------------------ read-out
                    Rectangle {
                        visible: explorer.cursorX >= 0
                        x: explorer.cursorX
                        width: 1
                        height: area.height
                        color: Theme.text
                        opacity: 0.6
                    }
                    Rectangle {
                        visible: explorer.cursorX >= 0
                        x: explorer.cursorX + 10 + width <= area.width ? explorer.cursorX + 10
                                                                       : Math.max(2, explorer.cursorX - 10 - width)
                        y: 6
                        width: values.implicitWidth + 16
                        height: values.implicitHeight + 10
                        radius: 8
                        color: Theme.surfaceSubtle
                        border.color: Theme.border
                        Column {
                            id: values
                            x: 8
                            y: 5
                            Repeater {
                                model: explorer.readout
                                Mono {
                                    required property var modelData
                                    text: modelData.text
                                    color: root.colorOf(modelData.index)
                                    font.pixelSize: 13
                                }
                            }
                        }
                    }

                    // ------------------------------------------------ gestures
                    MultiPointTouchArea {
                        id: touch
                        anchors.fill: parent
                        mouseEnabled: true
                        maximumTouchPoints: 5
                        property var down: ({})          // pointId → {id, x, y}
                        function send() {
                            explorer.touches(Object.keys(down).sort().map(k => down[k]))
                        }
                        function put(points) {
                            for (var p of points)
                                down[p.pointId] = { id: p.pointId, x: p.x, y: p.y }
                            send()
                        }
                        onPressed: (points) => put(points)
                        onUpdated: (points) => put(points)
                        onReleased: (points) => {
                            for (var p of points)
                                delete down[p.pointId]
                            send()
                        }
                        onCanceled: {
                            down = ({})
                            explorer.touchCancel()
                        }
                    }
                    WheelHandler {
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        onWheel: (event) => {
                            var values = event.modifiers & Qt.ShiftModifier
                            var delta = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                            explorer.wheel(event.x, event.y, delta / 120, !!values)
                        }
                    }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: "Pinch to zoom (sideways: time, up/down: values) · drag to move · tap to read values · "
                  + "Fit or double tap: whole graph"
                  + (explorer.canFollow ? " · Live: follow the run · Scroll (while live): drag sideways to look back "
                                          + "· Now: to the newest data" : "")
            color: Theme.textMuted
            font.family: Theme.uiFont
            font.pixelSize: 12
        }
    }

    // -------------------------------------------------------- file dialogs
    component SaveDialog: FileDialog {
        fileMode: FileDialog.SaveFile
        function ask(name) {
            explorer.picking = true               // the system dialog may background the app
            var folder = StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
            currentFolder = folder
            selectedFile = folder + "/" + name
            open()
        }
        onRejected: explorer.picking = false
    }
    SaveDialog {
        id: imageDialog
        title: "Save graph as image"
        defaultSuffix: "png"
        nameFilters: ["PNG image (*.png)"]
        onAccepted: {
            explorer.picking = false
            if (root.grabbed)
                explorer.saveImage(root.grabbed.image, selectedFile)
            root.grabbed = null
        }
    }
    SaveDialog {
        id: dataDialog
        title: "Save graph data"
        defaultSuffix: "csv"
        nameFilters: ["CSV (*.csv)"]
        onAccepted: {
            explorer.picking = false
            explorer.saveData(selectedFile)
        }
    }
}
