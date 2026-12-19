import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Delete with impact preview: what goes, what depends on it, and (crystals) the site scope.
FDialog {
    id: d
    property var info: ({})
    property string scope: "site"
    title: info.title || qsTr("Delete")
    dialogWidth: 480
    Text { text: qsTr("Removes: %1").arg((info.items || []).join(", ")); color: Theme.text; wrapMode: Text.WordWrap; Layout.fillWidth: true; font.pixelSize: Theme.fontSize }
    Text {
        visible: (info.dependents || []).length > 0
        text: qsTr("Also removed because they depend on it: %1").arg((info.dependents || []).join(", "))
        color: Theme.warning; wrapMode: Text.WordWrap; Layout.fillWidth: true; font.pixelSize: Theme.fontSizeSmall
    }
    ColumnLayout {
        visible: !!info.crystal && info.atomCount > 0
        spacing: 4
        Text { text: qsTr("Scope (creates vacancies)"); color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall }
        FCheckBox { text: qsTr("All symmetry-equivalent sites"); checked: d.scope === "equivalent"; onToggled: d.scope = checked ? "equivalent" : "site" }
    }
    Text { text: qsTr("You can undo this with Ctrl+Z."); color: Theme.textMuted; font.pixelSize: 12 }
    footer: [
        Item { Layout.fillWidth: true },
        FButton { text: qsTr("Cancel"); onClicked: d.close() },
        FButton { kind: "danger"; text: qsTr("Delete"); onClicked: { d.accept(); App.confirmDelete(d.scope) } }
    ]
    onOpened: scope = "site"
}
