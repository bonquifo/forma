import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FTextField {
    id: t
    property string key
    text: App.inspector[key] !== undefined ? String(App.inspector[key]) : ""
    Layout.fillWidth: true
    onEditingFinished: if (text !== String(App.inspector[key] || "")) App.setField(key, text, true)
    onActiveFocusChanged: if (!activeFocus) text = Qt.binding(function () { return App.inspector[t.key] !== undefined ? String(App.inspector[t.key]) : "" })
    Accessible.name: key
}
