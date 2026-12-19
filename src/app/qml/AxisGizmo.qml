import QtQuick
import QtQuick.Shapes
import FormaUI

// Clickable orientation gizmo: world axes projected with the current camera; click a label to snap.
Item {
    id: g
    property var axes: []          // [{name, x, y, z}] screen-space unit directions (y down)
    property color ink: Theme.text
    property color inkSecondary: Theme.textSecondary
    signal snap(string axis)
    width: 84; height: 84
    readonly property real len: 30
    readonly property point c: Qt.point(width / 2 - 6, height / 2 + 4)
    Repeater {
        model: g.axes
        delegate: Item {
            required property var modelData
            anchors.fill: parent
            z: modelData.z
            readonly property real ex: g.c.x + modelData.x * g.len
            readonly property real ey: g.c.y + modelData.y * g.len
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: g.ink
                    strokeWidth: 1.3
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    startX: g.c.x; startY: g.c.y
                    PathLine { x: ex; y: ey }
                }
                ShapePath {
                    // arrow head
                    strokeColor: "transparent"
                    fillColor: g.ink
                    readonly property real ang: Math.atan2(modelData.y, modelData.x)
                    startX: ex; startY: ey
                    PathLine { x: ex - 6 * Math.cos(parent.ang - 0.42); y: ey - 6 * Math.sin(parent.ang - 0.42) }
                    PathLine { x: ex - 6 * Math.cos(parent.ang + 0.42); y: ey - 6 * Math.sin(parent.ang + 0.42) }
                    PathLine { x: ex; y: ey }
                }
            }
            Text {
                text: modelData.name
                color: modelData.z >= 0 ? g.ink : g.inkSecondary
                font.pixelSize: 15
                x: g.c.x + modelData.x * (g.len + 11) - width / 2
                y: g.c.y + modelData.y * (g.len + 11) - height / 2
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -5
                    cursorShape: Qt.PointingHandCursor
                    onClicked: g.snap((modelData.z >= 0 ? "+" : "-") + modelData.name.toLowerCase())
                }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("View along %1 axis").arg(modelData.name)
            }
        }
    }
}
