import QtQuick
import QtQuick.Layouts
import FormaUI

// Transient notifications (bottom centre above the status bar). Errors stay until dismissed.
Column {
    id: toasts
    spacing: 8
    property var items: []
    function show(message, kind) {
        var l = items.slice()
        l.push({ id: Date.now() + Math.random(), message: message, kind: kind || "info" })
        if (l.length > 4) l.shift()
        items = l
    }
    function dismiss(id) { items = items.filter(function (t) { return t.id !== id }) }
    Repeater {
        model: toasts.items
        delegate: Rectangle {
            required property var modelData
            width: Math.min(560, Math.max(260, msg.implicitWidth + 70))
            height: Math.max(40, msg.implicitHeight + 18)
            radius: 5
            color: Theme.raised
            border.color: modelData.kind === "error" ? Theme.danger : modelData.kind === "warning" ? Theme.warning : Theme.separator
            Accessible.role: Accessible.AlertMessage
            Accessible.name: modelData.message
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 10
                FIcon { name: modelData.kind === "error" ? "error" : modelData.kind === "warning" ? "warning" : "info"; size: 17
                        color: modelData.kind === "error" ? Theme.danger : modelData.kind === "warning" ? Theme.warning : Theme.accent }
                Text { id: msg; text: modelData.message; color: Theme.text; font.pixelSize: Theme.fontSizeSmall; wrapMode: Text.WordWrap; Layout.fillWidth: true; Layout.maximumWidth: 470 }
                FToolButton { iconName: "close"; iconSize: 12; implicitWidth: 24; implicitHeight: 24; tip: qsTr("Dismiss"); onClicked: toasts.dismiss(modelData.id) }
            }
            Timer { running: modelData.kind !== "error"; interval: modelData.kind === "warning" ? 7000 : 4000; onTriggered: toasts.dismiss(modelData.id) }
        }
    }
}
