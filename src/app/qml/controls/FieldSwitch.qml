import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FSwitch {
    id: s
    property string key
    checked: !!App.inspector[key]
    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
    onToggled: { App.setField(key, checked, true); checked = Qt.binding(function () { return !!App.inspector[s.key] }) }
    Accessible.name: key
}
