import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Apply / Revert / Stay when leaving an inspector with unapplied edits.
FDialog {
    id: d
    property string message
    title: qsTr("Unapplied changes")
    onRejected: App.resolvePending("stay")
    Text { text: d.message; color: Theme.textSecondary; wrapMode: Text.WordWrap; font.pixelSize: Theme.fontSize; Layout.fillWidth: true }
    footer: [
        Item { Layout.fillWidth: true },
        FButton { text: qsTr("Stay"); onClicked: d.close() },
        FButton { text: qsTr("Revert"); onClicked: { d._acceptedFlag = true; d.close(); App.resolvePending("revert") } },
        FButton { kind: "primary"; text: qsTr("Apply"); onClicked: { d._acceptedFlag = true; d.close(); App.resolvePending("apply") } }
    ]
}
