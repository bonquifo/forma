import QtQuick
import QtQuick.Controls.Basic
import FormaUI

CheckBox {
    id: cb
    implicitHeight: 24
    hoverEnabled: true
    indicator: Rectangle {
        implicitWidth: 16; implicitHeight: 16
        x: 0; y: (cb.height - height) / 2
        radius: 3
        color: cb.checked ? Theme.accent : Theme.field
        border.width: cb.visualFocus ? 2 : 1
        border.color: cb.visualFocus ? Theme.focus : (cb.checked ? Theme.accent : Theme.textMuted)
        FIcon { anchors.centerIn: parent; name: "check"; size: 14; color: Theme.accentText; visible: cb.checked }
    }
    contentItem: Text {
        text: cb.text
        color: cb.enabled ? Theme.text : Theme.textMuted
        font.pixelSize: Theme.fontSize
        leftPadding: 26
        verticalAlignment: Text.AlignVCenter
    }
}
