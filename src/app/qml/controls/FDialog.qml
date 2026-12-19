import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FormaUI

// Modal dialog frame: title, content column, footer buttons. Esc closes (reject).
Popup {
    id: dlg
    property string title
    property alias footer: footerRow.data
    default property alias content: body.data
    property int dialogWidth: 460
    signal accepted()
    signal rejected()
    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(dialogWidth, (parent ? parent.width : dialogWidth) - 40)
    padding: 0
    closePolicy: Popup.CloseOnEscape
    onClosed: if (!_acceptedFlag) rejected(); else _acceptedFlag = false
    property bool _acceptedFlag: false
    function accept() { _acceptedFlag = true; accepted(); close() }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.animMs } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.animMs } }
    background: Rectangle { color: Theme.raised; radius: 6; border.color: Theme.separator }
    contentItem: ColumnLayout {
        spacing: 0
        Accessible.role: Accessible.Dialog
        Accessible.name: dlg.title
        Text {
            text: dlg.title
            color: Theme.text
            font.pixelSize: 17
            font.weight: Font.DemiBold
            Layout.margins: 20
            Layout.bottomMargin: 12
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.Heading
        }
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            spacing: 10
        }
        RowLayout {
            id: footerRow
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.topMargin: 18
            spacing: 10
        }
    }
}
