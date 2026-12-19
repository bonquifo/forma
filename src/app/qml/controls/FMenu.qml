import QtQuick
import QtQuick.Controls.Basic
import FormaUI

Menu {
    id: menu
    padding: 4
    implicitWidth: 280
    delegate: FMenuItem {}
    background: Rectangle { implicitWidth: 260; color: Theme.raised; border.color: Theme.separator; radius: Theme.radius }
}
