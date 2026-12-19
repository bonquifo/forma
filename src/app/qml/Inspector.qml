import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Forma
import FormaUI

// Right dock: Inspector tab, per-kind editor, error banner, Apply / Revert for pending edits.
Rectangle {
    id: insp
    color: Theme.dock
    readonly property string kind: App.inspectorKind
    readonly property bool pendingMode: !!App.inspector.pendingMode
    // the torsion editor carries its own Apply / Revert row (reference 02); other pending edits use the footer
    readonly property bool showApply: kind !== "torsion" && (pendingMode || App.inspectorDirty && kind !== "plane" && kind !== "orbital")
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Inspector: %1").arg(App.inspectorTitle)

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        // tab header
        Item {
            Layout.fillWidth: true
            implicitHeight: 48
            Row {
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.bottom: parent.bottom
                spacing: 24
                Column {
                    spacing: 11
                    Text { text: qsTr("Inspector"); color: Theme.text; font.pixelSize: Theme.fontSizeMenu; font.weight: Font.Medium }
                    Rectangle { width: parent.width; height: 2; radius: 1; color: Theme.accent }
                }
            }
            Text {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: App.inspectorDirty ? qsTr("Unapplied changes") : ""
                color: Theme.accent
                font.pixelSize: 12
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separator }
        }
        // error banner
        Rectangle {
            visible: App.inspectorError !== ""
            Layout.fillWidth: true
            Layout.margins: 10
            implicitHeight: errText.implicitHeight + 18
            radius: Theme.radius
            color: Theme.alpha(Theme.danger, 0.14)
            border.color: Theme.danger
            RowLayout {
                anchors.fill: parent
                anchors.margins: 9
                spacing: 8
                FIcon { name: "warning"; size: 16; color: Theme.danger; Layout.alignment: Qt.AlignTop }
                Text { id: errText; text: App.inspectorError; color: Theme.text; wrapMode: Text.WordWrap; font.pixelSize: Theme.fontSizeSmall; Layout.fillWidth: true }
            }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: App.inspectorError
        }
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Loader {
                width: scroll.availableWidth
                sourceComponent: insp.kind === "plane" ? planeC
                               : insp.kind === "torsion" ? torsionC
                               : insp.kind === "orbital" ? orbitalC
                               : insp.kind === "structure" ? structureC
                               : insp.kind === "atoms" ? atomsC
                               : insp.kind === "measurement" ? measurementC
                               : insp.kind === "scene" ? sceneC
                               : genericC
            }
        }
        // Apply / Revert
        Rectangle {
            visible: insp.showApply
            Layout.fillWidth: true
            implicitHeight: 64
            color: Theme.dock
            Rectangle { width: parent.width; height: 1; color: Theme.separator }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 16
                spacing: 12
                FButton {
                    kind: "primary"
                    text: qsTr("Apply")
                    Layout.fillWidth: true
                    implicitHeight: 32
                    enabled: App.inspectorDirty
                    onClicked: App.apply()
                    Accessible.description: qsTr("Commit the pending edit as one undo step (Ctrl+Enter)")
                }
                FButton {
                    kind: "secondary"
                    text: qsTr("Revert")
                    Layout.fillWidth: true
                    implicitHeight: 32
                    enabled: App.inspectorDirty
                    onClicked: App.revert()
                }
            }
        }
    }
    Component { id: planeC; PlaneInspector {} }
    Component { id: torsionC; TorsionInspector {} }
    Component { id: orbitalC; OrbitalInspector {} }
    Component { id: structureC; StructureInspector {} }
    Component { id: atomsC; AtomsInspector {} }
    Component { id: measurementC; MeasurementInspector {} }
    Component { id: sceneC; SceneInspector {} }
    Component { id: genericC; GenericInspector {} }
}
