import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Hydrogen-like orbital (reference 03). Values are exact analytic results; edits commit immediately.
ColumnLayout {
    spacing: 0
    readonly property var d: App.inspector
    FSection {
        title: qsTr("Orbital"); iconName: "orbital"; large: true; showRule: false
        FRow { label: qsTr("State"); FieldCombo { key: "state" } }
        FRow { label: qsTr("Representation"); FieldCombo { key: "rep" } }
        FRow {
            label: d.rep === "slice" ? qsTr("Slice offset") : qsTr("Isovalue")
            visible: d.rep !== "slice"
            FSliderField { key: "isovalue"; value: d.isovalue || 0.01; from: (d.isoMax || 0.1) * 0.002; to: (d.isoMax || 0.1) * 0.95; decimals: 4; logarithmic: true; fieldWidth: 76 }
        }
        FRow {
            label: qsTr("Slice offset")
            visible: d.rep === "slice"
            FSliderField { key: "sliceOffset"; value: d.sliceOffset || 0; from: -20; to: 20; decimals: 2; unit: "a₀"; fieldWidth: 76 }
        }
        FRow { label: qsTr("Opacity"); FSliderField { key: "opacity"; value: d.opacity || 0; from: 0; to: 1; decimals: 2; fieldWidth: 76 } }
        Repeater {
            model: [ { k: "phasePositive", t: "+", l: qsTr("Phase colors") }, { k: "phaseNegative", t: "−", l: "" } ]
            delegate: FRow {
                required property var modelData
                label: modelData.l
                labelWidth: 112
                Item { visible: modelData.l === ""; Layout.preferredWidth: 112 }
                Rectangle { implicitWidth: 22; implicitHeight: 22; radius: 3; color: d[modelData.k] || "#000"; border.color: Theme.separator
                            Accessible.name: qsTr("Phase %1 color").arg(modelData.t) }
                FieldText { key: modelData.k; mono: true; font.capitalization: Font.AllUppercase
                            Accessible.name: qsTr("Phase %1 colour, hex").arg(modelData.t) }
            }
        }
        FRow { label: qsTr("Show nodes"); Item { Layout.fillWidth: true } FieldSwitch { key: "showNodes" } }
        ColumnLayout {
            visible: !!d.showNodes
            Layout.leftMargin: 4
            spacing: 2
            FieldCheck { key: "showNodalPlanes"; text: qsTr("Nodal planes (%1)").arg(d.nodalPlaneCount || 0); enabled: (d.nodalPlaneCount || 0) + (d.nodalConeCount || 0) > 0 }
            FieldCheck { key: "showNodalLines"; text: qsTr("Nodal lines (%1)").arg(d.nodalLineCount || 0); visible: (d.nodalLineCount || 0) > 0 }
            FieldCheck { key: "showRadialNodes"; text: qsTr("Radial nodes (%1)").arg(d.radialNodeCount || 0); visible: (d.radialNodeCount || 0) > 0 }
        }
    }
    LightingSection {}
    SamplingSection {}
    FSection {
        title: qsTr("Physics"); iconName: "info"; expanded: false
        FRow { label: qsTr("Nuclear charge Z"); FieldNumber { key: "zEff"; decimals: 2; from: 1; to: 20 } }
        FRow { label: qsTr("Grid resolution"); FieldNumber { key: "gridResolution"; decimals: 0; spin: true; step: 16; from: 48; to: Math.max(256, App.graphics.maxOrbitalGrid) } }
        FInfoRow { label: qsTr("Quantum numbers"); value: "n = " + d.n + ", l = " + d.l + ", m = " + d.m }
        FInfoRow { label: qsTr("Energy"); value: d.energyHartree !== undefined ? Number(d.energyHartree).toFixed(5) + " Eₕ  (" + Number(d.energyEv).toFixed(3) + " eV)" : "" }
        FInfoRow { label: qsTr("⟨r⟩"); value: d.meanRadius !== undefined ? Number(d.meanRadius).toFixed(3) + " a₀" : "" }
        FInfoRow { label: qsTr("Radial nodes at"); value: d.radialNodesText || "" }
        FInfoRow { label: qsTr("Isovalue units"); value: d.isoUnit || "" }
        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: d.ruleText || ""; color: Theme.textMuted; font.pixelSize: 12 }
        Text { visible: !!d.referenceNote; Layout.fillWidth: true; wrapMode: Text.WordWrap; text: d.referenceNote || ""; color: Theme.warning; font.pixelSize: 12 }
    }
}
