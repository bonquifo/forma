import QtQuick
import QtQuick.Layouts
import FormaUI

// Slider + numeric field pair. Dragging previews (commit=false); release / Enter commits.
RowLayout {
    id: sf
    property string key
    property real value: 0
    property real from: 0
    property real to: 1
    property int decimals: 2
    property string unit
    property int fieldWidth: 64
    property bool logarithmic: false
    Layout.fillWidth: true
    spacing: 12
    function toSlider(v) { return logarithmic ? Math.log(Math.max(v, 1e-9)) : v }
    function fromSlider(s) { return logarithmic ? Math.exp(s) : s }
    FSlider {
        id: slider
        Layout.fillWidth: true
        from: sf.toSlider(sf.from)
        to: sf.toSlider(sf.to)
        value: sf.toSlider(sf.value)
        stepSize: 0
        onMoved: App.setField(sf.key, sf.fromSlider(value), false)
        onReleased: App.commitField()
        Accessible.name: sf.key
    }
    FNumberField {
        Layout.preferredWidth: sf.fieldWidth
        value: sf.value
        decimals: sf.decimals
        unit: sf.unit
        from: Math.min(sf.from, sf.to)
        to: Math.max(sf.from, sf.to)
        onCommitted: (v) => App.setField(sf.key, v, true)
    }
}
