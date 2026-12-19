import QtQuick
import QtQuick.Layouts
import FormaUI

RowLayout {
    property string label
    property string value
    property int labelWidth: 112
    Layout.fillWidth: true
    spacing: 8
    Text { text: label; color: Theme.text; font.pixelSize: Theme.fontSize; Layout.preferredWidth: labelWidth }
    Text {
        text: value; color: Theme.text; font.pixelSize: Theme.fontSize; font.features: { "tnum": 1 }
        Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.StyledText
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: label + " " + value
}
