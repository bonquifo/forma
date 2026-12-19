import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import FormaUI

// Shows a bundled Markdown document (user guide, third-party notices) from the application resources.
FDialog {
    id: d
    property string source
    property string body
    dialogWidth: 820
    function load(url, heading) {
        title = heading
        body = qsTr("Loading…")
        var xhr = new XMLHttpRequest()
        xhr.onreadystatechange = function () {
            if (xhr.readyState === XMLHttpRequest.DONE) d.body = xhr.responseText !== "" ? xhr.responseText : qsTr("Document not found in this build.")
        }
        xhr.open("GET", url)
        xhr.send()
        open()
    }
    ScrollView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(620, (d.parent ? d.parent.height : 800) - 200)
        clip: true
        contentWidth: availableWidth
        TextEdit {
            width: parent.width
            text: d.body
            textFormat: TextEdit.MarkdownText
            readOnly: true
            selectByMouse: true
            wrapMode: TextEdit.WordWrap
            color: Theme.text
            selectionColor: Theme.selection
            font.pixelSize: Theme.fontSizeSmall
            onLinkActivated: (link) => Qt.openUrlExternally(link)
        }
    }
    footer: [ Item { Layout.fillWidth: true }, FButton { kind: "primary"; text: qsTr("Close"); onClicked: d.close() } ]
}
