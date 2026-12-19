import QtQuick
import FormaUI

// Invisible 7 px grip over a dock separator: drag to resize, double-click to reset.
MouseArea {
    id: h
    signal dragged(real dx)
    signal reset()
    width: 7
    height: parent ? parent.height : 0
    hoverEnabled: true
    cursorShape: Qt.SizeHorCursor
    property real lastX: 0
    onPressed: (m) => lastX = mapToItem(null, m.x, m.y).x
    onPositionChanged: (m) => {
        if (!pressed) return
        var x = mapToItem(null, m.x, m.y).x
        dragged(x - lastX)
        lastX = x
    }
    onDoubleClicked: reset()
    Rectangle { anchors.centerIn: parent; width: 1; height: parent.height; color: Theme.accent; visible: h.containsMouse || h.pressed }
    Accessible.role: Accessible.Separator
    Accessible.name: qsTr("Resize panel (double-click to reset)")
}
