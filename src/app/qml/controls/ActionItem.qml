import QtQuick
import Forma
import FormaUI

FMenuItem {
    property string actionId
    property string overrideText
    readonly property var a: Actions.get(actionId)
    text: overrideText || a.text
    enabled: a.enabled !== false
    isChecked: !!a.checked
    shortcutText: Actions.pretty(a.shortcut || "")
    onTriggered: App.trigger(actionId)
}
