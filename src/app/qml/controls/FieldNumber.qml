import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

// Numeric inspector field bound to App.inspector[key]; commits through App.setField.
FNumberField {
    property string key
    property bool commit: true
    value: App.inspector[key] !== undefined ? Number(App.inspector[key]) : 0
    Layout.fillWidth: true
    onCommitted: (v) => App.setField(key, v, commit)
    Accessible.name: key
}
