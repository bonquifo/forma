import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FDialog {
    id: d
    title: qsTr("Preferences")
    dialogWidth: 560
    signal restoreLayout()
    FRow { label: qsTr("Reduce motion"); labelWidth: 200; Item { Layout.fillWidth: true } FSwitch { checked: App.reducedMotion; onToggled: App.reducedMotion = checked } }
    FRow { label: qsTr("High contrast"); labelWidth: 200; Item { Layout.fillWidth: true } FSwitch { checked: App.highContrast; onToggled: App.highContrast = checked } }
    FRow { label: qsTr("Show side panels"); labelWidth: 200; Item { Layout.fillWidth: true } FSwitch { checked: App.docksVisible; onToggled: App.docksVisible = checked } }
    FRow {
        label: qsTr("Viewport background"); labelWidth: 200
        FComboBox {
            Layout.fillWidth: true
            choices: [ { value: "graphite", text: qsTr("Graphite studio") }, { value: "silver", text: qsTr("Silver studio") }, { value: "midnight", text: qsTr("Midnight") } ]
            value: App.background
            onPicked: (v) => App.setBackground(v)
        }
    }
    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
           text: qsTr("Reduce motion and high contrast follow the Windows accessibility settings at first launch. Autosave runs every minute while there are unsaved changes.") }

    // ---------------------------------------------------------------- updates
    readonly property string updateStatus: {
        switch (Updater.state) {
        case "checking": return qsTr("Checking\u2026")
        case "upToDate": return qsTr("FORMA %1 is up to date").arg(Updater.currentVersion)
        case "available": case "downloading": case "preparing": case "ready": case "installing":
            return qsTr("FORMA %1 is available").arg(Updater.latestVersion)
        case "error": return qsTr("The last check failed")
        default: return Updater.lastChecked !== "" ? qsTr("Last checked %1").arg(Qt.formatDateTime(new Date(Updater.lastChecked), "d MMM yyyy, hh:mm"))
                                                   : qsTr("Not checked yet")
        }
    }
    Rectangle { visible: Updater.configured; Layout.fillWidth: true; Layout.topMargin: 6; implicitHeight: 1; color: Theme.separator }
    Text { visible: Updater.configured; text: qsTr("Updates"); color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
    FRow {
        visible: Updater.configured
        label: qsTr("Check for updates automatically"); labelWidth: 260; Item { Layout.fillWidth: true }
        FSwitch { checked: Updater.autoCheck; onToggled: Updater.autoCheck = checked; Accessible.name: qsTr("Check for updates automatically") }
    }
    FRow {
        visible: Updater.configured
        label: d.updateStatus; labelWidth: 330; secondary: true
        Item { Layout.fillWidth: true }
        FButton {
            text: qsTr("Check now")
            enabled: ["checking", "downloading", "preparing", "installing"].indexOf(Updater.state) < 0
            onClicked: { d.close(); App.trigger("help.updates") }
        }
    }
    Text {
        visible: Updater.configured
        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
        text: qsTr("FORMA asks its releases page on github.com for the newest version when it starts and every 12 hours. The request sends nothing about you or your work.")
    }

    // ---------------------------------------------------------------- graphics
    readonly property var g: App.graphics
    Rectangle { Layout.fillWidth: true; Layout.topMargin: 6; implicitHeight: 1; color: Theme.separator }
    Text { text: qsTr("Graphics"); color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
    FInfoRow {
        label: qsTr("GPU"); labelWidth: 200
        value: d.g.gpuName + (d.g.integrated ? " \u00B7 " + qsTr("integrated")
                                             : (d.g.memoryGB > 0 ? " \u00B7 " + d.g.memoryGB.toFixed(0) + " GB" : ""))
    }
    FInfoRow {
        visible: d.g.integrated; label: qsTr("Memory"); labelWidth: 200
        value: qsTr("Shared with the system, up to %1 GB for FORMA").arg(d.g.memoryBudgetGB.toFixed(0))
    }
    FInfoRow {
        visible: d.g.nvidia && d.g.cudaCores > 0; label: qsTr("Architecture"); labelWidth: 200
        value: qsTr("%1 \u00B7 %2 CUDA cores \u00B7 driver %3").arg(d.g.architecture).arg(d.g.cudaCores).arg(d.g.driver)
    }
    FInfoRow { visible: !d.g.nvidia && d.g.driver !== ""; label: qsTr("Driver"); labelWidth: 200; value: d.g.driver }
    FInfoRow { label: qsTr("Renderer"); labelWidth: 200; value: d.g.backend ? qsTr("%1 on %2").arg(d.g.backend).arg(d.g.renderDevice) : graphicsBackend }
    FRow {
        visible: d.g.adapterChoices.length > 2   // more than one hardware GPU
        label: qsTr("Graphics processor"); labelWidth: 200
        FComboBox {
            Layout.fillWidth: true
            choices: d.g.adapterChoices
            value: App.graphicsAdapter
            onPicked: (v) => App.graphicsAdapter = v
            Accessible.name: qsTr("Graphics processor")
        }
    }
    Text {
        readonly property bool commandLine: d.g.adapterSource === "command line"
        visible: d.g.restartNeeded || !d.g.onChosenAdapter || (commandLine && d.g.adapterChoices.length > 2)
        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.warning; font.pixelSize: 12
        text: !d.g.onChosenAdapter
              ? qsTr("%1 renders on the GPU that drives the display (%2), not on %3. Choose Vulkan or Direct3D to use %3.")
                    .arg(d.g.backend).arg(d.g.gpuName).arg(d.g.chosenAdapter)
              : d.g.restartNeeded ? qsTr("The graphics processor changes the next time FORMA starts.")
              : qsTr("This session renders on %1, chosen with --gpu or FORMA_GPU. The setting above applies when FORMA starts without them.")
                    .arg(d.g.chosenAdapter)
    }
    FRow {
        label: qsTr("Quality"); labelWidth: 200
        FComboBox {
            Layout.fillWidth: true
            choices: [ { value: "auto", text: qsTr("Automatic (%1)").arg(d.g.autoTierLabel) }, { value: "ultra", text: qsTr("Ultra") },
                       { value: "high", text: qsTr("High") }, { value: "medium", text: qsTr("Medium") }, { value: "low", text: qsTr("Low") },
                       { value: "minimal", text: qsTr("Minimal") } ]
            value: d.g.sessionOverride ? d.g.tier : App.qualityMode
            onPicked: (v) => App.qualityMode = v
        }
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
        text: qsTr("%1: %2, %3\u00B2 shadow map, %4 SSAO samples, %5 refinement frames, orbital grids up to %6\u00B3 (%7\u00B3 in stills).")
                  .arg(d.g.tierLabel).arg(d.g.msaa > 1 ? qsTr("%1\u00D7 MSAA").arg(d.g.msaa) : qsTr("no MSAA while moving"))
                  .arg(d.g.shadowMap).arg(d.g.ssaoSamples).arg(d.g.accumFrames).arg(d.g.maxOrbitalGrid).arg(d.g.stillOrbitalGrid)
              + " " + (d.g.measured ? d.g.reason + "."
                                    : d.g.tuned ? qsTr("Automatic choice from %1.").arg(d.g.reason) : d.g.reason + ".")
    }
    FRow {
        visible: d.g.canMeasure
        label: d.g.calibrating ? qsTr("Measuring the GPU\u2026") : (d.g.measured ? qsTr("Measured %1").arg(Qt.formatDateTime(new Date(d.g.measuredAt), "d MMM yyyy")) : qsTr("Not measured yet"))
        labelWidth: 260
        Item { Layout.fillWidth: true }
        FButton {
            text: qsTr("Measure again"); enabled: !d.g.calibrating
            onClicked: App.measureGpu()
            Accessible.description: qsTr("Renders FORMA's reference frames on this GPU to choose the automatic quality")
        }
    }
    FRow {
        label: qsTr("Dynamic resolution while navigating"); labelWidth: 260; Item { Layout.fillWidth: true }
        FSwitch { checked: App.dynamicResolution; onToggled: App.dynamicResolution = checked; Accessible.name: qsTr("Dynamic resolution while navigating") }
    }
    FRow {
        label: qsTr("Path trace on the GPU (CUDA)"); labelWidth: 260; Item { Layout.fillWidth: true }
        FSwitch {
            enabled: d.g.cudaAvailable; checked: App.pathTraceGpu && d.g.cudaAvailable
            onToggled: App.pathTraceGpu = checked
            Accessible.name: qsTr("Path trace on the GPU")
        }
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
        text: (d.g.cudaAvailable ? qsTr("CUDA %1 on %2; path-traced views use up to %3 bounces. Otherwise all CPU cores are used.")
                                       .arg(d.g.cudaRuntime).arg(d.g.cudaDevice).arg(d.g.ptBounces)
                                 : qsTr("Path tracing runs on the CPU: %1").arg(d.g.cudaReason))
              + " " + qsTr("Dynamic resolution lowers the render scale (down to %1 %) only while the camera moves and the GPU misses %2.")
                          .arg(Math.round(d.g.minRenderScale * 100))
                          .arg(d.g.maxTargetHz <= 60 ? qsTr("60 frames per second") : qsTr("the display's frame rate"))
    }
    footer: [
        FButton { text: qsTr("Restore default layout"); onClicked: App.restoreDefaultLayout() },
        Item { Layout.fillWidth: true },
        FButton { kind: "primary"; text: qsTr("Close"); onClicked: d.close() }
    ]
}
