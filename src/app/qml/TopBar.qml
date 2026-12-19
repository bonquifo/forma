import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Forma
import FormaUI

// Charcoal title bar: F mark + wordmark, File/Edit/View menus, centred document title, undo/redo, Export.
Rectangle {
    id: bar
    signal openDialog(string name)
    color: Theme.shell
    implicitHeight: Theme.topBarHeight
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separatorSoft }

    Row {
        id: brand
        anchors.left: parent.left
        anchors.leftMargin: 22
        anchors.verticalCenter: parent.verticalCenter
        spacing: 18
        FIcon { name: "f-mark"; size: 22; color: Theme.text; anchors.verticalCenter: parent.verticalCenter }
        Text {
            text: "FORMA"
            color: Theme.text
            font.pixelSize: 15
            font.weight: Font.Medium
            font.letterSpacing: 5.6
            anchors.verticalCenter: parent.verticalCenter
            Accessible.ignored: true
        }
    }
    Rectangle { x: brand.x + brand.width + 26; width: 1; height: 22; anchors.verticalCenter: parent.verticalCenter; color: Theme.separator; visible: false }

    Row {
        id: menus
        anchors.left: brand.right
        anchors.leftMargin: 38
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4
        Repeater {
            model: [ { t: qsTr("File"), m: fileMenu }, { t: qsTr("Edit"), m: editMenu }, { t: qsTr("View"), m: viewMenu } ]
            delegate: AbstractButton {
                id: mb
                required property var modelData
                implicitWidth: lbl.implicitWidth + 24
                implicitHeight: 32
                hoverEnabled: true
                Accessible.role: Accessible.MenuItem
                Accessible.name: modelData.t
                contentItem: Text { id: lbl; text: mb.modelData.t; color: Theme.text; font.pixelSize: Theme.fontSizeMenu; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Rectangle { radius: Theme.radius; color: mb.down || mb.modelData.m.visible ? Theme.pressed : (mb.hovered ? Theme.hover : "transparent")
                                        border.width: mb.visualFocus ? 1.5 : 0; border.color: Theme.focus }
                onClicked: mb.modelData.m.popup(mb, 0, mb.height + 4)
            }
        }
    }

    // centred title (or scale breadcrumb when drilled down)
    Row {
        anchors.centerIn: parent
        spacing: 8
        Repeater {
            model: App.breadcrumb.length > 1 ? App.breadcrumb : []
            delegate: Row {
                required property var modelData
                required property int index
                spacing: 8
                Text {
                    text: modelData.label
                    color: index === App.breadcrumb.length - 1 ? Theme.text : Theme.textSecondary
                    font.pixelSize: Theme.fontSizeMenu
                    font.underline: crumbMouse.containsMouse && index < App.breadcrumb.length - 1
                    MouseArea { id: crumbMouse; anchors.fill: parent; hoverEnabled: true; enabled: index < App.breadcrumb.length - 1
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: App.navigateBreadcrumb(index) }
                    Accessible.role: Accessible.Link
                    Accessible.name: modelData.label
                }
                FIcon { visible: index < App.breadcrumb.length - 1; name: "chevron-right"; size: 14; color: Theme.textMuted; anchors.verticalCenter: parent.verticalCenter }
            }
        }
        Text {
            visible: App.breadcrumb.length <= 1
            text: App.documentTitle
            color: Theme.text
            font.pixelSize: Theme.fontSizeMenu
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Document: %1%2").arg(App.documentTitle).arg(App.dirty ? qsTr(", unsaved changes") : "")
            FToolTip { visible: titleMouse.containsMouse && App.filePath !== ""; text: App.filePath }
            MouseArea { id: titleMouse; anchors.fill: parent; hoverEnabled: true }
        }
        Rectangle {
            visible: App.dirty
            width: 7; height: 7; radius: 3.5
            color: Theme.accent
            anchors.verticalCenter: parent.verticalCenter
            Accessible.ignored: true
        }
    }

    Row {
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        // "New update available! x.y.z": one click downloads, installs and restarts (Main.qml startUpdate)
        AbstractButton {
            id: updateBtn
            readonly property string st: Updater.state
            visible: Updater.updateAvailable
            anchors.verticalCenter: parent.verticalCenter
            implicitHeight: 30
            implicitWidth: updRow.implicitWidth + 22
            hoverEnabled: true
            text: {
                var v = Updater.latestVersion
                if (st === "downloading" || st === "preparing") return qsTr("Updating to %1\u2026 %2 %").arg(v).arg(Math.round(Updater.progress * 100))
                if (st === "ready") return qsTr("Restart to update to %1").arg(v)
                if (st === "installing") return qsTr("Restarting\u2026")
                return bar.width < 1280 ? qsTr("Update to %1").arg(v) : qsTr("New update available! %1").arg(v)
            }
            Accessible.role: Accessible.Button
            Accessible.name: text
            contentItem: Item {
                implicitWidth: updRow.implicitWidth
                implicitHeight: updRow.implicitHeight
                Row {
                    id: updRow
                    anchors.centerIn: parent
                    spacing: 7
                    FIcon { name: "update"; size: 16; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        text: updateBtn.text
                        color: Theme.accent
                        font.pixelSize: Theme.fontSize
                        font.weight: Font.Medium
                        font.features: { "tnum": 1 }
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
            background: Rectangle {
                radius: Theme.radius
                color: updateBtn.down ? Theme.alpha(Theme.accent, 0.30) : (updateBtn.hovered ? Theme.alpha(Theme.accent, 0.22) : Theme.alpha(Theme.accent, 0.13))
                border.width: updateBtn.visualFocus ? 1.5 : 1
                border.color: updateBtn.visualFocus ? Theme.focus : Theme.alpha(Theme.accent, 0.5)
            }
            FToolTip {
                visible: updateBtn.hovered
                text: updateBtn.st === "ready" ? qsTr("Close FORMA %1, install %2 and open it again").arg(Updater.currentVersion).arg(Updater.latestVersion)
                                               : qsTr("You have FORMA %1. Download %2, install it and restart.").arg(Updater.currentVersion).arg(Updater.latestVersion)
            }
            onClicked: ApplicationWindow.window.startUpdate()
        }
        Item { visible: updateBtn.visible; width: 6; height: 1 }
        FToolButton {
            iconName: "undo"; iconSize: 20; implicitWidth: 36
            enabled: App.canUndo; tip: App.canUndo ? qsTr("Undo %1").arg(App.undoText) : qsTr("Nothing to undo"); shortcutText: "Ctrl+Z"
            onClicked: App.undo()
        }
        FToolButton {
            iconName: "redo"; iconSize: 20; implicitWidth: 36
            enabled: App.canRedo; tip: App.canRedo ? qsTr("Redo %1").arg(App.redoText) : qsTr("Nothing to redo"); shortcutText: "Ctrl+Y"
            onClicked: App.redo()
        }
        Item { width: 10; height: 1 }
        FButton {
            id: exportBtn
            kind: "primary"
            text: qsTr("Export")
            implicitWidth: 72
            implicitHeight: 30
            font.pixelSize: Theme.fontSizeMenu
            onClicked: exportMenu.popup(exportBtn, exportBtn.width - exportMenu.width, exportBtn.height + 4)
        }
    }

    FMenu {
        id: exportMenu
        ActionItem { actionId: "file.exportImage" }
        ActionItem { actionId: "file.exportGlb" }
        ActionItem { actionId: "file.exportStructure" }
        ActionItem { actionId: "file.exportCube" }
    }
    FMenu {
        id: fileMenu
        ActionItem { actionId: "file.new" }
        ActionItem { actionId: "file.open" }
        FMenu {
            id: recentMenu
            title: qsTr("Open recent")
            enabled: App.recentFiles.length > 0
            Instantiator {
                model: App.recentFiles
                delegate: FMenuItem { required property string modelData; text: modelData; onTriggered: { var f = modelData; ApplicationWindow.window.guarded(function () { App.openFile(f) }) } }
                onObjectAdded: (i, o) => recentMenu.insertItem(i, o)
                onObjectRemoved: (i, o) => recentMenu.removeItem(o)
            }
        }
        FMenu {
            id: sampleMenu
            title: qsTr("Open sample")
            Instantiator {
                model: App.samples
                delegate: FMenuItem { required property var modelData; text: modelData.title; onTriggered: { var k = modelData.key; ApplicationWindow.window.guarded(function () { App.openSample(k) }) } }
                onObjectAdded: (i, o) => sampleMenu.insertItem(i, o)
                onObjectRemoved: (i, o) => sampleMenu.removeItem(o)
            }
        }
        FSeparator {}
        ActionItem { actionId: "file.save" }
        ActionItem { actionId: "file.saveAs" }
        FSeparator {}
        ActionItem { actionId: "file.import" }
        ActionItem { actionId: "file.smiles" }
        FSeparator {}
        ActionItem { actionId: "file.exportImage" }
        ActionItem { actionId: "file.exportGlb" }
        ActionItem { actionId: "file.exportStructure" }
        ActionItem { actionId: "file.exportCube" }
        FSeparator {}
        ActionItem { actionId: "file.quit" }
    }
    FMenu {
        id: editMenu
        ActionItem { actionId: "edit.undo"; overrideText: App.canUndo ? qsTr("Undo %1").arg(App.undoText) : qsTr("Undo") }
        ActionItem { actionId: "edit.redo"; overrideText: App.canRedo ? qsTr("Redo %1").arg(App.redoText) : qsTr("Redo") }
        FSeparator {}
        ActionItem { actionId: "edit.apply" }
        ActionItem { actionId: "edit.revert" }
        FSeparator {}
        ActionItem { actionId: "edit.delete" }
        ActionItem { actionId: "edit.rename" }
        ActionItem { actionId: "edit.selectAll" }
        ActionItem { actionId: "edit.deselect" }
        FSeparator {}
        FMenu {
            title: qsTr("Structure")
            ActionItem { actionId: "struct.measure" }
            ActionItem { actionId: "struct.plane111" }
            ActionItem { actionId: "struct.plane100" }
            ActionItem { actionId: "struct.plane110" }
            FSeparator {}
            ActionItem { actionId: "struct.addH" }
            ActionItem { actionId: "struct.removeH" }
            ActionItem { actionId: "struct.relax" }
            ActionItem { actionId: "struct.relaxUff" }
            ActionItem { actionId: "struct.validate" }
            FSeparator {}
            ActionItem { actionId: "struct.crop" }
            ActionItem { actionId: "struct.surface" }
        }
        FMenu {
            title: qsTr("Revisions")
            ActionItem { actionId: "struct.revision" }
            ActionItem { actionId: "struct.compareGhost" }
            ActionItem { actionId: "struct.compareSide" }
            ActionItem { actionId: "struct.compareOff" }
        }
        FMenu {
            title: qsTr("Navigate scale")
            ActionItem { actionId: "nav.down" }
            ActionItem { actionId: "nav.up" }
        }
        FSeparator {}
        ActionItem { actionId: "edit.palette" }
        ActionItem { actionId: "edit.preferences" }
    }
    FMenu {
        id: viewMenu
        ActionItem { actionId: "view.fit" }
        ActionItem { actionId: "view.home" }
        ActionItem { actionId: "view.focus" }
        ActionItem { actionId: "view.projection" }
        FMenu {
            title: qsTr("Standard views")
            ActionItem { actionId: "view.front" }
            ActionItem { actionId: "view.right" }
            ActionItem { actionId: "view.top" }
            ActionItem { actionId: "view.iso" }
        }
        FSeparator {}
        ActionItem { actionId: "view.single" }
        ActionItem { actionId: "view.split" }
        ActionItem { actionId: "view.triple" }
        ActionItem { actionId: "view.quad" }
        FSeparator {}
        FMenu {
            title: qsTr("Background")
            ActionItem { actionId: "view.bgGraphite" }
            ActionItem { actionId: "view.bgSilver" }
            ActionItem { actionId: "view.bgMidnight" }
        }
        ActionItem { actionId: "view.grid" }
        ActionItem { actionId: "view.labels" }
        ActionItem { actionId: "view.pathTraced" }
        FSeparator {}
        ActionItem { actionId: "view.docks" }
        ActionItem { actionId: "view.fullscreen" }
        ActionItem { actionId: "view.restoreLayout" }
        FMenu {
            title: qsTr("Accessibility")
            ActionItem { actionId: "view.reducedMotion" }
            ActionItem { actionId: "view.highContrast" }
        }
        FSeparator {}
        FMenu {
            title: qsTr("Help")
            ActionItem { actionId: "help.shortcuts" }
            ActionItem { actionId: "help.guide" }
            ActionItem { actionId: "help.notices" }
            ActionItem { actionId: "help.updates" }
            ActionItem { actionId: "help.about" }
        }
    }
}
