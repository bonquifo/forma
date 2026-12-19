import QtQuick
import QtQuick.Controls.Basic
import Forma
import FormaUI

// One 3D pane: GPU viewport plus QML overlays (title, gizmo, labels, handles, HUDs, camera pill).
Item {
    id: pane
    property int paneIndex: 0
    property alias viewport: vp
    readonly property var info: App.panes.length > paneIndex ? App.panes[paneIndex] : ({ title: "", subtitle: "", active: false })
    readonly property bool isActive: App.activePane === paneIndex
    readonly property bool multi: App.panes.length > 1
    // overlay ink adapts to the studio background (silver is light)
    readonly property bool lightBg: App.background === "silver"
    readonly property color ink: lightBg ? "#1B1E23" : Theme.text
    readonly property color inkSecondary: lightBg ? "#4A505A" : Theme.textSecondary
    signal contextMenu(real x, real y)
    clip: true

    Viewport {
        id: vp
        anchors.fill: parent
        focus: pane.isActive
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("3D viewport: %1, %2").arg(pane.info.title).arg(pane.info.subtitle)
        Accessible.description: qsTr("Middle-drag orbits, Shift+middle-drag pans, wheel zooms, F fits, Home resets.")
        Component.onCompleted: App.registerViewport(vp, pane.paneIndex)
        Component.onDestruction: App.unregisterViewport(vp)
        onContextMenuRequested: (x, y) => pane.contextMenu(x, y)
        Keys.onTabPressed: (e) => { App.docksVisible = !App.docksVisible; e.accepted = true }
        Keys.onEscapePressed: (e) => { e.accepted = App.handleEscape() }
        Keys.onReturnPressed: App.handleEnter()
        Keys.onEnterPressed: App.handleEnter()
    }

    // path-traced preview (CPU), shown when converging and the camera is still
    Image {
        anchors.fill: parent
        visible: App.pathTracing && pane.isActive && !vp.interacting && App.pathTraceSamples > 0 && source != ""
        source: App.pathTraceUrl
        cache: false
        smooth: true
        asynchronous: false
        fillMode: Image.Stretch
    }

    // overlay labels (measurements, torsion callout, nodes, notes)
    Repeater {
        model: vp.overlay
        delegate: Item {
            required property var modelData
            x: modelData.x
            y: modelData.y
            readonly property bool callout: modelData.kind === 1   // torsion
            readonly property bool info: modelData.kind === 5
            // leader line for the torsion callout
            Rectangle {
                visible: parent.callout
                width: 46; height: 1.3
                color: pane.ink
                antialiasing: true
                transformOrigin: Item.Left
                rotation: -48
            }
            Rectangle {
                id: chip
                x: parent.callout ? 26 : 8
                y: parent.callout ? -62 : -26
                width: lbl.implicitWidth + 18
                height: lbl.implicitHeight + 10
                radius: 4
                color: parent.info ? "transparent" : Theme.alpha(Theme.shell, 0.92)
                border.color: modelData.selected ? Theme.accent : (parent.info ? "transparent" : Theme.separator)
                Text {
                    id: lbl
                    anchors.centerIn: parent
                    text: modelData.text
                    color: parent.parent.info ? Theme.textSecondary : Theme.text
                    font.pixelSize: parent.parent.callout ? 15 : 13
                    font.features: { "tnum": 1 }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: App.selectObject(modelData.object, 0) }
            }
        }
    }

    // section-plane offset handle
    Rectangle {
        visible: vp.planeHandleVisible
        x: vp.planeHandle.x - 6
        y: vp.planeHandle.y - 6
        width: 12; height: 12
        color: "#FFFFFF"
        border.color: "#1B1E23"
        border.width: 1
        Accessible.role: Accessible.Indicator
        Accessible.name: qsTr("Section plane offset handle. Drag to move the plane; Shift snaps to atomic layers.")
    }

    // box selection
    Rectangle {
        visible: vp.boxRect.width > 0
        x: vp.boxRect.x; y: vp.boxRect.y; width: vp.boxRect.width; height: vp.boxRect.height
        color: Theme.alpha(Theme.accent, 0.10)
        border.color: Theme.accent
        border.width: 1
    }

    // title / subtitle (projection toggles on click)
    Column {
        x: 22; y: 14
        spacing: 3
        Text {
            text: pane.info.title
            color: pane.ink
            font.pixelSize: pane.multi ? 17 : Theme.titleSize
            font.weight: Font.DemiBold
        }
        Row {
            spacing: 6
            Text { text: pane.info.subtitle; color: pane.inkSecondary; font.pixelSize: Theme.fontSize }
            Text { text: "/"; color: pane.inkSecondary; font.pixelSize: Theme.fontSize }
            Text {
                text: vp.orthographic ? qsTr("Orthographic") : qsTr("Perspective")
                color: projMouse.containsMouse || vp.orthographic ? (pane.lightBg ? "#3F55C8" : Theme.accent) : pane.inkSecondary
                font.pixelSize: Theme.fontSize
                MouseArea { id: projMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: vp.orthographic = !vp.orthographic }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Projection: %1. Activate to toggle.").arg(text)
            }
        }
    }

    AxisGizmo {
        anchors.right: parent.right
        anchors.rightMargin: 18
        anchors.top: parent.top
        anchors.topMargin: 14
        axes: vp.gizmo
        ink: pane.ink
        inkSecondary: pane.inkSecondary
        onSnap: (a) => vp.snapAxis(a)
    }

    // path tracing / compare badges
    Row {
        anchors.top: parent.top
        anchors.topMargin: 20
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 8
        Rectangle {
            visible: App.pathTracing && pane.isActive
            radius: 4
            color: Theme.alpha(Theme.shell, 0.9)
            border.color: Theme.separator
            width: ptText.implicitWidth + 18; height: 26
            Text {
                id: ptText
                anchors.centerIn: parent
                color: Theme.text
                font.pixelSize: Theme.fontSizeSmall
                text: vp.interacting ? qsTr("Path traced \u00B7 raster preview while moving")
                                     : qsTr("Path traced (%1) \u00B7 %2 / %3 spp").arg(App.pathTraceDevice).arg(App.pathTraceSamples).arg(App.pathTraceTarget)
            }
        }
        Rectangle {
            visible: App.compareMode !== "off" && pane.paneIndex === 0
            radius: 4
            color: Theme.alpha(Theme.shell, 0.9)
            border.color: Theme.accent
            width: cmpText.implicitWidth + 18; height: 26
            Text { id: cmpText; anchors.centerIn: parent; color: Theme.text; font.pixelSize: Theme.fontSizeSmall
                   text: App.compareMode === "ghost" ? qsTr("Ghost: committed revision overlay") : qsTr("Side by side with revision") }
        }
        Rectangle {
            // dynamic resolution: shown only while the viewport renders below native resolution
            visible: vp.renderScale < 0.999
            radius: 4
            color: Theme.alpha(Theme.shell, 0.9)
            border.color: Theme.separator
            width: scaleText.implicitWidth + 18; height: 26
            Text { id: scaleText; anchors.centerIn: parent; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall; font.features: { "tnum": 1 }
                   text: qsTr("Render scale %1 % while moving").arg(Math.round(vp.renderScale * 100)) }
        }
    }

    // tool hint / typed transform HUD
    Rectangle {
        readonly property string hudText: App.transformMode !== ""
            ? (App.transformMode === "move" ? qsTr("Move") : qsTr("Rotate")) + "   " + (App.transformAxis ? App.transformAxis.toUpperCase() : qsTr("axis?")) + "   "
              + (App.transformText || "0") + (App.transformMode === "move" ? " \u00C5" : "\u00B0") + qsTr("    X/Y/Z axis \u00B7 type a value \u00B7 Enter applies \u00B7 Esc cancels")
            : App.toolHint
        visible: pane.isActive && hudText !== ""
        anchors.left: parent.left
        anchors.leftMargin: 20
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 76
        radius: 4
        color: Theme.alpha(Theme.shell, 0.92)
        border.color: App.transformMode !== "" ? Theme.accent : Theme.separator
        width: hud.implicitWidth + 20
        height: 28
        Text { id: hud; anchors.centerIn: parent; text: parent.hudText; color: Theme.text; font.pixelSize: Theme.fontSizeSmall; font.features: { "tnum": 1 } }
        Accessible.role: Accessible.StaticText
        Accessible.name: hudText
    }

    // nucleus: conceptual quark-composition inset
    Rectangle {
        visible: App.sceneKind === "nucleus" && pane.paneIndex === 0
        anchors.left: parent.left
        anchors.leftMargin: 20
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 20
        width: 236; height: 112
        radius: 5
        color: Theme.alpha(Theme.shell, 0.94)
        border.color: Theme.separator
        Column {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 7
            Text { text: qsTr("Nucleon composition (conceptual)"); color: Theme.text; font.pixelSize: Theme.fontSizeSmall; font.weight: Font.DemiBold }
            Repeater {
                model: [ { n: qsTr("Proton  p"), q: ["u", "u", "d"], c: "#E5766E" }, { n: qsTr("Neutron  n"), q: ["u", "d", "d"], c: "#8FA8FF" } ]
                delegate: Row {
                    required property var modelData
                    spacing: 8
                    Rectangle { width: 12; height: 12; radius: 6; color: modelData.c; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: modelData.n; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall; width: 80 }
                    Repeater {
                        model: modelData.q
                        delegate: Rectangle {
                            required property string modelData
                            width: 20; height: 20; radius: 10
                            color: modelData === "u" ? "#3E4A6E" : "#5A3E4E"
                            border.color: Theme.separator
                            Text { anchors.centerIn: parent; text: modelData; color: Theme.text; font.pixelSize: 12 }
                        }
                    }
                }
            }
            Text { text: qsTr("Quark charges: u = +2/3 e, d = \u22121/3 e"); color: Theme.textMuted; font.pixelSize: 11 }
        }
    }

    CameraPill {
        viewport: vp
        visible: pane.width > 360
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
    }

    // active-pane outline in multi-pane layouts
    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border.width: pane.multi && pane.isActive ? 1.5 : 0
        border.color: Theme.accent
        visible: pane.multi
    }

    DropArea {
        anchors.fill: parent
        onDropped: (drop) => { if (!drop.hasUrls) return; var u = drop.urls[0].toString(); if (!u.toLowerCase().endsWith(".forma") && (drop.modifiers & Qt.ShiftModifier)) App.importFile(u, true); else ApplicationWindow.window.guarded(function () { App.openFile(u) }) }
    }
}
