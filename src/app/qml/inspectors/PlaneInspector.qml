import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Section plane (reference 01). Edits commit immediately; drags in the viewport commit on release.
ColumnLayout {
    spacing: 0
    readonly property var d: App.inspector
    FSection {
        title: qsTr("Section plane"); iconName: "plane"; large: true; showRule: false; collapsible: false; ruleBelow: true
        FFieldLabel { text: qsTr("Normal") }
        RowLayout {
            spacing: 9
            Layout.fillWidth: true
            FieldNumber { key: "nx"; decimals: width >= 66 ? 6 : 4; leftPadding: 4; rightPadding: 4; horizontalAlignment: TextInput.AlignHCenter; Accessible.name: qsTr("Normal x") }
            FieldNumber { key: "ny"; decimals: width >= 66 ? 6 : 4; leftPadding: 4; rightPadding: 4; horizontalAlignment: TextInput.AlignHCenter; Accessible.name: qsTr("Normal y") }
            FieldNumber { key: "nz"; decimals: width >= 66 ? 6 : 4; leftPadding: 4; rightPadding: 4; horizontalAlignment: TextInput.AlignHCenter; Accessible.name: qsTr("Normal z") }
        }
        FFieldLabel { text: qsTr("Miller indices"); visible: !!d.hasLattice; Layout.topMargin: 8 }
        RowLayout {
            visible: !!d.hasLattice
            spacing: 9
            Layout.fillWidth: true
            Repeater {
                model: ["h", "k", "l"]
                delegate: RowLayout {
                    required property string modelData
                    spacing: 9
                    Layout.fillWidth: true
                    Text { text: modelData; color: Theme.textSecondary; font.pixelSize: Theme.fontSize; Layout.preferredWidth: 12 }
                    FieldNumber { key: modelData; decimals: 0; step: 1; from: -12; to: 12; horizontalAlignment: TextInput.AlignHCenter
                                  Accessible.name: qsTr("Miller index %1").arg(modelData) }
                }
            }
        }
        FFieldLabel { text: qsTr("Offset"); Layout.topMargin: 8 }
        FSliderField {
            key: "offsetNm"
            value: d.offsetNm || 0
            from: d.offsetMinNm !== undefined ? d.offsetMinNm : -1
            to: d.offsetMaxNm !== undefined ? d.offsetMaxNm : 1
            decimals: 3
            unit: "nm"
            fieldWidth: 86
            spacing: 18
        }
        FRow { label: qsTr("Clip side"); labelWidth: 120; Layout.topMargin: 6; FieldCombo { key: "clip" } }
        FRow { label: qsTr("Show plane"); labelWidth: 120; Item { Layout.fillWidth: true } FieldSwitch { key: "showPlane" } }
    }
    FSection {
        title: qsTr("Appearance"); collapsible: false
        FRow { label: qsTr("Color"); labelWidth: 120; FieldCombo { key: "color"; swatch: true } }
        FRow { label: qsTr("Opacity"); labelWidth: 62; FSliderField { key: "opacity"; value: d.opacity || 0; from: 0; to: 1; decimals: 2; fieldWidth: 54; spacing: 18 } }
    }
    FSection {
        title: qsTr("Plane extent"); collapsible: false
        FRow { label: qsTr("Extent"); labelWidth: 120; FieldCombo { key: "extent" } }
    }
    FSection {
        title: qsTr("Info"); collapsible: false
        FInfoRow { label: qsTr("Plane"); value: d.planeLabel || ""; labelWidth: 120 }
        FInfoRow { visible: d.spacing !== undefined; label: qsTr("Spacing"); labelWidth: 120; value: d.spacing !== undefined ? Number(d.spacing).toFixed(4) + " Å" : "" }
        FInfoRow { visible: d.area !== undefined; label: qsTr("Area (cell)"); labelWidth: 120; value: d.area !== undefined ? Number(d.area).toFixed(3) + " Å²" : "" }
    }
    FSection {
        title: qsTr("Advanced"); expanded: false
        FRow { label: qsTr("Highlight sites"); labelWidth: 120; Item { Layout.fillWidth: true } FieldSwitch { key: "highlightSites" } }
        FRow {
            label: qsTr("Site tolerance"); labelWidth: 120; visible: !!d.highlightSites
            FieldNumber { key: "highlightTolerance"; decimals: 2; unit: "Å"; from: 0.01; to: 3 }
        }
        FInfoRow { visible: d.sitesOnPlane !== undefined; label: qsTr("Sites on plane"); labelWidth: 120; value: d.sitesOnPlane !== undefined ? String(d.sitesOnPlane) : "" }
        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
               text: qsTr("Area (cell) is the section of the plane through the outlined unit cell. Drag the square handle in the viewport to move the plane; hold Shift to snap to atomic layers.") }
    }
}
