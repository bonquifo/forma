import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

ColumnLayout {
    spacing: 0
    readonly property var d: App.inspector
    FSection {
        title: App.inspectorTitle; iconName: d.type === "distance" ? "ruler" : "angle"; large: true; showRule: false
        Text {
            text: d.defined ? d.valueText : (d.error || qsTr("Undefined"))
            color: d.defined ? Theme.text : Theme.warning
            font.pixelSize: 24
            font.features: { "tnum": 1 }
            Layout.bottomMargin: 4
        }
        Repeater {
            model: d.atomLabels || []
            delegate: FInfoRow { required property var modelData; required property int index; label: qsTr("Atom %1").arg(index + 1); value: modelData }
        }
        FRow { visible: !!d.periodic; label: qsTr("Minimum image"); Item { Layout.fillWidth: true } FieldSwitch { key: "minimumImage" } }
        FRow { label: qsTr("Pinned label"); Item { Layout.fillWidth: true } FieldSwitch { key: "pinned" } }
    }
    FSection {
        title: qsTr("Constraint"); iconName: "lock"
        FRow { label: qsTr("Use as constraint"); Item { Layout.fillWidth: true } FieldSwitch { key: "constraint" } }
        FRow { visible: !!d.constraint; label: qsTr("Target"); FieldNumber { key: "target"; decimals: 3; unit: d.unit || "" } }
        FRow { visible: !!d.constraint; label: qsTr("Tolerance"); FieldNumber { key: "tolerance"; decimals: 3; unit: d.unit || ""; from: 0.000001 } }
        Text { visible: !!d.constraint; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
               text: qsTr("Constraints are checked when torsions are applied and restrained during force-field relaxation.") }
    }
    FSection {
        title: qsTr("Note"); iconName: "note"; expanded: !!d.note
        FieldText { key: "note"; placeholderText: qsTr("Add a note…") }
    }
}
