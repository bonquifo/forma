import QtQuick
import FormaUI

// Five camera controls in a rounded dark pill: orbit, pan, zoom (drag modes), fit, home.
Rectangle {
    id: pill
    property var viewport
    implicitWidth: row.implicitWidth + 16
    implicitHeight: 44
    radius: 5
    color: Theme.alpha(Theme.raised, 0.94)
    border.color: Theme.separator
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        FToolButton { iconName: "orbit"; iconSize: 21; implicitWidth: 44; implicitHeight: 34; tip: qsTr("Orbit (middle-drag, or Alt+drag)")
                      highlight: pill.viewport && pill.viewport.navMode === "orbit"
                      onClicked: pill.viewport.navMode = pill.viewport.navMode === "orbit" ? "select" : "orbit" }
        FToolButton { iconName: "pan"; iconSize: 21; implicitWidth: 44; implicitHeight: 34; tip: qsTr("Pan (Shift+middle-drag)")
                      highlight: pill.viewport && pill.viewport.navMode === "pan"
                      onClicked: pill.viewport.navMode = pill.viewport.navMode === "pan" ? "select" : "pan" }
        FToolButton { iconName: "zoom"; iconSize: 21; implicitWidth: 44; implicitHeight: 34; tip: qsTr("Zoom (wheel zooms to the pointer)")
                      highlight: pill.viewport && pill.viewport.navMode === "zoom"
                      onClicked: pill.viewport.navMode = pill.viewport.navMode === "zoom" ? "select" : "zoom" }
        FToolButton { iconName: "fit"; iconSize: 21; implicitWidth: 44; implicitHeight: 34; tip: qsTr("Fit all"); shortcutText: "F"; onClicked: pill.viewport.fitAll() }
        FToolButton { iconName: "home"; iconSize: 21; implicitWidth: 44; implicitHeight: 34; tip: qsTr("Home view"); shortcutText: "Home"; onClicked: pill.viewport.home() }
    }
}
