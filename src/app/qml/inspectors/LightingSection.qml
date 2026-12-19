import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FSection {
    title: qsTr("Lighting"); iconName: "sun"
    readonly property var d: App.inspector
    FRow { label: qsTr("Model"); FieldCombo { key: "render.lighting" } }
    FRow { label: qsTr("Environment"); FieldCombo { key: "render.environment" } }
    FRow { label: qsTr("Intensity"); FSliderField { key: "render.intensity"; value: d["render.intensity"] || 0; from: 0; to: 3; decimals: 2; fieldWidth: 76 } }
    FRow { label: qsTr("Softness"); FSliderField { key: "render.softness"; value: d["render.softness"] || 0; from: 0; to: 1; decimals: 2; fieldWidth: 76 } }
    FRow { label: qsTr("Background"); FieldCombo { key: "render.background" } }
    Text {
        visible: d["render.lighting"] === "pathtraced"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textMuted
        font.pixelSize: 12
        text: qsTr("Path traced: Monte Carlo on %1 (GGX + Lambert, soft area lights, %2 bounces) shown when the camera is still; raster preview while moving.")
                  .arg(App.pathTraceDevice).arg(App.graphics.ptBounces)
    }
}
