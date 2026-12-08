import QtQuick
import PendulumItems 1.0
import PendulumApp 1.0
import Instrument 1.0

// The pendulum as plain QML items. Python only changes four numbers per frame
// (sim.cartX, sim.th1..3); place() turns them into item positions and rotations, and
// the scene graph renders them without calling Python.
// Touch: a tap on the pendulum pushes that point away from the finger with the push force
// (Settings / dock); the physics applies the force exactly at that point (quick-core-v2:
// MultiLinkPendulum.push_arms). A one-finger drag is a rubber band (C++ app, sim.punchAt):
// touch-down is the anchor, and on release a weight flies from the finger through it and
// punches the first point of the pendulum or the cart it meets, with the push force along
// its flight (the cart takes the horizontal part), and bounces off.
// One weight at a time; a second finger cancels the band; a shot leaves only when the
// finger lifts. Without sim.punchAt (Python app) a drag pulls the point it starts on (the
// tip when it starts away from the pendulum).
// View: two fingers pinch to zoom and drag to move it, a double tap on empty space fits
// it again (also the Fit view button); on the desktop the wheel zooms and the right or
// middle mouse button moves it. Follow cart (button, Settings.followCart) keeps the cart in
// view when zoomed in.
// Geometry follows the Widgets view: cart 0.30 × 0.12 m, rail 0.17 m below the pivot,
// wheels 0.09 m either side, camera centred 42 % of the pendulum length above the pivot.
Item {
    id: view
    clip: true

    property var lens: sim.lengths
    property real total: {
        var s = 0
        for (var i = 0; i < lens.length; i++)
            s += lens[i]
        return Math.max(s, 0.1)
    }
    // camera: zoom around and move the fitted view (1, 0, 0 = fitted)
    property real zoom: 1
    property real panX: 0
    property real panY: 0
    readonly property bool fitted: zoom === 1 && panX === 0 && panY === 0
    function fit() { zoom = 1; panX = 0; panY = 0 }
    property real fitPxPerM: Math.max(20, Math.min(0.42 * height / total, 0.45 * width / total))
    property real pxPerM: fitPxPerM * zoom
    property real centerX: width / 2 + panX            // pixel x of world x = 0
    property real originY: height / 2 + 0.42 * total * pxPerM + panY
    // keep the world point under (px, py) while the zoom becomes z, and move it to (qx, qy)
    function zoomAt(px, py, z, qx, qy) {
        var wx = (px - centerX) / pxPerM, wy = (py - originY) / pxPerM
        zoom = Math.max(0.25, Math.min(8, z))
        panX = qx - wx * pxPerM - width / 2
        panY = qy - wy * pxPerM - height / 2 - 0.42 * total * pxPerM
    }
    // follow the cart (Settings.followCart): when it comes closer to a side edge than 30 % of
    // the width, the view moves sideways just enough to bring it back. Not while the user
    // pinches or moves the view, and not when the whole rail already fits.
    readonly property bool following: Settings.followCart
    function followStep() {
        if (!following || pinch.active || mousePan.active)
            return
        var margin = 0.3 * width
        var sx = centerX + sim.cartX * pxPerM
        var over = sx < margin ? margin - sx : (sx > width - margin ? (width - margin) - sx : 0)
        if (over !== 0)
            panX += Math.abs(over) < 0.5 ? over : 0.35 * over
    }
    readonly property bool canPunch: typeof sim.punchAt === "function"
    property real linkW: 10
    readonly property var linkColors: Theme.segments
    property real tipX: width / 2
    property bool trailActive: true                 // the trajectory is drawn (Settings: off / tip / all)
    property var jointX: []                         // joint positions in pixels, pivot first (place())
    property var jointY: []
    readonly property real grabRadius: 48            // how close to the pendulum a touch must be

    // the point of the pendulum nearest to (px, py): {segment, ratio, x, y, distance}
    function nearest(px, py) {
        var best = { segment: -1, ratio: 1, x: tipX, y: 0, distance: 1e9 }
        for (var i = 0; i + 1 < jointX.length; ++i) {
            var ax = jointX[i], ay = jointY[i], bx = jointX[i + 1], by = jointY[i + 1]
            var dx = bx - ax, dy = by - ay
            var len2 = dx * dx + dy * dy
            var t = len2 > 0 ? Math.max(0, Math.min(1, ((px - ax) * dx + (py - ay) * dy) / len2)) : 0
            var x = ax + t * dx, y = ay + t * dy
            var d = Math.hypot(px - x, py - y)
            if (d < best.distance)
                best = { segment: i, ratio: t, x: x, y: y, distance: d }
        }
        return best
    }
    // where a point (segment, ratio) is now, in pixels
    function pointAt(segment, ratio) {
        var n = jointX.length - 1
        if (n < 1)
            return { x: tipX, y: 0 }
        if (segment < 0 || segment >= n)
            return { x: jointX[n], y: jointY[n] }
        return { x: jointX[segment] + ratio * (jointX[segment + 1] - jointX[segment]),
                 y: jointY[segment] + ratio * (jointY[segment + 1] - jointY[segment]) }
    }

    // grid: a line every 0.25 m (1 m when zoomed far out), the line through x = 0 stronger
    readonly property real gridStep: (0.25 * pxPerM >= 12 ? 0.25 : 1.0) * pxPerM
    readonly property int gridFirstX: Math.floor(-centerX / gridStep)
    readonly property int gridFirstY: Math.floor(-originY / gridStep)
    Repeater {
        model: Math.min(400, Math.ceil(view.width / view.gridStep) + 2)
        Rectangle {
            readonly property int k: view.gridFirstX + index
            x: Math.round(view.centerX + k * view.gridStep)
            width: 1
            height: view.height
            color: k === 0 ? Theme.gridCenter : Theme.grid
        }
    }
    Repeater {
        model: Math.min(400, Math.ceil(view.height / view.gridStep) + 2)
        Rectangle {
            y: Math.round(view.originY + (view.gridFirstY + index) * view.gridStep)
            width: view.width
            height: 1
            color: Theme.grid
        }
    }

    // track with end stops
    Rectangle {
        id: track
        visible: sim.hasCart
        width: (sim.trackLength + 0.30) * view.pxPerM
        height: 3
        x: view.centerX - width / 2
        y: view.originY + 0.17 * view.pxPerM - 1.5
        color: Theme.track
    }
    Repeater {
        model: sim.hasCart ? 2 : 0
        Rectangle {
            width: 4
            height: 0.12 * view.pxPerM
            x: track.x + (index === 0 ? -2 : track.width - 2)
            y: track.y - height + 3
            color: Theme.tick
        }
    }

    // trajectory of the tip (or of every joint), fading with age: `trail` draws it in metres,
    // this view tells it the mapping to pixels
    GraphLines {
        anchors.fill: parent
        view: trail                                 // (inside, `view` is this item's property)
        colors: Theme.segments
        lineWidth: 1.6
        active: parent.trailActive && trail.mode !== "off"
    }
    readonly property var trailMapping: [pxPerM, centerX, originY]
    onTrailMappingChanged: trail.setMapping(pxPerM, centerX, originY)

    Item {
        id: cart
        visible: sim.hasCart
        width: 0.30 * view.pxPerM
        height: 0.12 * view.pxPerM
        y: view.originY + 0.02 * view.pxPerM
        Rectangle {
            anchors.fill: parent
            radius: 5
            color: Theme.accentSoft
            border.color: Theme.accent
            border.width: 1.5
            antialiasing: true
        }
        Repeater {
            model: 2
            Rectangle {
                property real r: Math.max(3, 0.025 * view.pxPerM)
                width: 2 * r
                height: 2 * r
                radius: r
                x: (index === 0 ? 0.06 : 0.24) * view.pxPerM - r
                y: 0.15 * view.pxPerM - r
                color: Theme.track
                antialiasing: true
            }
        }
    }

    Repeater {
        id: links
        model: sim.segments
        Rectangle {
            width: view.linkW
            height: view.lens[index] * view.pxPerM
            radius: view.linkW / 2
            color: view.linkColors[index % 3]
            transformOrigin: Item.Bottom
            antialiasing: true
        }
    }
    Repeater {
        id: joints
        model: sim.segments + 1
        Rectangle {
            property real r: index === 0 ? view.linkW * 0.75 : view.linkW * 0.6
            width: 2 * r
            height: 2 * r
            radius: r
            color: Theme.surface
            border.color: Theme.text
            border.width: 2
            antialiasing: true
        }
    }

    function place() {
        var s = pxPerM
        var cx = centerX + sim.cartX * s
        cart.x = cx - cart.width / 2
        var th = [sim.th1, sim.th2, sim.th3]
        var jx = cx
        var jy = originY
        var n = links.count
        jointX.length = 0
        jointY.length = 0
        jointX.push(jx)
        jointY.push(jy)
        for (var i = 0; i < n; i++) {
            var link = links.itemAt(i)
            var joint = joints.itemAt(i)
            if (!link || !joint)
                return
            var len = lens[i] * s
            link.x = jx - linkW / 2
            link.y = jy - len
            link.rotation = th[i] * 57.29577951308232
            joint.x = jx - joint.width / 2
            joint.y = jy - joint.height / 2
            jx += len * Math.sin(th[i])
            jy -= len * Math.cos(th[i])
            jointX.push(jx)
            jointY.push(jy)
        }
        var tip = joints.itemAt(n)
        if (tip) {
            tip.x = jx - tip.width / 2
            tip.y = jy - tip.height / 2
        }
        tipX = jx
    }

    // ---- where the first finger went down: centroid.pressPosition of the DragHandler reads
    // (0, 0) for touch on Android, so the press is recorded here
    PointHandler {
        id: presser
        target: null
        property real x0: 0
        property real y0: 0
        property int presses: 0                     // counts touch-downs: one rubber band per touch-down
        onActiveChanged: if (active) { x0 = point.position.x; y0 = point.position.y; ++presses }
    }
    // the press the last rubber band or pull started from: after a pinch the finger that stays
    // down would start another band (and shoot when it lifts); it may not, until a new touch-down
    property int usedPress: -1

    // ---- one finger: pull a point of the pendulum, or stretch the rubber band
    DragHandler {
        id: drag
        target: null
        dragThreshold: 10
        maximumPointCount: 1
        acceptedButtons: Qt.LeftButton
        grabPermissions: PointerHandler.CanTakeOverFromAnything
        property bool band: false                   // a rubber band (started away from the pendulum)
        property bool cancelled: false              // a second finger came: no shot on release
        property real anchorX: 0                    // where the finger went down
        property real anchorY: 0
        property int segment: -1                    // the grabbed point (-1: the tip)
        property real ratio: 1
        property real pointX: 0
        property real pointY: 0
        onActiveChanged: {
            if (active) {
                anchorX = presser.x0
                anchorY = presser.y0
                cancelled = pinch.active || !presser.active || presser.presses === view.usedPress
                view.usedPress = presser.presses
                var g = view.nearest(anchorX, anchorY)
                var onIt = g.distance <= view.grabRadius
                band = view.canPunch                 // C++ app: every drag is the rubber band (no pull)
                segment = onIt ? g.segment : -1
                ratio = onIt ? g.ratio : 1
            } else if (band) {
                band = false
                // launched a moment later: when a second finger caused the release, the pinch
                // starts in between and cancels it
                if (!cancelled && !pinch.active) {
                    launchDelay.fx = centroid.position.x
                    launchDelay.fy = centroid.position.y
                    launchDelay.restart()
                }
            } else {
                sim.endDrag()
            }
        }
        onCentroidChanged: {
            if (!active || band)
                return
            var p = view.pointAt(segment, ratio)
            pointX = p.x
            pointY = p.y
            sim.dragAt((centroid.position.x - p.x) / (view.total * view.pxPerM), segment, ratio)
        }
    }
    Timer {
        id: launchDelay
        interval: 40
        property real fx: 0
        property real fy: 0
        // only when the finger really lifted: a drag that lost its grab to another handler shoots nothing
        onTriggered: if (!pinch.active && !presser.active) shot.launch(drag.anchorX, drag.anchorY, fx, fy)
    }
    Rectangle {                                   // the finger's pull, while dragging
        visible: drag.active && !drag.band
        x: Math.min(drag.centroid.position.x, drag.pointX)
        width: Math.abs(drag.centroid.position.x - drag.pointX)
        y: drag.pointY - 1
        height: 2
        color: Theme.angle
        opacity: 0.7
    }
    Rectangle {                                   // the grabbed point
        visible: drag.active && !drag.band
        x: drag.pointX - width / 2
        y: drag.pointY - height / 2
        width: 16; height: 16; radius: 8
        color: "transparent"
        border.color: Theme.angle
        border.width: 2
    }

    // a straight line from (x1, y1) to (x2, y2) as a rotated rectangle
    component Line: Rectangle {
        property real x1: 0
        property real y1: 0
        property real x2: 0
        property real y2: 0
        property real thickness: 2
        x: x1
        y: y1 - thickness / 2
        width: Math.hypot(x2 - x1, y2 - y1)
        height: thickness
        radius: thickness / 2
        transformOrigin: Item.Left
        rotation: Math.atan2(y2 - y1, x2 - x1) * 57.29577951308232
        antialiasing: true
    }

    // ---- the rubber band while it is stretched: anchor, band, weight and where it will fly
    Item {
        id: bandView
        anchors.fill: parent
        visible: drag.active && drag.band && !drag.cancelled
        readonly property real ax: drag.anchorX
        readonly property real ay: drag.anchorY
        readonly property real fx: drag.centroid.position.x
        readonly property real fy: drag.centroid.position.y
        readonly property real len: Math.max(1, Math.hypot(ax - fx, ay - fy))
        Line {                                    // the aim: on from the anchor, away from the finger
            x1: bandView.ax; y1: bandView.ay
            x2: bandView.ax + (bandView.ax - bandView.fx) / bandView.len * 2000
            y2: bandView.ay + (bandView.ay - bandView.fy) / bandView.len * 2000
            thickness: 1.5
            color: Theme.angle
            opacity: 0.35
        }
        Line {                                    // the band
            x1: bandView.ax; y1: bandView.ay; x2: bandView.fx; y2: bandView.fy
            thickness: Math.max(1.5, 5 - bandView.len / 80)
            color: Theme.angle
            opacity: 0.85
        }
        Rectangle {                               // the anchor
            x: bandView.ax - 7; y: bandView.ay - 7
            width: 14; height: 14; radius: 7
            color: "transparent"
            border.color: Theme.angle
            border.width: 2
        }
        Rectangle {                               // the weight
            x: bandView.fx - shot.r; y: bandView.fy - shot.r
            width: 2 * shot.r; height: 2 * shot.r; radius: shot.r
            color: Theme.angle
            antialiasing: true
        }
    }

    // ---- the weight in flight: it moves on a straight line and punches the first point it meets
    Item {
        id: shot
        anchors.fill: parent
        readonly property real r: 9
        property real sx: 0                      // start
        property real sy: 0
        property real dx: 1                      // unit direction
        property real dy: 0
        property real dist: 0                    // length of the flight
        property real progress: 0                // 0 … 1 along it
        property real lastX: 0
        property real lastY: 0
        property bool flying: false
        property bool bouncing: false
        readonly property real px: sx + dx * dist * progress
        readonly property real py: sy + dy * dist * progress
        // the bounce: from the contact point (cx, cy) with velocity (vx, vy) px/s, a little gravity
        property real cx: 0
        property real cy: 0
        property real vx: 0
        property real vy: 0
        property real bounceT: 0                 // seconds since the bounce began
        readonly property real bx: cx + vx * bounceT
        readonly property real by: cy + vy * bounceT + 900 * bounceT * bounceT
        property real speed: 900

        function launch(ax, ay, fx, fy) {
            var len = Math.hypot(ax - fx, ay - fy)
            if (len < 20)
                return                           // barely stretched: nothing happens
            flight.stop()                        // one weight at a time: a new shot replaces one in flight
            bounce.stop()
            bouncing = false
            dx = (ax - fx) / len
            dy = (ay - fy) / len
            sx = fx
            sy = fy
            dist = 2.5 * Math.hypot(view.width, view.height)
            speed = Math.max(900, Math.min(3200, 7 * len))   // px/s: a longer pull flies faster
            flight.duration = 1000 * dist / speed
            lastX = sx
            lastY = sy
            progress = 0
            flying = true
            flight.restart()
        }
        // what the weight centred at (x, y) touches: {cart, segment, ratio, nx, ny} (n: unit normal
        // towards the weight) or null
        function touching(x, y) {
            var g = view.nearest(x, y)
            if (g.distance <= r + view.linkW / 2) {
                var gx = x - g.x, gy = y - g.y, gl = Math.hypot(gx, gy)
                return { cart: false, segment: g.segment, ratio: g.ratio,
                         nx: gl > 1e-6 ? gx / gl : -dx, ny: gl > 1e-6 ? gy / gl : -dy }
            }
            if (sim.hasCart) {
                var ox = Math.max(cart.x - x, 0, x - cart.x - cart.width)
                var oy = Math.max(cart.y - y, 0, y - cart.y - cart.height)
                if (Math.hypot(ox, oy) <= r) {
                    var horizontal = ox >= oy
                    return { cart: true, segment: 0, ratio: 0,
                             nx: horizontal ? (x < cart.x + cart.width / 2 ? -1 : 1) : 0,
                             ny: horizontal ? 0 : (y < cart.y + cart.height / 2 ? -1 : 1) }
                }
            }
            return null
        }
        onProgressChanged: {
            if (!flying)
                return
            // walk the step in 2 px pieces: the weight stops where it first touches
            var ex = px - lastX, ey = py - lastY
            var pieces = Math.max(1, Math.ceil(Math.hypot(ex, ey) / 2))
            for (var k = 1; k <= pieces; ++k) {
                var x = lastX + ex * k / pieces, y = lastY + ey * k / pieces
                var h = touching(x, y)
                if (h) {
                    flying = false
                    flight.stop()
                    sim.punchAt(dx, dy, h.segment, h.ratio)   // the cart: ratio 0 of segment 0, the pivot
                    // bounce off: the direction reflected on the surface, with a third of the speed
                    var dn = dx * h.nx + dy * h.ny
                    var rx = dx - 2 * dn * h.nx, ry = dy - 2 * dn * h.ny
                    cx = x
                    cy = y
                    vx = rx * speed / 3
                    vy = ry * speed / 3
                    bounceT = 0
                    bouncing = true
                    bounce.restart()
                    return
                }
            }
            if (px < -50 || py < -50 || px > view.width + 50 || py > view.height + 50) {
                flying = false                   // missed: gone off the screen
                flight.stop()
            }
            lastX = px
            lastY = py
        }
        NumberAnimation {
            id: flight
            target: shot
            property: "progress"
            from: 0
            to: 1
            easing.type: Easing.Linear
            onFinished: shot.flying = false
        }
        SequentialAnimation {
            id: bounce
            PauseAnimation { duration: 70 }       // a moment at the contact, so the hit is seen
            NumberAnimation { target: shot; property: "bounceT"; from: 0; to: 0.45; duration: 450 }
            ScriptAction { script: shot.bouncing = false }
        }
        Line {                                    // the trajectory behind the weight
            visible: shot.flying || shot.bouncing
            x1: shot.sx; y1: shot.sy
            x2: shot.flying ? shot.px : shot.cx
            y2: shot.flying ? shot.py : shot.cy
            thickness: 2
            color: Theme.angle
            opacity: shot.flying ? 0.4 : 0.4 * (1 - shot.bounceT / 0.45)
        }
        Rectangle {
            visible: shot.flying || shot.bouncing
            x: (shot.flying ? shot.px : shot.bx) - shot.r
            y: (shot.flying ? shot.py : shot.by) - shot.r
            width: 2 * shot.r; height: 2 * shot.r; radius: shot.r
            color: Theme.angle
            opacity: shot.flying ? 1 : 1 - shot.bounceT / 0.45
            antialiasing: true
        }
    }

    // ---- taps: push a point of the pendulum; a double tap on empty space fits the view
    TapHandler {
        acceptedButtons: Qt.LeftButton
        onTapped: (point) => {
            var p = point.position
            var g = view.nearest(p.x, p.y)
            if (g.distance > view.grabRadius) {
                if (tapCount === 2)
                    view.fit()
                return
            }
            sim.pushAt(g.x >= p.x ? 1 : -1, g.segment, g.ratio)
            tapMark.x = g.x - tapMark.width / 2
            tapMark.y = g.y - tapMark.height / 2
            tapMark.opacity = 1
            tapFade.restart()
        }
    }
    Rectangle {
        id: tapMark
        width: 22; height: 22; radius: 11
        color: "transparent"
        border.color: Theme.angle
        border.width: 2
        opacity: 0
        NumberAnimation on opacity { id: tapFade; running: false; to: 0; duration: 500 }
    }

    // ---- two fingers: zoom and move the view (the point between the fingers stays under them)
    PinchHandler {
        id: pinch
        target: null
        minimumPointCount: 2
        maximumPointCount: 2
        property real lastScale: 1
        property real lastX: 0
        property real lastY: 0
        onActiveChanged: {
            if (active) {
                drag.cancelled = true
                launchDelay.stop()
                lastScale = activeScale
                lastX = centroid.position.x
                lastY = centroid.position.y
            }
        }
        onActiveScaleChanged: follow()
        onCentroidChanged: follow()
        function follow() {
            if (!active)
                return
            var x = centroid.position.x, y = centroid.position.y
            view.zoomAt(lastX, lastY, view.zoom * activeScale / lastScale, x, y)
            lastScale = activeScale
            lastX = x
            lastY = y
        }
    }
    // desktop: wheel zooms at the cursor, right or middle mouse button moves the view
    WheelHandler {
        target: null
        onWheel: (event) => {
            var z = view.zoom * Math.pow(1.0015, event.angleDelta.y)
            view.zoomAt(point.position.x, point.position.y, z, point.position.x, point.position.y)
        }
    }
    DragHandler {                                 // mouse only: touch has no buttons and would pan with one finger
        id: mousePan
        target: null
        acceptedDevices: PointerDevice.Mouse
        acceptedButtons: Qt.RightButton | Qt.MiddleButton
        property real lastX: 0
        property real lastY: 0
        onActiveChanged: if (active) { lastX = centroid.position.x; lastY = centroid.position.y }
        onCentroidChanged: {
            if (!active)
                return
            view.panX += centroid.position.x - lastX
            view.panY += centroid.position.y - lastY
            lastX = centroid.position.x
            lastY = centroid.position.y
        }
    }
    Row {                                         // view buttons: follow the cart, back to the fitted view
        visible: !view.fitted || view.following
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 40
        spacing: 10
        Rectangle {
            width: followText.implicitWidth + 24
            height: 34
            radius: 10
            color: view.following ? Theme.accent : Theme.surface
            border.color: view.following ? Theme.accent : Theme.border
            opacity: 0.92
            Text {
                id: followText
                anchors.centerIn: parent
                text: "Follow cart"
                color: view.following ? Theme.onAccent : Theme.text
                font.pixelSize: 14
            }
            TapHandler { onTapped: Settings.followCart = !Settings.followCart }
        }
        Rectangle {
            visible: !view.fitted
            width: fitText.implicitWidth + 24
            height: 34
            radius: 10
            color: Theme.surface
            border.color: Theme.border
            opacity: 0.92
            Text {
                id: fitText
                anchors.centerIn: parent
                text: "Fit view"
                color: Theme.text
                font.pixelSize: 14
            }
            TapHandler { onTapped: view.fit() }
        }
    }

    Connections {                                 // Ctrl+0 / menu: Shell.fitView
        target: typeof shell !== "undefined" ? shell : null
        function onFitView() { view.fit() }
    }
    Connections {
        target: sim
        function onFrame() { view.followStep(); view.place() }
    }
    onZoomChanged: place()
    onPanXChanged: place()
    onPanYChanged: place()
    onWidthChanged: place()
    onLensChanged: Qt.callLater(place)
    onHeightChanged: place()
    Component.onCompleted: place()
}
