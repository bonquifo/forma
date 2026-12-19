import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import Forma
import FormaUI

// PNG export: viewport, standard presets up to 8K or a custom size within this machine's limits,
// transparency, overlays, raster or path-traced renderer.
FDialog {
    id: d
    title: qsTr("Export image")
    dialogWidth: 500
    property string mode: "viewport"
    property bool transparent: false
    property bool overlays: true
    property string renderer: "raster"
    property int samples: 256
    property int customW: 2400
    property int customH: 1500
    readonly property var g: App.graphics
    readonly property int maxSide: renderer === "pathtraced" ? g.maxPathTracedExport : g.maxExport
    readonly property real maxMP: renderer === "pathtraced" ? g.maxPathTracedExportMP : g.maxExportMP
    readonly property var presets: [ { value: "viewport", text: qsTr("Viewport (device pixels)") },
                                     { value: "1080p", text: "Full HD (1920 \u00D7 1080)", w: 1920, h: 1080 },
                                     { value: "1440p", text: "QHD (2560 \u00D7 1440)", w: 2560, h: 1440 },
                                     { value: "4k", text: "4K UHD (3840 \u00D7 2160)", w: 3840, h: 2160 },
                                     { value: "5k", text: "5K (5120 \u00D7 2880)", w: 5120, h: 2880 },
                                     { value: "8k", text: "8K UHD (7680 \u00D7 4320)", w: 7680, h: 4320 },
                                     { value: "custom", text: qsTr("Custom") } ]
    function fits(w, h) { return w <= maxSide && h <= maxSide && w * h <= maxMP * 1e6 }
    readonly property bool sizeFits: {
        if (mode === "custom") return fits(customW, customH)
        for (const p of presets) if (p.value === mode && p.w !== undefined) return fits(p.w, p.h)
        return true
    }
    FRow {
        label: qsTr("Size"); labelWidth: 120
        FComboBox {
            Layout.fillWidth: true
            choices: d.presets.filter(p => p.w === undefined || d.fits(p.w, p.h))
            value: d.mode
            onPicked: (v) => d.mode = v
        }
    }
    FRow {
        visible: d.mode === "custom"; label: qsTr("Width × height"); labelWidth: 120
        FNumberField { Layout.fillWidth: true; decimals: 0; value: d.customW; from: 16; to: d.maxSide; unit: "px"; onCommitted: (v) => d.customW = v }
        FNumberField { Layout.fillWidth: true; decimals: 0; value: d.customH; from: 16; to: d.maxSide; unit: "px"; onCommitted: (v) => d.customH = v }
    }
    FRow {
        label: qsTr("Renderer"); labelWidth: 120
        FComboBox {
            Layout.fillWidth: true
            choices: [ { value: "raster", text: qsTr("Raster (GPU, fast)") }, { value: "pathtraced", text: qsTr("Path traced (%1, high quality)").arg(App.pathTraceDevice) } ]
            value: d.renderer
            onPicked: (v) => d.renderer = v
        }
    }
    FRow {
        visible: d.renderer === "pathtraced"; label: qsTr("Samples / pixel"); labelWidth: 120
        FNumberField { Layout.fillWidth: true; decimals: 0; spin: true; step: 64; value: d.samples; from: 1; to: 16384; onCommitted: (v) => d.samples = v }
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12
        color: d.sizeFits ? Theme.textMuted : Theme.danger
        text: (d.sizeFits ? "" : qsTr("This size exceeds the limit. "))
              + qsTr("Largest export on this computer: %1 px per side and %2 megapixels (%3).")
                    .arg(d.maxSide).arg(Math.floor(d.maxMP)).arg(d.renderer === "pathtraced" ? App.pathTraceDevice : d.g.renderDevice)
              + (d.renderer !== "pathtraced" && d.g.exportLimitedBySpeed
                 ? " " + qsTr("Larger raster images would keep this GPU busy too long per pass; the path tracer renders them.") : "")
    }
    FCheckBox { text: qsTr("Transparent background"); checked: d.transparent; onToggled: d.transparent = checked }
    FCheckBox { text: qsTr("Include labels and overlays"); checked: d.overlays; onToggled: d.overlays = checked }
    Text {
        visible: d.renderer === "pathtraced"
        Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
        text: qsTr("Path-traced stills run as a cancellable background job; progress appears in the status bar.")
    }
    footer: [
        Item { Layout.fillWidth: true },
        FButton { text: qsTr("Cancel"); onClicked: d.close() },
        FButton { kind: "primary"; text: qsTr("Export…"); enabled: d.sizeFits; onClicked: { d.accept(); fileDlg.selectedFile = "file:///" + App.suggestedFileName("png"); fileDlg.open() } }
    ]
    FileDialog {
        id: fileDlg
        title: qsTr("Export image")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("PNG image (*.png)")]
        defaultSuffix: "png"
        onAccepted: App.exportImage(selectedFile.toString(), d.mode, d.customW, d.customH, d.transparent, d.overlays, d.renderer, d.samples)
    }
}
