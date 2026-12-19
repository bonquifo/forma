import QtQuick
import QtQuick.Controls.Basic
import FormaUI

Switch {
    id: sw
    implicitHeight: 22
    hoverEnabled: true
    Accessible.role: Accessible.CheckBox
    indicator: Rectangle {
        implicitWidth: 34; implicitHeight: 18
        x: sw.width - width
        y: (sw.height - height) / 2
        radius: 9
        color: sw.checked ? Theme.accent : Theme.separator
        border.width: sw.visualFocus ? 2 : 0
        border.color: Theme.focus
        Rectangle {
            x: sw.checked ? parent.width - width - 2 : 2
            y: 2; width: 14; height: 14; radius: 7
            color: "#FFFFFF"
            Behavior on x { NumberAnimation { duration: Theme.animMs } }
        }
        // non-colour cue for the on state
        Rectangle { visible: sw.checked && Theme.hc; x: 6; y: 8; width: 6; height: 2; color: Theme.accentText }
    }
    contentItem: Text {
        text: sw.text
        color: Theme.text
        font.pixelSize: Theme.fontSize
        verticalAlignment: Text.AlignVCenter
        rightPadding: sw.indicator.width + 8
    }
}
