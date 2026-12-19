import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Forma
import FormaUI

// Ctrl+K: fuzzy search over every registered command; Enter runs it.
Popup {
    id: pal
    modal: true
    focus: true
    width: Math.min(620, parent.width - 80)
    x: (parent.width - width) / 2
    y: 90
    padding: 0
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.35) }
    background: Rectangle { color: Theme.raised; radius: 6; border.color: Theme.separator }
    property var results: []
    function score(text, q) {
        text = text.toLowerCase(); q = q.toLowerCase()
        if (q === "") return 1
        var i = text.indexOf(q)
        if (i >= 0) return 100 - i
        var t = 0, s = 0
        for (var k = 0; k < q.length; ++k) {
            var j = text.indexOf(q[k], t)
            if (j < 0) return 0
            s += (j === t) ? 3 : 1
            t = j + 1
        }
        return s
    }
    function refresh() {
        var list = App.actions, out = []
        for (var i = 0; i < list.length; ++i) {
            var a = list[i]
            if (a.id === "edit.redo2" || a.id === "edit.palette") continue
            var sc = score(a.category + " " + a.text, input.text)
            if (sc > 0) out.push({ a: a, s: sc })
        }
        out.sort(function (x, y) { return y.s - x.s })
        results = out.map(function (r) { return r.a })
        view.currentIndex = results.length ? 0 : -1
    }
    function run(i) { if (i < 0 || i >= results.length) return; var id = results[i].id; if (!results[i].enabled) return; close(); App.trigger(id) }
    onOpened: { input.text = ""; refresh(); input.forceActiveFocus() }
    contentItem: ColumnLayout {
        spacing: 0
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Command palette")
        FTextField {
            id: input
            Layout.fillWidth: true
            Layout.margins: 12
            implicitHeight: 38
            font.pixelSize: 15
            leftPadding: 36
            placeholderText: qsTr("Type a command…")
            onTextChanged: pal.refresh()
            Keys.onDownPressed: view.currentIndex = Math.min(view.count - 1, view.currentIndex + 1)
            Keys.onUpPressed: view.currentIndex = Math.max(0, view.currentIndex - 1)
            onAccepted: pal.run(view.currentIndex)
            FIcon { name: "command"; size: 17; color: Theme.textSecondary; x: 11; anchors.verticalCenter: parent.verticalCenter }
            Accessible.name: qsTr("Command search")
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.separator }
        ListView {
            id: view
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 380)
            Layout.margins: 6
            clip: true
            model: pal.results
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 36
                radius: 4
                color: ListView.isCurrentItem ? Theme.selection : (m.containsMouse ? Theme.hover : "transparent")
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10
                    Text { text: modelData.category; color: Theme.textMuted; font.pixelSize: 12; Layout.preferredWidth: 70 }
                    Text { text: modelData.text; color: modelData.enabled ? Theme.text : Theme.textMuted; font.pixelSize: Theme.fontSize; Layout.fillWidth: true; elide: Text.ElideRight }
                    Text { visible: modelData.checkable; text: modelData.checked ? qsTr("On") : qsTr("Off"); color: Theme.textSecondary; font.pixelSize: 12 }
                    Text { text: Actions.pretty(modelData.shortcut); color: Theme.textSecondary; font.pixelSize: 12 }
                }
                MouseArea { id: m; anchors.fill: parent; hoverEnabled: true; onClicked: pal.run(index) }
            }
        }
        Text {
            visible: pal.results.length === 0
            text: qsTr("No matching commands")
            color: Theme.textMuted
            Layout.margins: 16
            font.pixelSize: Theme.fontSizeSmall
        }
    }
}
