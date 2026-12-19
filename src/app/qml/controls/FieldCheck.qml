import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FCheckBox {
    id: c
    property string key
    checked: !!App.inspector[key]
    onToggled: { App.setField(key, checked, true); checked = Qt.binding(function () { return !!App.inspector[c.key] }) }
    Accessible.name: text
}
