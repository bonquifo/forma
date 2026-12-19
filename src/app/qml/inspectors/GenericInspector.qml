import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Unit cell, annotation, nucleus, axes and plain group objects.
ColumnLayout {
    spacing: 0
    readonly property var d: App.inspector
    readonly property string k: App.inspectorKind
    FSection {
        title: App.inspectorTitle; large: true; showRule: false
        iconName: k === "unitcell" ? "cube" : k === "annotation" ? "note" : k === "nucleus" ? "nucleus" : k === "axes" ? "axes" : "group"
        FRow { label: qsTr("Name"); FieldText { key: "name" } }
        FRow { label: qsTr("Visible"); Item { Layout.fillWidth: true } FieldSwitch { key: "visible" } }
        FInfoRow { visible: k === "object"; label: qsTr("Children"); value: d.childCount !== undefined ? String(d.childCount) : "" }
    }
    FSection {
        visible: k === "unitcell"
        title: qsTr("Outlined cell"); iconName: "cube"
        FRow { label: qsTr("Cell index")
            FieldNumber { key: "cellI"; decimals: 0; spin: true; step: 1; from: 0; to: d.cellMax ? d.cellMax[0] : 0 }
            FieldNumber { key: "cellJ"; decimals: 0; spin: true; step: 1; from: 0; to: d.cellMax ? d.cellMax[1] : 0 }
            FieldNumber { key: "cellK"; decimals: 0; spin: true; step: 1; from: 0; to: d.cellMax ? d.cellMax[2] : 0 } }
        FRow { label: qsTr("Line width"); FSliderField { key: "lineWidth"; value: d.lineWidth || 1; from: 0.5; to: 6; decimals: 1; unit: "px"; fieldWidth: 70 } }
        FRow { label: qsTr("Color"); FieldText { key: "color"; mono: true } }
        FInfoRow { label: qsTr("Lengths"); value: d.latticeText || "" }
        FInfoRow { label: qsTr("Angles"); value: d.anglesText || "" }
        FInfoRow { label: qsTr("Volume"); value: d.volume !== undefined ? Number(d.volume).toFixed(3) + " Å³" : "" }
    }
    FSection {
        visible: k === "annotation"
        title: qsTr("Annotation"); iconName: "note"
        FRow { label: qsTr("Text"); FieldText { key: "text" } }
        FRow { label: qsTr("Color"); FieldText { key: "color"; mono: true } }
        FInfoRow { visible: !!d.anchored; label: qsTr("Anchored to"); value: d.anchorText || "" }
    }
    FSection {
        visible: k === "nucleus"
        title: qsTr("Nucleus"); iconName: "nucleus"
        FInfoRow { label: qsTr("Element"); value: (d.element || "") + "  (Z = " + d.z + ")" }
        FRow { label: qsTr("Isotope"); FieldCombo { key: "a"; choicesKey: "isotopeChoices" } }
        FInfoRow { label: qsTr("Protons"); value: d.z !== undefined ? String(d.z) : "" }
        FInfoRow { label: qsTr("Neutrons"); value: d.neutrons !== undefined ? String(d.neutrons) : "" }
        FInfoRow { label: qsTr("Radius ≈ 1.2·A^⅓"); value: d.radiusFm !== undefined ? Number(d.radiusFm).toFixed(2) + " fm" : "" }
        FRow { label: qsTr("Quark inset"); Item { Layout.fillWidth: true } FieldSwitch { key: "showComposition" } }
        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
               text: (d.isotopeNote ? d.isotopeNote + "  " : "") + qsTr("Nucleon positions are a schematic packing, not a measured structure.") }
    }
    FSection {
        visible: k === "axes"
        title: qsTr("Axes"); iconName: "axes"
        FRow { label: qsTr("Length"); FieldNumber { key: "axesLength"; decimals: 2 } }
        FRow { label: qsTr("Labels"); Item { Layout.fillWidth: true } FieldSwitch { key: "axesLabels" } }
    }
}
