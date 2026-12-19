import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Window
import QtCore
import Forma
import FormaUI

ApplicationWindow {
    id: win
    width: 1586
    height: 992
    minimumWidth: 960
    minimumHeight: 600
    visible: true
    color: Theme.shell
    title: (App.dirty ? "\u2022 " : "") + App.documentTitle + " \u2014 FORMA"
    font.family: Theme.fontFamily
    font.pixelSize: Theme.fontSize

    Settings {
        id: layoutSettings
        category: "layout"
        property real leftWidth: Theme.leftDockDefault
        property real rightWidth: Theme.rightDockDefault
    }
    readonly property bool docks: App.docksVisible
    readonly property real leftW: Math.round(Math.min(layoutSettings.leftWidth, Math.max(210, width * 0.2)))
    readonly property real rightW: Math.round(Math.min(layoutSettings.rightWidth, Math.max(250, width * 0.215)))
    readonly property bool textFocus: activeFocusItem !== null && activeFocusItem.hasOwnProperty("cursorPosition")
    readonly property var activeViewport: [pane0, pane1, pane2, pane3][Math.max(0, Math.min(3, App.activePane))].viewport
    property bool forceQuit: false
    property var shortcutDefs: []

    function resetLayout() {
        layoutSettings.leftWidth = Theme.leftDockDefault
        layoutSettings.rightWidth = Theme.rightDockDefault
    }
    // Run fn after the user agrees to drop unsaved changes (Save / Don't save / Cancel).
    function guarded(fn) {
        if (!App.dirty) { fn(); return }
        unsavedDlg.onDone = function (proceed) { if (proceed) fn() }
        unsavedDlg.pendingAfterSave = fn
        unsavedDlg.open()
    }
    // The title bar's update notice: download the new version (the dialog shows the progress), or
    // restart into it when it is ready.
    function startUpdate() {
        if (Updater.state === "ready") { updateDlg.open(); installUpdate(); return }
        if (Updater.state === "available" || (Updater.state === "error" && Updater.updateAvailable)) Updater.download()
        updateDlg.open()
    }
    // Close FORMA (after Save / Don't save / Cancel if needed) and let the new version install itself;
    // it reopens the saved document.
    function installUpdate() {
        guarded(function () {
            if (Updater.installAndRestart(App.filePath)) { win.forceQuit = true; win.close() }
        })
    }
    function saveThen(fn) {
        if (App.filePath !== "") { if (App.save() && fn) fn() }
        else { saveAsDlg.after = fn; saveAsDlg.selectedFile = "file:///" + App.suggestedFileName("forma"); saveAsDlg.open() }
    }

    Component.onCompleted: {
        var l = [], a = App.actions
        for (var i = 0; i < a.length; ++i) if (a[i].shortcut) l.push({ id: a[i].id, seq: a[i].shortcut })
        shortcutDefs = l
        if (App.recoveryItems.length > 0 && !automationMode) recoveryDlg.open()
    }

    onClosing: (close) => {
        if (App.dirty && !forceQuit && !automationMode) {
            close.accepted = false
            unsavedDlg.onDone = function (proceed) { if (proceed) { win.forceQuit = true; win.close() } }
            unsavedDlg.pendingAfterSave = function () { win.forceQuit = true; win.close() }
            unsavedDlg.open()
        }
    }

    // ------------------------------------------------------------------ keyboard shortcuts from the action registry
    Instantiator {
        model: win.shortcutDefs
        delegate: Shortcut {
            required property var modelData
            readonly property bool plainKey: modelData.seq.length === 1 || ["Delete", "Home", "Shift+F", "Shift+G", "F", "F1", "F2"].indexOf(modelData.seq) >= 0
            sequences: [modelData.seq]
            enabled: !(plainKey && (win.textFocus || App.transformMode !== ""))
            autoRepeat: false
            onActivated: App.trigger(modelData.id)
        }
    }

    Shortcut {   // "?" opens shortcut help (F1 is the registered action)
        sequences: ["?", "Shift+?"]
        enabled: !win.textFocus && App.transformMode === ""
        onActivated: shortcutsDlg.open()
    }

    // ------------------------------------------------------------------ controller → UI
    Connections {
        target: App
        function onRequestDialog(name) {
            switch (name) {
            case "new": win.guarded(function () { App.newDocument() }); break
            case "open": win.guarded(function () { openDlg.open() }); break
            case "saveAs": saveAsDlg.after = null; saveAsDlg.selectedFile = "file:///" + App.suggestedFileName("forma"); saveAsDlg.open(); break
            case "import": importDlg.open(); break
            case "smiles": smilesDlg.open(); break
            case "exportImage": exportImageDlg.open(); break
            case "exportStructure": exportStructDlg.selectedFile = "file:///" + App.suggestedFileName("cif"); exportStructDlg.open(); break
            case "exportGlb": exportGlbDlg.selectedFile = "file:///" + App.suggestedFileName("glb"); exportGlbDlg.open(); break
            case "exportCube": exportCubeDlg.selectedFile = "file:///" + App.suggestedFileName("cube"); exportCubeDlg.open(); break
            case "quit": win.close(); break
            case "find": App.docksVisible = true; sceneDock.focusSearch(); break
            case "palette": palette.open(); break
            case "preferences": prefsDlg.open(); break
            case "rename": App.docksVisible = true; sceneDock.beginRename(); break
            case "fullscreen": win.visibility = win.visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen; break
            case "shortcuts": shortcutsDlg.open(); break
            case "guide": textDlg.load("qrc:/docs/USER_GUIDE.md", qsTr("User guide")); break
            case "notices": textDlg.load("qrc:/docs/THIRD_PARTY_NOTICES.md", qsTr("Third-party notices")); break
            case "about": aboutDlg.open(); break
            case "update": updateDlg.open(); break
            case "crop": cropDlg.open(); break
            }
        }
        function onPendingPrompt(message) { pendingDlg.message = message; pendingDlg.open() }
        function onDeleteRequested(info) { deleteDlg.info = info; deleteDlg.open() }
        function onNotify(message, kind) { toasts.show(message, kind) }
        function onImageExported(path, ok, message) { toasts.show(message, ok ? "info" : "error") }
        function onDefaultLayoutRequested() { win.resetLayout() }
        function onTransformChanged() { if (App.transformMode !== "" && win.activeViewport) win.activeViewport.forceActiveFocus() }
    }

    Connections {
        target: Updater
        // Downloaded and verified: restart right away if the user is watching the update dialog
        // (they clicked the notice); otherwise the title bar offers "Restart to update".
        function onReadyToInstall() {
            if (updateDlg.visible && App.statusState !== "Working") win.installUpdate()
            else toasts.show(qsTr("FORMA %1 is ready to install: choose \u201CRestart to update\u201D in the title bar.").arg(Updater.latestVersion), "info")
        }
        function onNotify(message, kind) { toasts.show(message, kind) }
    }

    // ------------------------------------------------------------------ layout
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        TopBar { Layout.fillWidth: true }
        ToolStrip { id: toolStrip; Layout.fillWidth: true; onAxisLockChanged: (a) => win.activeViewport.setAxisLock(a) }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            SceneDock {
                id: sceneDock
                visible: win.docks
                Layout.preferredWidth: win.leftW
                Layout.fillHeight: true
            }
            Rectangle { visible: win.docks; Layout.fillHeight: true; implicitWidth: 1; color: Theme.separator
                DockHandle { anchors.horizontalCenter: parent.horizontalCenter; onDragged: (dx) => layoutSettings.leftWidth = Math.max(210, Math.min(520, win.leftW + dx)); onReset: layoutSettings.leftWidth = Theme.leftDockDefault }
            }
            Rectangle {
                id: area
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.separator
                readonly property string lay: App.layout
                readonly property real hw: Math.floor((width - 1) / 2)
                readonly property real hh: Math.floor((height - 1) / 2)
                ViewportPane {
                    id: pane0
                    paneIndex: 0
                    x: 0; y: 0
                    width: area.lay === "single" || area.lay === "triple" ? area.width : area.hw
                    height: area.lay === "single" || area.lay === "split" ? area.height : area.hh
                    onContextMenu: (x, y) => vpMenu.popup(pane0, x, y)
                }
                ViewportPane {
                    id: pane1
                    paneIndex: 1
                    visible: area.lay !== "single"
                    x: area.lay === "triple" ? 0 : area.hw + 1
                    y: area.lay === "triple" ? area.hh + 1 : 0
                    width: area.lay === "triple" ? area.hw : area.width - area.hw - 1
                    height: area.lay === "split" ? area.height : (area.lay === "triple" ? area.height - area.hh - 1 : area.hh)
                    onContextMenu: (x, y) => vpMenu.popup(pane1, x, y)
                }
                ViewportPane {
                    id: pane2
                    paneIndex: 2
                    visible: area.lay === "triple" || area.lay === "quad"
                    x: area.lay === "triple" ? area.hw + 1 : 0
                    y: area.hh + 1
                    width: area.lay === "triple" ? area.width - area.hw - 1 : area.hw
                    height: area.height - area.hh - 1
                    onContextMenu: (x, y) => vpMenu.popup(pane2, x, y)
                }
                ViewportPane {
                    id: pane3
                    paneIndex: 3
                    visible: area.lay === "quad"
                    x: area.hw + 1
                    y: area.hh + 1
                    width: area.width - area.hw - 1
                    height: area.height - area.hh - 1
                    onContextMenu: (x, y) => vpMenu.popup(pane3, x, y)
                }
                Toast {
                    id: toasts
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 74
                    z: 10
                }
            }
            Rectangle { visible: win.docks; Layout.fillHeight: true; implicitWidth: 1; color: Theme.separator
                DockHandle { anchors.horizontalCenter: parent.horizontalCenter; onDragged: (dx) => layoutSettings.rightWidth = Math.max(250, Math.min(560, win.rightW - dx)); onReset: layoutSettings.rightWidth = Theme.rightDockDefault }
            }
            Inspector {
                visible: win.docks
                Layout.preferredWidth: win.rightW
                Layout.fillHeight: true
            }
        }
        StatusBar { Layout.fillWidth: true; viewport: win.activeViewport }
    }

    // ------------------------------------------------------------------ menus & dialogs
    FMenu {
        id: vpMenu
        ActionItem { actionId: "view.focus" }
        ActionItem { actionId: "view.fit" }
        ActionItem { actionId: "view.home" }
        ActionItem { actionId: "view.projection" }
        FSeparator {}
        ActionItem { actionId: "struct.measure" }
        ActionItem { actionId: "struct.plane111" }
        ActionItem { actionId: "nav.down" }
        ActionItem { actionId: "nav.up" }
        FSeparator {}
        ActionItem { actionId: "edit.selectAll" }
        ActionItem { actionId: "edit.deselect" }
        ActionItem { actionId: "edit.delete" }
        FSeparator {}
        ActionItem { actionId: "view.labels" }
        ActionItem { actionId: "view.grid" }
    }

    PendingDialog { id: pendingDlg }
    DeleteDialog { id: deleteDlg }
    ExportImageDialog { id: exportImageDlg }
    SmilesDialog { id: smilesDlg }
    CropDialog { id: cropDlg }
    CommandPalette { id: palette }
    ShortcutsDialog { id: shortcutsDlg }
    TextViewerDialog { id: textDlg }
    AboutDialog { id: aboutDlg; backend: graphicsBackend }
    UpdateDialog { id: updateDlg; onInstallRequested: win.installUpdate() }
    RecoveryDialog { id: recoveryDlg }
    PreferencesDialog { id: prefsDlg }
    UnsavedDialog {
        id: unsavedDlg
        property var pendingAfterSave: null
        onSaveRequested: win.saveThen(pendingAfterSave)
    }

    FileDialog {
        id: openDlg
        title: qsTr("Open")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("All supported (*.forma *.cif *.xyz *.mol *.sdf *.pdb *.ent *.smi *.cube)"), qsTr("FORMA project (*.forma)"),
                      qsTr("Crystallographic (*.cif)"), qsTr("XYZ (*.xyz)"), qsTr("MDL Molfile / SDF (*.mol *.sdf)"), qsTr("PDB (*.pdb *.ent)"),
                      qsTr("SMILES (*.smi)"), qsTr("Gaussian Cube (*.cube)")]
        onAccepted: App.openFile(selectedFile.toString())
    }
    FileDialog {
        id: saveAsDlg
        property var after: null
        title: qsTr("Save project as")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("FORMA project (*.forma)")]
        defaultSuffix: "forma"
        onAccepted: { if (App.saveAs(selectedFile.toString()) && after) after(); after = null }
    }
    FileDialog {
        id: importDlg
        title: qsTr("Import structure")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Structures (*.cif *.xyz *.mol *.sdf *.pdb *.ent *.smi *.cube)")]
        onAccepted: App.importFile(selectedFile.toString(), App.sceneKind !== "empty")
    }
    FileDialog {
        id: exportStructDlg
        title: qsTr("Export structure")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("CIF (*.cif)"), qsTr("XYZ (*.xyz)"), qsTr("SDF (*.sdf)"), qsTr("MOL (*.mol)"), qsTr("PDB (*.pdb)")]
        onAccepted: App.exportStructure(selectedFile.toString())
    }
    FileDialog {
        id: exportGlbDlg
        title: qsTr("Export 3D model")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("glTF binary (*.glb)")]
        defaultSuffix: "glb"
        onAccepted: App.exportGlbFile(selectedFile.toString())
    }
    FileDialog {
        id: exportCubeDlg
        title: qsTr("Export orbital grid")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Gaussian Cube (*.cube)")]
        defaultSuffix: "cube"
        onAccepted: App.exportCube(selectedFile.toString())
    }
}
