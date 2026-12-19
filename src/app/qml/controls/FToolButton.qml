import QtQuick
import QtQuick.Controls.Basic
import FormaUI

// Icon (optionally with label and dropdown chevron) button used in bars, docks and the camera pill.
AbstractButton {
    id: btn
    property string iconName
    property int iconSize: 18
    property string label
    property bool chevron: false
    property string tip
    property string shortcutText
    property bool highlight: checked
    property color iconColor: !enabled ? Theme.textMuted : (highlight ? Theme.accent : Theme.text)
    property bool flat: true
    signal chevronClicked()
    implicitHeight: 32
    implicitWidth: row.implicitWidth + (label ? 22 : 14)
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: label || tip
    Accessible.description: shortcutText
    background: Rectangle {
        radius: Theme.radius
        color: btn.down ? Theme.pressed : (btn.highlight && !btn.flat ? Theme.hover : (btn.hovered ? Theme.hover : "transparent"))
        border.width: btn.visualFocus ? 1.5 : (btn.highlight && !btn.flat ? 1 : 0)
        border.color: btn.visualFocus ? Theme.focus : Theme.separator
        Behavior on color { ColorAnimation { duration: Theme.animMs } }
    }
    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 9
            FIcon { name: btn.iconName; size: btn.iconSize; color: btn.iconColor; anchors.verticalCenter: parent.verticalCenter; visible: btn.iconName !== "" }
            Text {
                visible: btn.label !== ""
                text: btn.label
                color: btn.enabled ? Theme.text : Theme.textMuted
                font.pixelSize: Theme.fontSize + 1
                anchors.verticalCenter: parent.verticalCenter
            }
            FIcon { visible: btn.chevron; name: "chevron-down"; size: 14; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
        }
    }
    FToolTip { visible: btn.hovered && (btn.tip !== "" || btn.shortcutText !== "") ; text: btn.tip + (btn.shortcutText ? "  (" + btn.shortcutText + ")" : "") }
}
