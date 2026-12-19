import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FComboBox {
    property string key
    property string choicesKey: key + "Choices"
    choices: App.inspector[choicesKey] || []
    value: App.inspector[key]
    Layout.fillWidth: true
    onPicked: (v) => App.setField(key, v, true)
    Accessible.name: key
}
