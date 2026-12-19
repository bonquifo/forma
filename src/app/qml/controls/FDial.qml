import QtQuick
import QtQuick.Shapes
import FormaUI

// Semicircular angle dial: −180° (left) … 0° (top) … +180° (right), tick marks every 10°,
// needle from the pivot. Drag anywhere on it; Shift snaps to 5°. Arrow keys step 1° (Shift 10°).
Item {
    id: dial
    property real value: 0
    property real reference: NaN
    signal moved(real value)
    signal released()
    implicitWidth: 236
    implicitHeight: 128
    readonly property real r: Math.min(width / 2 - 34, height - 30)
    readonly property point c: Qt.point(width / 2, r + 16)
    function posFor(a, rad) { var t = a * Math.PI / 360; var rr = rad === undefined ? r : rad; return Qt.point(c.x + rr * Math.sin(t), c.y - rr * Math.cos(t)) }
    activeFocusOnTab: true
    Accessible.role: Accessible.Dial
    Accessible.name: qsTr("Dihedral angle dial")
    Accessible.description: value.toFixed(1) + "°"
    Keys.onLeftPressed: (e) => { moved(Math.max(-180, value - (e.modifiers & Qt.ShiftModifier ? 10 : 1))); released() }
    Keys.onRightPressed: (e) => { moved(Math.min(180, value + (e.modifiers & Qt.ShiftModifier ? 10 : 1))); released() }
    // tick marks every 10° (longer every 90°)
    Repeater {
        model: 37
        delegate: Rectangle {
            required property int index
            readonly property real a: -180 + index * 10
            readonly property bool major: index % 9 === 0
            readonly property real len: major ? 9 : 5
            readonly property point p: dial.posFor(a, dial.r - 4 - len / 2)
            x: p.x - width / 2
            y: p.y - height / 2
            width: major ? 1.6 : 1.1
            height: len
            radius: 0.5
            color: Math.abs(a) <= Math.abs(dial.value) + 0.01 && Math.sign(a) === Math.sign(dial.value) && a !== 0 ? Theme.accent : Theme.textMuted
            opacity: major ? 1 : 0.8
            rotation: a / 2
            antialiasing: true
        }
    }
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {   // needle
            strokeColor: Theme.accent
            strokeWidth: 2
            capStyle: ShapePath.RoundCap
            fillColor: "transparent"
            startX: dial.c.x; startY: dial.c.y
            PathLine { x: dial.posFor(dial.value, dial.r - 16).x; y: dial.posFor(dial.value, dial.r - 16).y }
        }
    }
    // committed (reference) angle marker
    Rectangle {
        visible: !isNaN(dial.reference) && Math.abs(dial.reference - dial.value) > 0.05
        readonly property point p: dial.posFor(isNaN(dial.reference) ? 0 : dial.reference, dial.r - 16)
        x: p.x - 3.5; y: p.y - 3.5; width: 7; height: 7; radius: 3.5
        color: "transparent"; border.color: Theme.textSecondary; border.width: 1.2
    }
    Rectangle {   // pivot
        x: dial.c.x - 5; y: dial.c.y - 5; width: 10; height: 10; radius: 5
        color: Theme.dock; border.color: Theme.textSecondary; border.width: 1.4
    }
    Rectangle {   // knob at the needle tip
        readonly property point p: dial.posFor(dial.value, dial.r - 16)
        x: p.x - 4; y: p.y - 4; width: 8; height: 8; radius: 4
        color: Theme.accent
        border.color: dial.activeFocus ? Theme.focus : "transparent"
        border.width: 2
    }
    Text { text: "0°"; color: Theme.textSecondary; font.pixelSize: 12; x: dial.c.x - width / 2; y: dial.c.y - dial.r - 16 }
    Text { text: "−180°"; color: Theme.textSecondary; font.pixelSize: 12; x: dial.c.x - dial.r - width - 6; y: dial.c.y - height / 2 }
    Text { text: "180°"; color: Theme.textSecondary; font.pixelSize: 12; x: dial.c.x + dial.r + 6; y: dial.c.y - height / 2 }
    MouseArea {
        anchors.fill: parent
        preventStealing: true
        function angleAt(mx, my, mods) {
            var dx = mx - dial.c.x, dy = dial.c.y - my
            var a = Math.atan2(dx, dy) * 360 / Math.PI
            a = Math.max(-180, Math.min(180, a))
            if (mods & Qt.ShiftModifier) a = Math.round(a / 5) * 5
            return a
        }
        onPressed: (m) => { dial.forceActiveFocus(); dial.moved(angleAt(m.x, m.y, m.modifiers)) }
        onPositionChanged: (m) => { if (pressed) dial.moved(angleAt(m.x, m.y, m.modifiers)) }
        onReleased: dial.released()
    }
}
