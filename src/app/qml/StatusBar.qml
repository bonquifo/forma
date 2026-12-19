import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Forma
import FormaUI

// Bottom status strip: state, message, scene facts (computed by the controller), cursor / resolution / samples.
Rectangle {
    id: sb
    property var viewport: null
    color: Theme.shell
    implicitHeight: Theme.statusHeight
    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.separator }
    readonly property bool working: App.statusState === "Working"
    readonly property bool orbitalScene: App.sceneKind === "orbital"
    readonly property bool moleculeScene: App.sceneKind === "conformer" || App.sceneKind === "molecule"

    component Sep: Rectangle { implicitWidth: 1; implicitHeight: 16; color: Theme.separator; Layout.alignment: Qt.AlignVCenter }
    component Item_: Text {
        color: Theme.textSecondary
        font.pixelSize: Theme.fontSizeSmall
        font.features: { "tnum": 1 }
        textFormat: Text.PlainText
        Layout.alignment: Qt.AlignVCenter
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        spacing: 16
        Rectangle {
            width: 9; height: 9; radius: 4.5
            color: App.statusState === "Error" ? Theme.danger : (sb.working ? Theme.accent : Theme.success)
            Layout.alignment: Qt.AlignVCenter
            SequentialAnimation on opacity {
                running: sb.working && !App.reducedMotion
                loops: Animation.Infinite
                NumberAnimation { to: 0.35; duration: 600 }
                NumberAnimation { to: 1.0; duration: 600 }
                onRunningChanged: if (!running) parent.opacity = 1
            }
        }
        Text {
            text: App.statusState
            color: Theme.text
            font.pixelSize: Theme.fontSizeSmall
            Layout.alignment: Qt.AlignVCenter
            Accessible.role: Accessible.StatusBar
            Accessible.name: App.statusState + (App.statusMessage ? ": " + App.statusMessage : "")
        }
        Text {
            text: App.statusMessage
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeSmall
            elide: Text.ElideRight
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            Layout.minimumWidth: 40
        }
        FToolButton {
            visible: sb.working
            iconName: "close"; iconSize: 14; implicitHeight: 24; implicitWidth: 24
            tip: qsTr("Cancel background job")
            onClicked: App.cancelJobs()
        }
        Repeater {
            model: App.statusItems
            delegate: RowLayout {
                required property var modelData
                required property int index
                spacing: 16
                Sep { visible: index > 0 }
                Item_ { text: modelData }
            }
        }
        // cursor position (molecular scenes), resolution and samples (orbital / path traced)
        Sep { visible: sb.moleculeScene && sb.viewport && sb.viewport.hoverValid }
        Item_ {
            visible: sb.moleculeScene && sb.viewport && sb.viewport.hoverValid
            text: sb.viewport ? "X: " + sb.viewport.hoverPoint.x.toFixed(3) + " Å    Y: " + sb.viewport.hoverPoint.y.toFixed(3) + " Å    Z: " + sb.viewport.hoverPoint.z.toFixed(3) + " Å" : ""
        }
        Sep { visible: sb.orbitalScene || App.pathTracing }
        Item_ {
            visible: (sb.orbitalScene || App.pathTracing) && sb.viewport !== null
            text: sb.viewport ? qsTr("Res: %1 × %2").arg(Math.round(sb.viewport.width * Screen.devicePixelRatio)).arg(Math.round(sb.viewport.height * Screen.devicePixelRatio)) : ""
        }
        Sep { visible: sb.orbitalScene || App.pathTracing }
        Item_ {
            visible: sb.orbitalScene || App.pathTracing
            text: App.pathTracing ? qsTr("Samples: %1 / %2 (path traced)").arg(App.pathTraceSamples).arg(App.pathTraceTarget)
                                  : (sb.viewport ? qsTr("Samples: %1 (raster refinement)").arg(sb.viewport.refineFrame + 1) : "")
        }
    }
}
