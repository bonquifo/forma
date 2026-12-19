import QtQuick
import QtQuick.Controls.impl
import FormaUI

// Monochrome line icon tinted at runtime.
Item {
    id: root
    property string name
    property int size: 18
    property color color: Theme.text
    implicitWidth: size
    implicitHeight: size
    width: size
    height: size
    Accessible.ignored: true
    IconImage {
        anchors.fill: parent
        source: root.name ? "qrc:/icons/" + root.name + ".svg" : ""
        sourceSize: Qt.size(root.size, root.size)
        color: root.color
    }
}
