import QtQuick
import QtQuick.Controls.Basic
import FormaUI

// Thin-track slider. `moved` previews live; `released` commits (one history entry).
Slider {
    id: sl
    signal released()
    implicitHeight: 22
    live: true
    hoverEnabled: true
    Accessible.role: Accessible.Slider
    onPressedChanged: if (!pressed) released()
    background: Item {
        x: sl.leftPadding
        y: sl.topPadding + sl.availableHeight / 2 - 1
        width: sl.availableWidth
        height: 2
        Rectangle { anchors.fill: parent; radius: 1; color: Theme.separator }
        Rectangle { width: sl.visualPosition * parent.width; height: parent.height; radius: 1; color: Theme.accent }
    }
    handle: Rectangle {
        x: sl.leftPadding + sl.visualPosition * (sl.availableWidth - width)
        y: sl.topPadding + sl.availableHeight / 2 - height / 2
        width: 14; height: 14; radius: 7
        color: sl.pressed ? "#FFFFFF" : "#E6E9EF"
        border.width: sl.visualFocus ? 2 : 0
        border.color: Theme.focus
        Rectangle { anchors.centerIn: parent; width: 18; height: 18; radius: 9; color: "transparent"; border.color: Theme.alpha(Theme.accent, 0.35); visible: sl.hovered || sl.pressed }
    }
}
