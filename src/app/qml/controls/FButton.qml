import QtQuick
import QtQuick.Controls.Basic
import FormaUI

// Text button: "primary" (filled periwinkle), "secondary" (outlined), "danger", "ghost".
Button {
    id: btn
    property string kind: "secondary"
    property string iconName
    implicitHeight: 32
    implicitWidth: Math.max(84, contentItem.implicitWidth + 28)
    font.pixelSize: Theme.fontSize
    hoverEnabled: true
    Accessible.name: text
    contentItem: Row {
        spacing: 7
        FIcon { visible: btn.iconName !== ""; name: btn.iconName; size: 16; anchors.verticalCenter: parent.verticalCenter
                color: btn.kind === "primary" ? Theme.accentText : Theme.text }
        Text {
            text: btn.text
            font: btn.font
            anchors.verticalCenter: parent.verticalCenter
            color: !btn.enabled ? Theme.textMuted : (btn.kind === "primary" ? Theme.accentText : (btn.kind === "danger" ? "#FFFFFF" : Theme.text))
        }
    }
    background: Rectangle {
        radius: Theme.radius
        color: {
            if (btn.kind === "primary") return !btn.enabled ? Theme.alpha(Theme.accent, 0.35) : (btn.down ? Qt.darker(Theme.accent, 1.12) : (btn.hovered ? Theme.accentHover : Theme.accent))
            if (btn.kind === "danger") return btn.down ? Qt.darker(Theme.danger, 1.2) : (btn.hovered ? Qt.lighter(Theme.danger, 1.08) : Theme.danger)
            return btn.down ? Theme.pressed : (btn.hovered ? Theme.hover : "transparent")
        }
        border.width: btn.kind === "secondary" || btn.visualFocus ? 1 : 0
        border.color: btn.visualFocus ? Theme.focus : Theme.separator
    }
}
