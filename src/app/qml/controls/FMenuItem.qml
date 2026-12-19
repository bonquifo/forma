import QtQuick
import QtQuick.Controls.Basic
import FormaUI

MenuItem {
    id: item
    property string shortcutText: action && action.shortcut ? action.shortcut.toString() : ""
    property bool isChecked: false
    implicitHeight: 30
    font.pixelSize: Theme.fontSize
    contentItem: Item {
        implicitWidth: label.implicitWidth + sc.implicitWidth + 60
        Text {
            id: label
            x: 26
            anchors.verticalCenter: parent.verticalCenter
            text: item.text
            color: item.enabled ? Theme.text : Theme.textMuted
            font: item.font
        }
        Text {
            id: sc
            anchors.right: parent.right
            anchors.rightMargin: item.subMenu ? 18 : 8
            anchors.verticalCenter: parent.verticalCenter
            text: item.shortcutText
            color: Theme.textMuted
            font.pixelSize: Theme.fontSizeSmall
        }
    }
    indicator: FIcon {
        x: 6; anchors.verticalCenter: parent.verticalCenter
        visible: item.isChecked || (item.checkable && item.checked)
        name: "check"; size: 15; color: Theme.accent
    }
    arrow: FIcon {
        x: item.width - width - 6; anchors.verticalCenter: parent.verticalCenter
        visible: item.subMenu; name: "chevron-right"; size: 14; color: Theme.textSecondary
    }
    background: Rectangle { color: item.highlighted ? Theme.selection : "transparent"; radius: 3 }
}
