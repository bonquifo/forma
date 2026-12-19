import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtCore
import Forma
import FormaUI

// Left dock: Scene / Assets tabs, search, hierarchy with connectors and eye toggles, saved views.
Rectangle {
    id: dock
    color: Theme.dock
    property int tab: 0
    property alias searchField: search
    readonly property int viewsDefault: 430
    // the scene tree keeps at least 220 px, and at least 45 % of the dock on short windows
    readonly property real viewsMax: height - Math.max(220, height * 0.45)
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Scene panel")
    Settings { id: dockSettings; category: "dock"; property real viewsHeight: 430 }

    function focusSearch() { tab = 0; search.forceActiveFocus(); search.selectAll() }
    function beginRename() { if (tree.currentIndex >= 0) tree.renaming = tree.currentIndex }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        // tabs
        Item {
            Layout.fillWidth: true
            implicitHeight: 48
            Row {
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.bottom: parent.bottom
                spacing: 26
                Repeater {
                    model: [qsTr("Scene"), qsTr("Assets")]
                    delegate: Item {
                        required property string modelData
                        required property int index
                        width: tl.implicitWidth
                        height: 37
                        Text { id: tl; text: modelData; color: dock.tab === index ? Theme.text : Theme.textSecondary; font.pixelSize: Theme.fontSizeMenu; font.weight: dock.tab === index ? Font.Medium : Font.Normal }
                        Rectangle { visible: dock.tab === index; anchors.bottom: parent.bottom; width: parent.width; height: 2; radius: 1; color: Theme.accent }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: dock.tab = index }
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData
                        Accessible.selected: dock.tab === index
                    }
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separator }
        }

        // ---------------------------------------------------------------- Scene tab
        ColumnLayout {
            visible: dock.tab === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            FTextField {
                id: search
                Layout.fillWidth: true
                Layout.margins: 14
                Layout.bottomMargin: 8
                implicitHeight: 32
                leftPadding: 34
                rightPadding: 54
                placeholderText: qsTr("Search scene")
                onTextChanged: App.setTreeFilter(text)
                Keys.onEscapePressed: { text = ""; tree.forceActiveFocus() }
                Keys.onDownPressed: { tree.forceActiveFocus(); if (tree.currentIndex < 0) tree.currentIndex = 0 }
                Accessible.name: qsTr("Search scene objects")
                FIcon { name: "search"; size: 16; color: Theme.textSecondary; x: 11; anchors.verticalCenter: parent.verticalCenter }
                Rectangle {
                    visible: search.text === ""
                    anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                    width: hint.implicitWidth + 10; height: 19; radius: 3
                    color: "transparent"; border.color: Theme.separator
                    Text { id: hint; anchors.centerIn: parent; text: "Ctrl F"; color: Theme.textMuted; font.pixelSize: 11 }
                }
                FToolButton {
                    visible: search.text !== ""
                    anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                    iconName: "close"; iconSize: 12; implicitWidth: 22; implicitHeight: 22; tip: qsTr("Clear search")
                    onClicked: search.text = ""
                }
            }

            ListView {
                id: tree
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80
                clip: true
                model: App.tree
                boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true
                keyNavigationEnabled: true
                highlightFollowsCurrentItem: false
                currentIndex: -1
                property int renaming: -1
                Accessible.role: Accessible.Tree
                Accessible.name: qsTr("Scene hierarchy")
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Keys.onRightPressed: { var it = itemAtIndex(currentIndex); if (it && it.hasChildren && !it.expanded) App.toggleExpanded(currentIndex) }
                Keys.onLeftPressed: { var it = itemAtIndex(currentIndex); if (it && it.hasChildren && it.expanded) App.toggleExpanded(currentIndex) }
                Keys.onSpacePressed: (e) => App.selectRow(currentIndex, e.modifiers)
                Keys.onReturnPressed: (e) => App.selectRow(currentIndex, e.modifiers)
                Keys.onPressed: (e) => {
                    if (e.key === Qt.Key_F2) { renaming = currentIndex; e.accepted = true }
                    else if (e.key === Qt.Key_H && e.modifiers === Qt.NoModifier) { App.toggleVisible(currentIndex); e.accepted = true }
                }
                delegate: Item {
                    id: rowItem
                    required property int index
                    required property string name
                    required property int depth
                    required property string icon
                    required property bool hasChildren
                    required property bool expanded
                    required property bool objectVisible
                    required property bool effectiveVisible
                    required property bool selected
                    required property string virtualKind
                    required property string detail
                    required property bool match
                    required property bool lastChild
                    required property var guides
                    width: ListView.view.width
                    height: Theme.rowHeight
                    readonly property int indent: 22
                    readonly property int baseX: 16
                    Accessible.role: Accessible.TreeItem
                    Accessible.name: name + (objectVisible ? "" : qsTr(", hidden")) + (selected ? qsTr(", selected") : "")
                    Accessible.selected: selected
                    Accessible.expanded: expanded
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        radius: Theme.radius
                        color: rowItem.selected ? Theme.selection : (rowMouse.containsMouse ? Theme.alpha(Theme.hover, 0.7) : "transparent")
                        border.width: (tree.activeFocus && tree.currentIndex === rowItem.index) || (rowItem.selected && Theme.hc) ? 1 : 0
                        border.color: Theme.focus
                    }
                    // non-colour selection cue
                    Rectangle { visible: rowItem.selected; x: 6; width: 3; height: parent.height - 12; y: 6; radius: 1.5; color: Theme.accent }
                    // connector lines
                    Repeater {
                        model: rowItem.guides
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            visible: modelData
                            x: rowItem.baseX + index * rowItem.indent + 7
                            width: 1; height: rowItem.height
                            color: Theme.separator
                        }
                    }
                    Rectangle {   // vertical part of own elbow
                        visible: rowItem.depth > 0
                        x: rowItem.baseX + (rowItem.depth - 1) * rowItem.indent + 7
                        width: 1
                        height: rowItem.lastChild ? rowItem.height / 2 : rowItem.height
                        color: Theme.separator
                    }
                    Rectangle {   // horizontal part
                        visible: rowItem.depth > 0
                        x: rowItem.baseX + (rowItem.depth - 1) * rowItem.indent + 7
                        y: rowItem.height / 2
                        width: rowItem.hasChildren ? 6 : 15
                        height: 1
                        color: Theme.separator
                    }
                    Rectangle {   // line down from an expanded parent to its first child
                        visible: rowItem.hasChildren && rowItem.expanded
                        x: rowItem.baseX + rowItem.depth * rowItem.indent + 7
                        y: rowItem.height / 2 + 7
                        width: 1
                        height: rowItem.height / 2 - 7
                        color: Theme.separator
                    }
                    Row {
                        x: rowItem.baseX + rowItem.depth * rowItem.indent
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7
                        Item {
                            width: 15; height: 15
                            anchors.verticalCenter: parent.verticalCenter
                            FIcon { visible: rowItem.hasChildren; anchors.centerIn: parent; name: rowItem.expanded ? "chevron-down" : "chevron-right"; size: 14; color: Theme.textSecondary }
                            MouseArea { anchors.fill: parent; anchors.margins: -5; enabled: rowItem.hasChildren; onClicked: App.toggleExpanded(rowItem.index) }
                        }
                        FIcon {
                            name: rowItem.icon
                            size: 18
                            color: rowItem.effectiveVisible ? Theme.text : Theme.textMuted
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Text {
                            visible: tree.renaming !== rowItem.index
                            text: rowItem.name
                            color: rowItem.effectiveVisible ? Theme.text : Theme.textMuted
                            font.pixelSize: Theme.fontSize
                            font.weight: rowItem.match ? Font.DemiBold : Font.Normal
                            width: Math.max(40, rowItem.width - x - rowItem.baseX - rowItem.depth * rowItem.indent - 56)
                            elide: Text.ElideRight
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        FTextField {
                            visible: tree.renaming === rowItem.index
                            width: Math.max(60, rowItem.width - rowItem.baseX - rowItem.depth * rowItem.indent - 96)
                            implicitHeight: 25
                            text: rowItem.name
                            onVisibleChanged: if (visible) { forceActiveFocus(); selectAll() }
                            onAccepted: { App.renameRow(rowItem.index, text); tree.renaming = -1; tree.forceActiveFocus() }
                            Keys.onEscapePressed: { tree.renaming = -1; tree.forceActiveFocus() }
                            onActiveFocusChanged: if (!activeFocus && tree.renaming === rowItem.index) tree.renaming = -1
                            Accessible.name: qsTr("Rename %1").arg(rowItem.name)
                        }
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        anchors.rightMargin: 40
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: (m) => {
                            tree.currentIndex = rowItem.index
                            tree.forceActiveFocus()
                            App.selectRow(rowItem.index, m.modifiers)
                            if (m.button === Qt.RightButton) rowMenu.popup()
                        }
                        onDoubleClicked: (m) => { if (rowItem.virtualKind === "") { if (m.modifiers & Qt.ControlModifier) tree.renaming = rowItem.index; else App.trigger("view.focus") } }
                    }
                    FToolButton {
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        implicitWidth: 28; implicitHeight: 26
                        iconName: rowItem.objectVisible ? "eye" : "eye-off"
                        iconSize: 17
                        iconColor: rowItem.objectVisible ? Theme.textSecondary : Theme.textMuted
                        opacity: rowItem.objectVisible || rowMouse.containsMouse || hovered ? 1 : 0.85
                        tip: rowItem.objectVisible ? qsTr("Hide") : qsTr("Show")
                        onClicked: App.toggleVisible(rowItem.index)
                        Accessible.name: (rowItem.objectVisible ? qsTr("Hide ") : qsTr("Show ")) + rowItem.name
                    }
                }
                FMenu {
                    id: rowMenu
                    ActionItem { actionId: "view.focus" }
                    ActionItem { actionId: "edit.rename"; onTriggered: tree.renaming = tree.currentIndex }
                    FMenuItem { text: qsTr("Hide / show"); onTriggered: App.toggleVisible(tree.currentIndex) }
                    FSeparator {}
                    ActionItem { actionId: "nav.down" }
                    ActionItem { actionId: "struct.measure" }
                    FSeparator {}
                    ActionItem { actionId: "edit.delete" }
                }
                Text {
                    visible: tree.count === 0
                    anchors.centerIn: parent
                    text: search.text !== "" ? qsTr("No objects match \u201C%1\u201D").arg(search.text) : qsTr("Empty scene")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSizeSmall
                }
            }

            // movable divider
            Item {
                id: divider
                Layout.fillWidth: true
                implicitHeight: 9
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 1; color: dividerMouse.containsMouse || dividerMouse.pressed ? Theme.accent : Theme.separator }
                MouseArea {
                    id: dividerMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.SizeVerCursor
                    property real startY: 0
                    property real startH: 0
                    onPressed: (m) => { startY = mapToItem(dock, m.x, m.y).y; startH = viewsPanel.height }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        var y = mapToItem(dock, m.x, m.y).y
                        dockSettings.viewsHeight = Math.max(120, Math.min(dock.viewsMax, startH - (y - startY)))
                    }
                    onDoubleClicked: dockSettings.viewsHeight = dock.viewsDefault
                }
                Accessible.role: Accessible.Separator
                Accessible.name: qsTr("Resize saved views")
            }

            // saved views
            ColumnLayout {
                id: viewsPanel
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(120, Math.min(dockSettings.viewsHeight, dock.viewsMax))
                Layout.maximumHeight: Layout.preferredHeight
                Layout.fillHeight: false
                spacing: 0
                Item {
                    Layout.fillWidth: true
                    implicitHeight: 40
                    Text { anchors.left: parent.left; anchors.leftMargin: 20; anchors.verticalCenter: parent.verticalCenter
                           text: qsTr("Saved views"); color: Theme.text; font.pixelSize: Theme.fontSizeMenu; font.weight: Font.Medium }
                    FToolButton {
                        anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        iconName: "plus"; iconSize: 18; implicitWidth: 30; implicitHeight: 28
                        tip: qsTr("Save current view")
                        onClicked: App.addView()
                    }
                }
                ListView {
                    id: viewsList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: App.views
                    spacing: 8
                    boundsBehavior: Flickable.StopAtBounds
                    activeFocusOnTab: true
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Saved views")
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    Keys.onReturnPressed: App.applyView(currentIndex)
                    Keys.onSpacePressed: App.applyView(currentIndex)
                    delegate: Item {
                        id: vrow
                        required property int index
                        required property string name
                        required property string subtitle
                        required property string thumb
                        required property bool active
                        width: ListView.view.width
                        height: 108
                        property bool renaming: false
                        Accessible.role: Accessible.ListItem
                        Accessible.name: name + ", " + subtitle
                        Accessible.selected: active
                        Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: 8; anchors.rightMargin: 8
                            radius: Theme.radius
                            color: vrow.active ? Theme.alpha(Theme.selection, 0.55) : (vMouse.containsMouse ? Theme.alpha(Theme.hover, 0.6) : "transparent")
                            border.width: viewsList.activeFocus && viewsList.currentIndex === vrow.index ? 1 : 0
                            border.color: Theme.focus
                        }
                        Rectangle {
                            id: thumbFrame
                            x: 16; y: 5
                            width: 144; height: 98
                            radius: 3
                            color: "#2A2E35"
                            border.color: vrow.active ? Theme.accent : Theme.separator
                            border.width: 1
                            clip: true
                            Image {
                                anchors.fill: parent
                                anchors.margins: 1
                                source: vrow.thumb
                                fillMode: Image.PreserveAspectCrop
                                cache: false
                                asynchronous: true
                                smooth: true
                            }
                        }
                        Column {
                            anchors.left: thumbFrame.right
                            anchors.leftMargin: 14
                            anchors.right: moreBtn.left
                            anchors.verticalCenter: thumbFrame.verticalCenter
                            spacing: 4
                            Text { visible: !vrow.renaming; text: vrow.name; color: Theme.text; font.pixelSize: Theme.fontSize; elide: Text.ElideRight; width: parent.width }
                            FTextField {
                                visible: vrow.renaming
                                width: parent.width
                                implicitHeight: 25
                                text: vrow.name
                                onVisibleChanged: if (visible) { forceActiveFocus(); selectAll() }
                                onAccepted: { App.renameView(vrow.index, text); vrow.renaming = false }
                                Keys.onEscapePressed: vrow.renaming = false
                                onActiveFocusChanged: if (!activeFocus) vrow.renaming = false
                            }
                            Text { text: vrow.subtitle; color: Theme.textSecondary; font.pixelSize: 12; elide: Text.ElideRight; width: parent.width }
                        }
                        MouseArea {
                            id: vMouse
                            anchors.fill: parent
                            anchors.rightMargin: 44
                            hoverEnabled: true
                            onClicked: { viewsList.currentIndex = vrow.index; App.applyView(vrow.index) }
                            onDoubleClicked: vrow.renaming = true
                        }
                        FToolButton {
                            id: moreBtn
                            anchors.right: parent.right
                            anchors.rightMargin: 14
                            anchors.verticalCenter: thumbFrame.verticalCenter
                            iconName: "more"; iconSize: 18; implicitWidth: 28; implicitHeight: 28
                            tip: qsTr("View options")
                            onClicked: viewMenu.popup(moreBtn, 0, moreBtn.height)
                            Accessible.name: qsTr("Options for view %1").arg(vrow.name)
                        }
                        FMenu {
                            id: viewMenu
                            FMenuItem { text: qsTr("Go to view"); onTriggered: App.applyView(vrow.index) }
                            FMenuItem { text: qsTr("Update from current camera"); onTriggered: App.updateView(vrow.index) }
                            FMenuItem { text: qsTr("Rename"); onTriggered: vrow.renaming = true }
                            FMenuItem { text: qsTr("Duplicate"); onTriggered: App.duplicateView(vrow.index) }
                            FSeparator {}
                            FMenuItem { text: qsTr("Move up"); enabled: vrow.index > 0; onTriggered: App.moveView(vrow.index, -1) }
                            FMenuItem { text: qsTr("Move down"); enabled: vrow.index < viewsList.count - 1; onTriggered: App.moveView(vrow.index, 1) }
                            FSeparator {}
                            FMenuItem { text: qsTr("Delete"); onTriggered: App.deleteView(vrow.index) }
                        }
                    }
                    Text {
                        visible: viewsList.count === 0
                        anchors.centerIn: parent
                        width: parent.width - 40
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: qsTr("No saved views. Use + to save the current camera, visibility and section state.")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSizeSmall
                    }
                }
            }
        }

        // ---------------------------------------------------------------- Assets tab
        ListView {
            visible: dock.tab === 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: App.samples
            spacing: 2
            header: Column {
                width: ListView.view.width
                spacing: 8
                topPadding: 14
                bottomPadding: 8
                Text { x: 20; text: qsTr("Built-in samples"); color: Theme.text; font.pixelSize: Theme.fontSizeMenu; font.weight: Font.Medium }
                Text { x: 20; width: parent.width - 40; wrapMode: Text.WordWrap; color: Theme.textSecondary; font.pixelSize: 12
                       text: qsTr("Bundled structures generated from validated data. Opening one replaces the current document (you will be asked to save changes).") }
            }
            footer: Column {
                width: ListView.view.width
                spacing: 8
                topPadding: 14
                FButton { x: 20; width: parent.width - 40; text: qsTr("Import structure file…"); onClicked: App.trigger("file.import") }
                FButton { x: 20; width: parent.width - 40; text: qsTr("New molecule from SMILES…"); onClicked: App.trigger("file.smiles") }
            }
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width - 12
                x: 6
                height: 58
                radius: Theme.radius
                color: am.containsMouse ? Theme.hover : "transparent"
                Row {
                    anchors.left: parent.left; anchors.leftMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12
                    FIcon { name: modelData.key.indexOf("orbital") === 0 ? "orbital" : modelData.key === "nucleus" ? "nucleus" : modelData.key === "crambin" ? "protein" : (modelData.category === "Crystals" || modelData.key === "silicon") ? "lattice" : "molecule"; size: 22; color: Theme.text; anchors.verticalCenter: parent.verticalCenter }
                    Column {
                        spacing: 2
                        Text { text: modelData.title; color: Theme.text; font.pixelSize: Theme.fontSize }
                        Text { text: modelData.subtitle || ""; color: Theme.textSecondary; font.pixelSize: 12 }
                    }
                }
                MouseArea { id: am; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { var k = modelData.key; ApplicationWindow.window.guarded(function () { App.openSample(k) }) } }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Open sample %1").arg(modelData.title)
            }
        }
    }
}
