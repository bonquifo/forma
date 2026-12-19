import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Forma
import FormaUI

FDialog {
    id: d
    title: qsTr("Keyboard and mouse shortcuts")
    dialogWidth: 760
    readonly property var mouse: [
        [qsTr("Orbit"), qsTr("Middle-drag · Alt+left-drag · right-drag")],
        [qsTr("Pan"), qsTr("Shift+middle-drag")],
        [qsTr("Zoom to pointer"), qsTr("Wheel · Ctrl+middle-drag")],
        [qsTr("Select / add / toggle / remove"), qsTr("Click · Shift · Ctrl · Alt")],
        [qsTr("Box select"), qsTr("Left-drag in empty space")],
        [qsTr("Focus point"), qsTr("Double-click")],
        [qsTr("Hide side panels"), qsTr("Tab (viewport focused)")],
        [qsTr("Typed move / rotate"), qsTr("G or R, then X/Y/Z, a value, Enter")],
        [qsTr("Snap plane offset to layers"), qsTr("Shift while dragging the handle")],
        [qsTr("Snap torsion"), qsTr("Shift while dragging (5°)")]
    ]
    ScrollView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(560, (d.parent ? d.parent.height : 800) - 200)
        clip: true
        contentWidth: availableWidth
        GridLayout {
            width: parent.width
            columns: 2
            columnSpacing: 30
            rowSpacing: 4
            Repeater {
                model: {
                    var l = []
                    var acts = App.actions
                    for (var i = 0; i < acts.length; ++i) if (acts[i].shortcut) l.push([acts[i].category + " · " + acts[i].text, Actions.pretty(acts[i].shortcut)])
                    return l.concat(d.mouse)
                }
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Text { text: modelData[0]; color: Theme.text; font.pixelSize: Theme.fontSizeSmall; Layout.fillWidth: true; elide: Text.ElideRight }
                    Rectangle {
                        implicitWidth: kt.implicitWidth + 12; implicitHeight: 20; radius: 3
                        color: Theme.field; border.color: Theme.separator
                        Text { id: kt; anchors.centerIn: parent; text: modelData[1]; color: Theme.textSecondary; font.pixelSize: 12 }
                    }
                }
            }
        }
    }
    footer: [ Item { Layout.fillWidth: true }, FButton { kind: "primary"; text: qsTr("Close"); onClicked: d.close() } ]
}
