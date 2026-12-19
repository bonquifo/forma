import QtQuick
import QtQuick.Controls.Basic
import FormaUI

// Dropdown over [{value, text}] (or a plain string list). Optional colour swatch for hex values.
ComboBox {
    id: cb
    property var choices: []
    property var value
    property bool swatch: false
    signal picked(var value)
    implicitHeight: Theme.fieldHeight
    font.pixelSize: Theme.fontSize
    hoverEnabled: true
    textRole: "text"
    valueRole: "value"
    model: (choices || []).map(function (c) { return (typeof c === "string") ? { value: c, text: c } : c })
    currentIndex: {
        var m = model
        for (var i = 0; i < m.length; ++i) if (String(m[i].value) === String(value)) return i
        return -1
    }
    displayText: currentIndex >= 0 ? model[currentIndex].text : String(value === undefined ? "" : value)
    onActivated: (i) => picked(model[i].value)
    Accessible.role: Accessible.ComboBox
    leftPadding: swatch ? 34 : 10
    delegate: ItemDelegate {
        required property var modelData
        required property int index
        width: cb.popup.width - 2
        height: 30
        highlighted: cb.highlightedIndex === index
        contentItem: Row {
            spacing: 9
            Rectangle { visible: cb.swatch; width: 14; height: 14; radius: 2; color: modelData.value; anchors.verticalCenter: parent.verticalCenter }
            Text { text: modelData.text; color: Theme.text; font: cb.font; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight }
        }
        background: Rectangle { color: highlighted ? Theme.selection : "transparent"; radius: 3 }
    }
    indicator: FIcon { name: "chevron-down"; size: 14; color: Theme.textSecondary; x: cb.width - width - 9; y: (cb.height - height) / 2 }
    contentItem: Text {
        text: cb.displayText
        font: cb.font
        color: cb.enabled ? Theme.text : Theme.textMuted
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        rightPadding: 24
    }
    background: Rectangle {
        radius: Theme.radius - 1
        color: cb.down ? Theme.pressed : Theme.field
        border.width: 1
        border.color: cb.visualFocus || cb.popup.visible ? Theme.focus : (cb.hovered ? Qt.lighter(Theme.separator, 1.25) : Theme.separator)
        Rectangle {
            visible: cb.swatch
            x: 10; anchors.verticalCenter: parent.verticalCenter
            width: 15; height: 15; radius: 2
            color: cb.value !== undefined ? cb.value : "transparent"
        }
    }
    popup: Popup {
        y: cb.height + 2
        width: Math.max(cb.width, 160)
        implicitHeight: Math.min(contentItem.implicitHeight + 2, 340)
        padding: 1
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: cb.popup.visible ? cb.delegateModel : null
            currentIndex: cb.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle { color: Theme.raised; border.color: Theme.separator; radius: Theme.radius }
    }
}
