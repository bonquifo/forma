import QtQuick
import QtQuick.Layouts
import FormaUI

// Inspector section: header (optional icon, title, collapse chevron) above a column of rows.
ColumnLayout {
    id: sec
    property string title
    property string iconName
    property bool collapsible: true
    property bool expanded: true
    property bool large: false
    property bool showRule: true
    property bool ruleBelow: false
    default property alias content: body.data
    spacing: 0
    Layout.fillWidth: true
    Rectangle { visible: sec.showRule; Layout.fillWidth: true; height: 1; color: Theme.separator }
    Item {
        Layout.fillWidth: true
        implicitHeight: sec.large ? 50 : 44
        Row {
            anchors.left: parent.left
            anchors.leftMargin: 18
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            FIcon { visible: sec.iconName !== ""; name: sec.iconName; size: 20; color: Theme.text; anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: sec.title
                color: Theme.text
                font.pixelSize: sec.large ? 16 : 15
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        FIcon {
            visible: sec.collapsible
            name: sec.expanded ? "chevron-up" : "chevron-down"
            size: 16
            color: Theme.textSecondary
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
        }
        MouseArea {
            anchors.fill: parent
            enabled: sec.collapsible
            cursorShape: sec.collapsible ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: sec.expanded = !sec.expanded
        }
        Accessible.role: Accessible.Grouping
        Accessible.name: sec.title + (sec.collapsible ? (sec.expanded ? ", expanded" : ", collapsed") : "")
    }
    Rectangle { visible: sec.ruleBelow; Layout.fillWidth: true; Layout.leftMargin: 18; Layout.rightMargin: 14; Layout.bottomMargin: 10; height: 1; color: Theme.separator }
    ColumnLayout {
        id: body
        visible: sec.expanded
        Layout.fillWidth: true
        Layout.leftMargin: 18
        Layout.rightMargin: 14
        Layout.bottomMargin: 14
        spacing: 9
    }
}
