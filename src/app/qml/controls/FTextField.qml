import QtQuick
import QtQuick.Controls.Basic
import FormaUI

TextField {
    id: field
    property string unit
    property bool mono: false
    implicitHeight: Theme.fieldHeight
    font.pixelSize: Theme.fontSize
    font.features: { "tnum": 1 }
    color: enabled ? Theme.text : Theme.textMuted
    placeholderTextColor: Theme.textMuted
    selectionColor: Theme.selection
    selectedTextColor: Theme.text
    leftPadding: 9
    rightPadding: unitLabel.visible ? unitLabel.implicitWidth + 14 : 9
    verticalAlignment: TextInput.AlignVCenter
    selectByMouse: true
    Accessible.role: Accessible.EditableText
    background: Rectangle {
        radius: Theme.radius - 1
        color: Theme.field
        border.width: 1
        border.color: field.activeFocus ? Theme.focus : (field.hovered ? Qt.lighter(Theme.separator, 1.25) : Theme.separator)
    }
    Text {
        id: unitLabel
        visible: field.unit !== ""
        text: field.unit
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSizeSmall
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
    }
}
