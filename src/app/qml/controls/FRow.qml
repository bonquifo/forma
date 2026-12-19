import QtQuick
import QtQuick.Layouts
import FormaUI

// Label + editor row inside an inspector section.
RowLayout {
    id: row
    property string label
    property int labelWidth: 112
    property bool secondary: false
    default property alias content: holder.data
    Layout.fillWidth: true
    spacing: 8
    Text {
        text: row.label
        color: row.secondary ? Theme.textSecondary : Theme.text
        font.pixelSize: Theme.fontSize
        Layout.preferredWidth: row.labelWidth
        Layout.alignment: Qt.AlignVCenter
        elide: Text.ElideRight
        visible: row.label !== ""
    }
    RowLayout {
        id: holder
        Layout.fillWidth: true
        spacing: 8
    }
}
