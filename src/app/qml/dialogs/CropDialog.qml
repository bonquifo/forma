import QtQuick
import QtQuick.Layouts
import Forma
import FormaUI

FDialog {
    id: d
    title: qsTr("Crop crystal to sphere")
    property real radius: 8
    FRow { label: qsTr("Radius"); FNumberField { Layout.fillWidth: true; decimals: 2; value: d.radius; from: 1; to: 500; unit: "Å"; onCommitted: (v) => d.radius = v } }
    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: 12
           text: qsTr("Keeps atoms within the radius of the supercell centre and converts the result into a finite particle (one undo step).") }
    footer: [
        Item { Layout.fillWidth: true },
        FButton { text: qsTr("Cancel"); onClicked: d.close() },
        FButton { kind: "primary"; text: qsTr("Crop"); onClicked: { d.accept(); App.cropSphere(d.radius) } }
    ]
}
