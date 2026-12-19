import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FDialog {
    id: d
    title: qsTr("New molecule from SMILES")
    property bool intoCurrent: false
    FTextField {
        id: field
        Layout.fillWidth: true
        mono: true
        placeholderText: "CC(=O)Nc1ccc(cc1)-c1ccccc1"
        onAccepted: go()
        Accessible.name: qsTr("SMILES string")
    }
    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
           text: qsTr("RDKit parses the SMILES, adds hydrogens and embeds 3D coordinates (ETKDGv3, then MMFF94). Runs in the background.") }
    FCheckBox { text: qsTr("Add to the current scene"); checked: d.intoCurrent; onToggled: d.intoCurrent = checked }
    function go() { if (field.text.trim() === "") return; d.accept(); App.importSmiles(field.text.trim(), !d.intoCurrent) }
    footer: [
        Item { Layout.fillWidth: true },
        FButton { text: qsTr("Cancel"); onClicked: d.close() },
        FButton { kind: "primary"; text: qsTr("Create"); enabled: field.text.trim() !== ""; onClicked: d.go() }
    ]
    onOpened: { field.text = ""; field.forceActiveFocus() }
}
