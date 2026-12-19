import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FormaUI

// Modal dialog frame: title, content column, footer buttons. Esc closes (reject).
// The content scrolls when the window is too short to show all of it.
Popup {
    id: dlg
    property string title
    property alias footer: footerRow.data
    default property alias content: body.data
    property int dialogWidth: 460
    // room for the content: the window height less the margins, title and footer
    readonly property real maxBodyHeight: (parent ? parent.height : 800) - 40 - (titleText.implicitHeight + 32) - (footerRow.implicitHeight + 38)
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
            id: titleText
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
        Flickable {
            id: scroller
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(body.implicitHeight, Math.max(120, dlg.maxBodyHeight))
            contentWidth: width
            contentHeight: body.implicitHeight
            interactive: contentHeight > height + 1
            clip: interactive
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: scroller.interactive ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
            ColumnLayout {
                id: body
                x: 20
                width: scroller.width - 40
                spacing: 10
            }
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
