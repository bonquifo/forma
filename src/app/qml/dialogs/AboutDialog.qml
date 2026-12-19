import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FDialog {
    id: d
    title: qsTr("About FORMA")
    property string backend
    RowLayout {
        spacing: 16
        FIcon { name: "f-mark"; size: 44; color: Theme.text }
        ColumnLayout {
            spacing: 2
            Text { text: "FORMA " + App.version; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold }
            Text { text: qsTr("Desktop CAD for atomic structures, molecules, crystals and particles."); color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
    }
    FInfoRow { label: qsTr("Graphics"); value: d.backend; labelWidth: 120 }
    FInfoRow { label: "Qt"; value: App.qtVersion; labelWidth: 120 }
    FInfoRow { label: "RDKit"; value: App.rdkitVersion; labelWidth: 120 }
    FInfoRow { label: "Gemmi"; value: App.gemmiVersion; labelWidth: 120 }
    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
           text: qsTr("FORMA runs entirely on this computer. Its only network request is the update check (Edit › Preferences › Updates), which sends nothing about you or your work. FORMA is open source under the MIT License; Help › Third-party notices lists the components it uses and their licences.") }
    footer: [
        FButton { visible: Updater.configured; text: qsTr("Check for updates"); onClicked: { d.close(); App.trigger("help.updates") } },
        Item { Layout.fillWidth: true },
        FButton { kind: "primary"; text: qsTr("Close"); onClicked: d.close() }
    ]
}
