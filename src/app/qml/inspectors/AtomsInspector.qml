import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Atom / bond selection: substitutions, moves and attributes are pending until Apply.
ColumnLayout {
    spacing: 0
    readonly property var d: App.inspector
    readonly property bool single: d.atomCount === 1
    FSection {
        title: App.inspectorTitle; iconName: "atom"; large: true; showRule: false
        FInfoRow { visible: single; label: qsTr("Atom"); value: d.label || "" }
        FInfoRow { visible: !single && !!d.composition; label: qsTr("Composition"); value: d.composition || "" }
        FRow {
            visible: d.atomCount > 0
            label: qsTr("Element")
            FComboBox {
                Layout.fillWidth: true
                choices: App.elementChoices()
                value: d.element || ""
                onPicked: (v) => App.setField("element", v, false)
                Accessible.name: qsTr("Element")
            }
        }
        FRow { visible: !!d.isCrystal && d.atomCount > 0; label: qsTr("Apply to"); FieldCombo { key: "scope" } }
        FRow {
            visible: single
            label: qsTr("Position (Å)")
            FieldNumber { key: "x"; decimals: 4; commit: false }
            FieldNumber { key: "y"; decimals: 4; commit: false }
            FieldNumber { key: "z_"; decimals: 4; commit: false }
        }
        FRow { visible: single; label: qsTr("Formal charge"); FieldNumber { key: "charge"; decimals: 0; spin: true; step: 1; from: -8; to: 8; commit: false } }
        FRow { visible: single; label: qsTr("Isotope (A)"); FieldNumber { key: "isotope"; decimals: 0; spin: true; step: 1; from: 0; to: 300; commit: false } }
        FRow { visible: d.atomCount > 0; label: qsTr("Frozen in relax"); Item { Layout.fillWidth: true } FieldSwitch { key: "frozen" } }
        FInfoRow { visible: d.cx !== undefined && !single; label: qsTr("Centroid"); value: d.cx !== undefined ? Number(d.cx).toFixed(3) + ", " + Number(d.cy).toFixed(3) + ", " + Number(d.cz).toFixed(3) + " Å" : "" }
    }
    FSection {
        visible: single
        title: qsTr("Element data"); iconName: "info"; expanded: false
        FInfoRow { label: qsTr("Name"); value: d.elementName || "" }
        FInfoRow { label: qsTr("Atomic number"); value: d.z !== undefined ? String(d.z) : "" }
        FInfoRow { label: qsTr("Standard mass"); value: d.mass !== undefined ? Number(d.mass).toFixed(4) + " u" : "" }
        FInfoRow { label: qsTr("Covalent radius"); value: d.covalent !== undefined ? Number(d.covalent).toFixed(2) + " Å" : "" }
        FInfoRow { label: qsTr("van der Waals"); value: d.vdw !== undefined ? Number(d.vdw).toFixed(2) + " Å" : "" }
        FInfoRow { label: qsTr("Neighbours"); value: d.neighbors !== undefined ? String(d.neighbors) : "" }
        FInfoRow { visible: !!d.siteLabel; label: qsTr("Site label"); value: d.siteLabel || "" }
        FInfoRow { visible: d.occupancy !== undefined && d.occupancy < 1; label: qsTr("Occupancy"); value: d.occupancy !== undefined ? Number(d.occupancy).toFixed(3) : "" }
        FInfoRow { visible: !!d.residue; label: qsTr("Residue"); value: d.residue || "" }
    }
    FSection {
        visible: !!d.bondText
        title: qsTr("Bond"); iconName: "bonds"
        FInfoRow { label: qsTr("Atoms"); value: d.bondText || "" }
        FInfoRow { label: qsTr("Length"); value: d.bondLength !== undefined ? Number(d.bondLength).toFixed(4) + " Å" : "" }
        FInfoRow { label: qsTr("Order"); value: d.bondOrder || "" }
        FInfoRow { label: qsTr("Origin"); value: d.bondInferred ? qsTr("Inferred") : qsTr("From file") }
        FInfoRow { visible: !!d.bondPeriodic; label: qsTr("Periodic"); value: qsTr("Crosses the cell boundary") }
    }
    FSection {
        title: qsTr("Actions"); iconName: "flask"
        GridLayout {
            columns: 2; Layout.fillWidth: true; columnSpacing: 8; rowSpacing: 8
            FButton { text: qsTr("Measure"); Layout.fillWidth: true; enabled: d.atomCount >= 2 && d.atomCount <= 4; onClicked: App.trigger("struct.measure") }
            FButton { text: qsTr("Frame"); Layout.fillWidth: true; onClicked: App.trigger("view.focus") }
            FButton { text: qsTr("Move (G)"); Layout.fillWidth: true; enabled: d.atomCount > 0; onClicked: App.trigger("tool.grab") }
            FButton { text: qsTr("Rotate (R)"); Layout.fillWidth: true; enabled: d.atomCount > 1; onClicked: App.trigger("tool.rotate") }
            FButton { text: qsTr("Drill down"); Layout.fillWidth: true; enabled: single; onClicked: App.trigger("nav.down") }
            FButton { kind: "danger"; text: qsTr("Delete…"); Layout.fillWidth: true; onClicked: App.trigger("edit.delete") }
        }
    }
}
