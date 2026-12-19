import QtQuick
import QtQuick.Controls.Basic
import FormaUI

// Compact numeric editor: commits on Enter / focus loss, Up/Down (Shift ×10) step, optional spin arrows.
FTextField {
    id: nf
    property real value: 0
    property int decimals: 3
    property real from: -1e12
    property real to: 1e12
    property real step: Math.pow(10, -decimals)
    property bool spin: false
    property string suffix: ""
    property bool integer: decimals === 0
    signal committed(real value)
    horizontalAlignment: spin ? TextInput.AlignLeft : TextInput.AlignRight
    rightPadding: (unit !== "" ? 34 : 9) + (spin ? 18 : 0)
    function format(v) { return (integer ? Math.round(v).toString() : Number(v).toFixed(decimals)) + suffix }
    text: format(value)
    onValueChanged: if (!activeFocus) text = format(value)
    onDecimalsChanged: if (!activeFocus) text = format(value)
    onActiveFocusChanged: { if (activeFocus) selectAll(); else text = format(value) }
    validator: RegularExpressionValidator { regularExpression: /^[-+]?[0-9]*[.,]?[0-9]*([eE][-+]?[0-9]+)?\s*[°]?$/ }
    function commitText() {
        var t = text.replace(",", ".").replace("°", "").trim()
        var v = parseFloat(t)
        if (isNaN(v)) { text = format(value); return }
        v = Math.min(to, Math.max(from, v))
        committed(v)
        text = format(v)
    }
    onAccepted: { if (!readOnly) commitText(); }
    onEditingFinished: { if (!readOnly && text !== format(value)) commitText() }
    Keys.onUpPressed: (e) => { if (readOnly) return; committed(Math.min(to, value + step * (e.modifiers & Qt.ShiftModifier ? 10 : 1))); e.accepted = true }
    Keys.onDownPressed: (e) => { if (readOnly) return; committed(Math.max(from, value - step * (e.modifiers & Qt.ShiftModifier ? 10 : 1))); e.accepted = true }
    Keys.onEscapePressed: (e) => { text = format(value); focus = false; e.accepted = true }
    Column {
        visible: nf.spin
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        spacing: -4
        Repeater {
            model: [1, -1]
            delegate: Item {
                width: 14; height: 12
                FIcon { anchors.centerIn: parent; name: modelData > 0 ? "chevron-up" : "chevron-down"; size: 12; color: Theme.textSecondary }
                MouseArea {
                    anchors.fill: parent
                    onClicked: nf.committed(Math.min(nf.to, Math.max(nf.from, nf.value + modelData * nf.step)))
                    onPressAndHold: repeatTimer.start()
                    onReleased: repeatTimer.stop()
                    Timer { id: repeatTimer; interval: 70; repeat: true; onTriggered: nf.committed(Math.min(nf.to, Math.max(nf.from, nf.value + modelData * nf.step))) }
                }
            }
        }
    }
}
