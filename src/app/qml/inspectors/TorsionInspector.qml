import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Dihedral torsion editor (reference 02): pending until Apply (one undo step), Revert discards.
ColumnLayout {
    spacing: 0
    readonly property var d: App.inspector
    FSection {
        title: qsTr("Dihedral angle"); iconName: "torsion"; large: true; showRule: false; ruleBelow: true
        Repeater {
            model: 4
            delegate: FRow {
                required property int index
                label: qsTr("Atom %1").arg(index + 1)
                labelWidth: 92
                FComboBox {
                    Layout.fillWidth: true
                    choices: d.atomChoices || []
                    value: d.atomIds ? d.atomIds[index] : undefined
                    onPicked: (v) => App.setField("atom" + (index + 1), v, false)
                    Accessible.name: qsTr("Atom %1").arg(index + 1)
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.topMargin: 6; Layout.bottomMargin: 6; height: 1; color: Theme.separator }
        FRow {
            label: qsTr("Angle")
            Item { Layout.fillWidth: true }
            FNumberField {
                Layout.preferredWidth: 112
                value: d.angle || 0
                decimals: 1
                suffix: "°"
                spin: true
                step: 1
                from: -180; to: 180
                enabled: !d.ringBlocked
                onCommitted: (v) => App.setField("angle", v, false)
                Accessible.name: qsTr("Dihedral angle in degrees")
            }
        }
        FSlider {
            Layout.fillWidth: true
            from: -180; to: 180
            value: d.angle || 0
            enabled: !d.ringBlocked
            onMoved: App.setField("angle", value, false)
            Accessible.name: qsTr("Dihedral angle slider")
        }
        FDial {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 4
            value: d.angle || 0
            reference: d.originalAngle !== undefined ? d.originalAngle : NaN
            enabled: !d.ringBlocked
            onMoved: (v) => App.setField("angle", v, false)
        }
        Text {
            visible: !!d.ringBlocked
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: d.blockReason || ""
            color: Theme.warning
            font.pixelSize: Theme.fontSizeSmall
        }
        FRow { label: qsTr("Lock lengths"); Item { Layout.fillWidth: true } FieldSwitch { key: "lockLengths" } }
        FRow { label: qsTr("Show reference"); Item { Layout.fillWidth: true } FieldSwitch { key: "showReference" } }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 12
            FButton { kind: "primary"; text: qsTr("Apply"); Layout.fillWidth: true; implicitHeight: 34; enabled: App.inspectorDirty; onClicked: App.apply()
                      Accessible.description: qsTr("Commit the torsion edit as one undo step (Ctrl+Enter)") }
            FButton { kind: "secondary"; text: qsTr("Revert"); Layout.fillWidth: true; implicitHeight: 34; enabled: App.inspectorDirty; onClicked: App.revert() }
        }
    }
    FSection {
        title: qsTr("Bond lengths (Å)"); iconName: "bonds"
        Repeater {
            model: d.bondLengths || []
            delegate: FRow {
                required property var modelData
                label: modelData.label
                Item { Layout.fillWidth: true }
                FNumberField {
                    Layout.preferredWidth: 104
                    value: modelData.value
                    decimals: 4
                    // locked lengths stay legible (read-only, not disabled): they are live measurements
                    readOnly: d.lockLengths || !modelData.bonded
                    id: lenField
                    FToolTip {
                        visible: lenField.hovered && lenField.readOnly
                        text: d.lockLengths ? qsTr("Turn off Lock lengths to edit") : qsTr("Not a bonded pair")
                    }
                    onCommitted: (v) => App.setField("bond" + modelData.index, v, false)
                    Accessible.name: qsTr("Bond length %1").arg(modelData.label)
                }
            }
        }
    }
    FSection {
        title: qsTr("Advanced"); expanded: false
        FInfoRow { label: qsTr("Moving atoms"); value: d.movingAtoms !== undefined ? String(d.movingAtoms) : "" }
        FInfoRow { label: qsTr("Committed angle"); value: d.originalAngle !== undefined ? Number(d.originalAngle).toFixed(1) + "°" : "" }
        FInfoRow { label: qsTr("Close contacts"); value: d.clashCount !== undefined ? String(d.clashCount) : "" }
        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: d.clashText || ""; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall }
        Repeater {
            model: d.constraints || []
            delegate: FInfoRow {
                required property var modelData
                label: modelData.name
                value: (modelData.defined ? Number(modelData.value).toFixed(3) : "—") + " → " + Number(modelData.target).toFixed(3) + (modelData.satisfied ? "  ✓" : "  ✗")
            }
        }
    }
}
