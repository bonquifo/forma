import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Structure / crystal: display settings commit immediately; cell and supercell edits are pending (Apply).
ColumnLayout {
    spacing: 0
    readonly property var d: App.inspector
    FSection {
        title: d.isCrystal ? qsTr("Crystal") : qsTr("Structure"); iconName: d.isCrystal ? "lattice" : "molecule"; large: true; showRule: false
        FInfoRow { label: qsTr("Formula"); value: d.formula || "" }
        FInfoRow { label: qsTr("Type"); value: d.kindText || "" }
        FInfoRow { label: qsTr("Atoms"); value: d.atoms || "" }
        FInfoRow { label: qsTr("Bonds"); value: d.bonds || "" }
        FInfoRow { label: qsTr("Mass"); value: d.mass !== undefined ? Number(d.mass).toFixed(3) + " u" : "" }
        FInfoRow { visible: !!d.source; label: qsTr("Source"); value: d.source || "" }
        Text { visible: !!d.connectivityInferred; Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
               text: qsTr("Bonds inferred from covalent radii (the file had no connectivity).") }
        Repeater {
            model: d.warnings || []
            delegate: Text { required property string modelData; Layout.fillWidth: true; wrapMode: Text.WordWrap; text: "⚠ " + modelData; color: Theme.warning; font.pixelSize: 12 }
        }
    }
    FSection {
        visible: !!d.isCrystal
        title: qsTr("Lattice"); iconName: "crystal"
        FRow { label: "a, b, c (Å)"
            FieldNumber { key: "a"; decimals: 4; commit: false }
            FieldNumber { key: "b"; decimals: 4; commit: false }
            FieldNumber { key: "c"; decimals: 4; commit: false } }
        FRow { label: "α, β, γ (°)"
            FieldNumber { key: "alpha"; decimals: 2; commit: false }
            FieldNumber { key: "beta"; decimals: 2; commit: false }
            FieldNumber { key: "gamma"; decimals: 2; commit: false } }
        FRow { label: qsTr("Supercell")
            FieldNumber { key: "repA"; decimals: 0; spin: true; step: 1; from: 1; to: 64; commit: false }
            FieldNumber { key: "repB"; decimals: 0; spin: true; step: 1; from: 1; to: 64; commit: false }
            FieldNumber { key: "repC"; decimals: 0; spin: true; step: 1; from: 1; to: 64; commit: false } }
        FInfoRow { label: qsTr("Space group"); value: d.spaceGroup || "" }
        FInfoRow { label: qsTr("Basis sites"); value: d.basisSites !== undefined ? String(d.basisSites) : "" }
        FInfoRow { label: qsTr("Cell volume"); value: d.volume !== undefined ? Number(d.volume).toFixed(3) + " Å³" : "" }
        FInfoRow { label: qsTr("Memory estimate"); value: d.estimateMB !== undefined ? Number(d.estimateMB).toFixed(1) + " MB" : "" }
        Text { visible: d.symmetryValid === false; Layout.fillWidth: true; wrapMode: Text.WordWrap; text: d.symmetryNote || ""; color: Theme.warning; font.pixelSize: 12 }
    }
    FSection {
        title: qsTr("Display"); iconName: "sliders"
        FRow { label: qsTr("Representation"); FieldCombo { key: "rep" } }
        FRow { label: qsTr("Colors"); FieldCombo { key: "colors"; choicesKey: "colorChoices" } }
        FRow { label: qsTr("Atom scale"); FSliderField { key: "atomScale"; value: d.atomScale || 0; from: 0.05; to: 1.2; decimals: 2 } }
        FRow { label: qsTr("Bond radius"); FSliderField { key: "bondRadius"; value: d.bondRadius || 0; from: 0.02; to: 0.6; decimals: 2; unit: "Å"; fieldWidth: 76 } }
        FRow { label: qsTr("Roughness"); FSliderField { key: "roughness"; value: d.roughness || 0; from: 0.02; to: 1; decimals: 2 } }
        FRow { label: qsTr("Metallic"); FSliderField { key: "metallic"; value: d.metallic || 0; from: 0; to: 1; decimals: 2 } }
        FRow { label: qsTr("Show atoms"); Item { Layout.fillWidth: true } FieldSwitch { key: "showAtoms" } }
        FRow { label: qsTr("Show bonds"); Item { Layout.fillWidth: true } FieldSwitch { key: "showBonds" } }
        FRow { visible: !!d.isCrystal; label: qsTr("Boundary images"); Item { Layout.fillWidth: true } FieldSwitch { key: "showBoundaryImages" } }
    }
    FSection {
        title: qsTr("Tools"); iconName: "flask"; expanded: false
        GridLayout {
            columns: 2
            Layout.fillWidth: true
            columnSpacing: 8; rowSpacing: 8
            FButton { visible: !!d.isMolecule; text: qsTr("Relax (MMFF94)"); Layout.fillWidth: true; onClicked: App.trigger("struct.relax") }
            FButton { visible: !!d.isMolecule; text: qsTr("Add hydrogens"); Layout.fillWidth: true; onClicked: App.trigger("struct.addH") }
            FButton { visible: !!d.isMolecule; text: qsTr("Remove hydrogens"); Layout.fillWidth: true; onClicked: App.trigger("struct.removeH") }
            FButton { text: qsTr("Validate"); Layout.fillWidth: true; onClicked: App.trigger("struct.validate") }
            FButton { visible: !!d.isCrystal; text: qsTr("Crop to sphere…"); Layout.fillWidth: true; onClicked: App.trigger("struct.crop") }
            FButton { visible: !!d.isCrystal; text: qsTr("Surface sites"); Layout.fillWidth: true; onClicked: App.trigger("struct.surface") }
            FButton { visible: !!d.isCrystal; text: qsTr("Plane (111)"); Layout.fillWidth: true; onClicked: App.trigger("struct.plane111") }
            FButton { text: qsTr("Capture revision"); Layout.fillWidth: true; onClicked: App.trigger("struct.revision") }
        }
    }
    LightingSection { expanded: false }
}
