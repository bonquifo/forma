import QtQuick
import QtQuick.Controls.Basic
import FormaUI

ToolTip {
    id: tip
    delay: 550
    timeout: 8000
    font.pixelSize: Theme.fontSizeSmall
    contentItem: Text { text: tip.text; font: tip.font; color: Theme.text; wrapMode: Text.Wrap }
    background: Rectangle { color: Theme.raised; border.color: Theme.separator; radius: Theme.radius }
}
