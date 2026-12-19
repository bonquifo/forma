import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import Forma
import FormaUI

FDialog {
    id: d
    title: qsTr("Recover unsaved work")
    dialogWidth: 520
    closePolicy: Popup.NoAutoClose
    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textSecondary; font.pixelSize: Theme.fontSize
           text: qsTr("FORMA did not shut down normally. These autosaved documents can be restored:") }
    Repeater {
        model: App.recoveryItems
        delegate: RowLayout {
            required property var modelData
            required property int index
            Layout.fillWidth: true
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Text { text: modelData.title || qsTr("Untitled"); color: Theme.text; font.pixelSize: Theme.fontSize }
                Text { text: (modelData.filePath || qsTr("never saved")) + " Â· " + modelData.saved; color: Theme.textMuted; font.pixelSize: 12; elide: Text.ElideMiddle; Layout.fillWidth: true }
            }
            FButton { kind: "primary"; text: qsTr("Recover"); onClicked: { d.accept(); App.recover(index) } }
        }
    }
    footer: [ Item { Layout.fillWidth: true }, FButton { text: qsTr("Discard all"); onClicked: { d.accept(); App.discardRecovery() } } ]
}
