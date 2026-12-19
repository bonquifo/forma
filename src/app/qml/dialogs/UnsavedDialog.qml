import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Save / Don't save / Cancel before discarding a modified document.
FDialog {
    id: d
    property var onDone: null       // function(proceed)
    title: qsTr("Save changes to \u201C%1\u201D?").arg(App.documentTitle)
    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textSecondary; font.pixelSize: Theme.fontSize
           text: qsTr("Your changes will be lost if you don't save them.") }
    signal saveRequested()
    footer: [
        FButton { text: qsTr("Don't save"); onClicked: { d.accept(); if (d.onDone) d.onDone(true) } },
        Item { Layout.fillWidth: true },
        FButton { text: qsTr("Cancel"); onClicked: d.close() },
        FButton { kind: "primary"; text: qsTr("Save"); onClicked: { d.accept(); d.saveRequested() } }
    ]
    onRejected: if (onDone) onDone(false)
}
