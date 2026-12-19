import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FSection {
    title: qsTr("Sampling"); iconName: "sampling"
    readonly property var d: App.inspector
    FRow { label: qsTr("Samples"); FieldNumber { key: "render.samples"; decimals: 0; spin: true; step: 16; from: 1; to: 65536 } }
    FRow { label: qsTr("Denoise"); Item { Layout.fillWidth: true } FieldSwitch { key: "render.denoise" } }
    FRow { label: qsTr("Adaptive"); Item { Layout.fillWidth: true } FieldSwitch { key: "render.adaptive" } }
}
