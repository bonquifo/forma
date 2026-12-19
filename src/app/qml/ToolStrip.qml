import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Forma
import FormaUI

// Tool bar: Select / Transform / Measure / Section / Annotate (each with an options menu) and viewport layouts.
Rectangle {
    id: strip
    color: Theme.shell
    implicitHeight: Theme.toolBarHeight
    property bool compact: width < 1180
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separator }

    component ToolGroup: Rectangle {
        id: tg
        property string tool
        property string iconName
        property string label
        property var menu
        property string shortcut
        readonly property bool active: App.tool === tool
        implicitWidth: row.implicitWidth + 22
        implicitHeight: 34
        radius: Theme.radius
        color: active ? Theme.hover : (ma.containsMouse || chev.containsMouse ? Theme.alpha(Theme.hover, 0.55) : "transparent")
        border.width: activeFocus ? 1.5 : 0
        border.color: Theme.focus
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label + qsTr(" tool")
        Accessible.checked: active
        Keys.onSpacePressed: App.tool = tool
        Keys.onReturnPressed: App.tool = tool
        Keys.onDownPressed: menu.popup(tg, 0, tg.height + 4)
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 10
            FIcon { name: tg.iconName; size: 20; color: tg.active ? Theme.text : Theme.text; anchors.verticalCenter: parent.verticalCenter }
            Text { visible: !strip.compact; text: tg.label; font.pixelSize: Theme.fontSizeMenu; color: Theme.text; anchors.verticalCenter: parent.verticalCenter }
            Item {
                width: 16; height: 20
                anchors.verticalCenter: parent.verticalCenter
                FIcon { anchors.centerIn: parent; name: "chevron-down"; size: 14; color: Theme.textSecondary }
                MouseArea { id: chev; anchors.fill: parent; anchors.margins: -7; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: tg.menu.popup(tg, 0, tg.height + 4) }
            }
        }
        MouseArea { id: ma; anchors.fill: parent; anchors.rightMargin: 28; hoverEnabled: true; onClicked: App.tool = tg.tool }
        FToolTip { visible: ma.containsMouse; text: tg.label + "  (" + tg.shortcut + ")" }
    }
    component VSep: Rectangle { width: 1; height: 24; color: Theme.separator; anchors.verticalCenter: parent ? parent.verticalCenter : undefined }

    Row {
        anchors.left: parent.left
        anchors.leftMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        spacing: strip.compact ? 8 : 18
        ToolGroup { tool: "select"; iconName: "select"; label: qsTr("Select"); menu: selectMenu; shortcut: "V" }
        VSep {}
        ToolGroup { tool: "transform"; iconName: "move"; label: qsTr("Transform"); menu: transformMenu; shortcut: "G / R" }
        VSep {}
        ToolGroup { tool: "measure"; iconName: "ruler"; label: qsTr("Measure"); menu: measureMenu; shortcut: "M" }
        VSep {}
        ToolGroup { tool: "section"; iconName: "section"; label: qsTr("Section"); menu: sectionMenu; shortcut: "S" }
        VSep {}
        ToolGroup { tool: "annotate"; iconName: "annotate"; label: qsTr("Annotate"); menu: annotateMenu; shortcut: "T" }
    }

    Row {
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        Rectangle { width: 1; height: 24; color: Theme.separator; anchors.verticalCenter: parent.verticalCenter }
        Repeater {
            model: [ { l: "single", i: "layout-single", t: qsTr("Single viewport"), s: "Ctrl+1" },
                     { l: "split", i: "layout-split", t: qsTr("Two viewports"), s: "Ctrl+2" },
                     { l: "triple", i: "layout-triple", t: qsTr("Three viewports"), s: "Ctrl+3" },
                     { l: "quad", i: "layout-quad", t: qsTr("Four viewports"), s: "Ctrl+4" } ]
            delegate: FToolButton {
                required property var modelData
                iconName: modelData.i
                iconSize: 22
                implicitWidth: 38
                implicitHeight: 34
                highlight: App.layout === modelData.l
                flat: true
                tip: modelData.t
                shortcutText: modelData.s
                checkable: false
                onClicked: App.layout = modelData.l
                Accessible.role: Accessible.RadioButton
                Accessible.checked: highlight
            }
        }
    }

    FMenu {
        id: selectMenu
        ActionItem { actionId: "tool.select" }
        ActionItem { actionId: "edit.selectAll" }
        ActionItem { actionId: "edit.deselect" }
        ActionItem { actionId: "view.focus" }
        FSeparator {}
        FMenuItem { text: qsTr("Box select: drag in empty space"); enabled: false }
        FMenuItem { text: qsTr("Shift adds · Ctrl toggles · Alt removes"); enabled: false }
    }
    FMenu {
        id: transformMenu
        ActionItem { actionId: "tool.transform" }
        ActionItem { actionId: "tool.grab" }
        ActionItem { actionId: "tool.rotate" }
        FSeparator {}
        FMenuItem { text: qsTr("Lock drag to X"); isChecked: lockAxis === "x"; onTriggered: setLock("x") }
        FMenuItem { text: qsTr("Lock drag to Y"); isChecked: lockAxis === "y"; onTriggered: setLock("y") }
        FMenuItem { text: qsTr("Lock drag to Z"); isChecked: lockAxis === "z"; onTriggered: setLock("z") }
        FMenuItem { text: qsTr("Free (view plane)"); isChecked: lockAxis === ""; onTriggered: setLock("") }
    }
    property string lockAxis: ""
    signal axisLockChanged(string axis)
    function setLock(a) { lockAxis = a; axisLockChanged(a); App.tool = "transform" }
    FMenu {
        id: measureMenu
        FMenuItem { text: qsTr("Auto (2–4 atoms, Enter)"); isChecked: App.measureType === "auto"; onTriggered: App.measureType = "auto" }
        FMenuItem { text: qsTr("Distance"); isChecked: App.measureType === "distance"; onTriggered: App.measureType = "distance" }
        FMenuItem { text: qsTr("Angle"); isChecked: App.measureType === "angle"; onTriggered: App.measureType = "angle" }
        FMenuItem { text: qsTr("Dihedral"); isChecked: App.measureType === "dihedral"; onTriggered: App.measureType = "dihedral" }
        FSeparator {}
        ActionItem { actionId: "struct.measure" }
    }
    FMenu {
        id: sectionMenu
        ActionItem { actionId: "struct.plane111" }
        ActionItem { actionId: "struct.plane100" }
        ActionItem { actionId: "struct.plane110" }
        FSeparator {}
        FMenuItem { text: qsTr("Clip: none"); enabled: App.inspectorKind === "plane"; isChecked: App.inspector.clip === "none"; onTriggered: App.setField("clip", "none", true) }
        FMenuItem { text: qsTr("Clip: positive side"); enabled: App.inspectorKind === "plane"; isChecked: App.inspector.clip === "positive"; onTriggered: App.setField("clip", "positive", true) }
        FMenuItem { text: qsTr("Clip: negative side"); enabled: App.inspectorKind === "plane"; isChecked: App.inspector.clip === "negative"; onTriggered: App.setField("clip", "negative", true) }
    }
    FMenu {
        id: annotateMenu
        ActionItem { actionId: "tool.annotate" }
        ActionItem { actionId: "view.labels" }
    }
}
