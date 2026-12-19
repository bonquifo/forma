import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Nothing selected: scene-wide render and view settings.
ColumnLayout {
    spacing: 0
    readonly property var d: App.inspector
    FSection {
        title: qsTr("Scene"); iconName: "layers"; large: true; showRule: false
        Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textSecondary; font.pixelSize: Theme.fontSizeSmall
               text: qsTr("Select an object in the scene tree or the viewport to edit it. Drag in empty space to box-select atoms.") }
        FRow { label: qsTr("Ground grid"); Item { Layout.fillWidth: true } FieldSwitch { key: "render.showGrid" } }
        FRow { label: qsTr("Ground shadow"); Item { Layout.fillWidth: true } FieldSwitch { key: "render.groundShadow" } }
        FRow { label: qsTr("Labels"); Item { Layout.fillWidth: true } FieldSwitch { key: "render.showLabels" } }
        FRow { label: qsTr("Ambient occlusion"); FSliderField { key: "render.aoStrength"; value: d["render.aoStrength"] || 0; from: 0; to: 2; decimals: 2 } }
        FRow { label: qsTr("Exposure"); FSliderField { key: "render.exposure"; value: d["render.exposure"] || 1; from: 0.1; to: 4; decimals: 2 } }
    }
    LightingSection {}
    SamplingSection {}
}
