import QtQuick
import QtQuick.Layouts
import FormaUI

// Caption above a group of fields (stacked inspector layout).
Text {
    color: Theme.text
    font.pixelSize: Theme.fontSize
    Layout.fillWidth: true
    Layout.topMargin: 2
    elide: Text.ElideRight
}
