pragma Singleton
import QtQuick
import Forma

// Lookup of the controller's action registry (id → {text, shortcut, enabled, checked, ...}).
QtObject {
    readonly property var map: {
        var m = {}
        var list = App.actions
        for (var i = 0; i < list.length; ++i) m[list[i].id] = list[i]
        return m
    }
    function get(id) { return map[id] || ({ id: id, text: id, enabled: false }) }
    function pretty(s) { return s ? s.replace("Return", "Enter") : "" }
}
