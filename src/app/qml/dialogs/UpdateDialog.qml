import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Forma
import FormaUI

// Newer FORMA release: check result, download progress, then FORMA restarts into the new version
// (Updater.cpp downloads and verifies; the new FORMA.exe installs itself, UpdateInstall.cpp).
FDialog {
    id: d
    readonly property string st: Updater.state
    readonly property bool working: st === "checking" || st === "downloading" || st === "preparing" || st === "installing"
    readonly property string newVersion: Updater.latestVersion
    signal installRequested()
    title: Updater.updateAvailable ? qsTr("Update to FORMA %1").arg(d.newVersion) : qsTr("Check for updates")
    dialogWidth: 500
    closePolicy: d.working ? Popup.NoAutoClose : Popup.CloseOnEscape

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: d.st === "error" ? Theme.danger : Theme.text
        font.pixelSize: Theme.fontSize
        text: {
            switch (d.st) {
            case "checking": return qsTr("Checking for a newer version of FORMA\u2026")
            case "upToDate": return qsTr("FORMA %1 is the newest version.").arg(Updater.currentVersion)
            case "available": return qsTr("FORMA %1 is available. You have %2.").arg(d.newVersion).arg(Updater.currentVersion)
            case "downloading":
            case "preparing": return Updater.progressText
            case "ready": return qsTr("FORMA %1 is downloaded and verified. FORMA closes, installs it and opens again by itself.").arg(d.newVersion)
            case "installing": return qsTr("FORMA closes now, installs %1 and opens again by itself.").arg(d.newVersion)
            case "error": return Updater.message
            default: return Updater.updateAvailable ? qsTr("FORMA %1 is available.").arg(d.newVersion)
                                                    : qsTr("FORMA can ask its releases page whether a newer version exists.")
            }
        }
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }

    // progress bar: determinate while downloading and unpacking, a sweep while checking or restarting
    Rectangle {
        id: track
        readonly property bool indeterminate: d.st === "checking" || d.st === "installing" || (d.st === "downloading" && Updater.progress <= 0)
        visible: d.working || d.st === "ready"
        Layout.fillWidth: true
        Layout.topMargin: 6
        implicitHeight: 8
        radius: 4
        color: Theme.field
        border.color: Theme.separator
        clip: true
        Accessible.role: Accessible.ProgressBar
        Accessible.name: d.st === "downloading" || d.st === "preparing" ? Updater.progressText : qsTr("Update progress")
        Rectangle {
            visible: !track.indeterminate
            height: parent.height
            radius: parent.radius
            color: Theme.accent
            width: parent.width * Math.max(0, Math.min(1, Updater.progress))
            Behavior on width { NumberAnimation { duration: Theme.animMs } }
        }
        Rectangle {
            id: sweep
            visible: track.indeterminate
            height: parent.height
            radius: parent.radius
            color: Theme.accent
            width: track.width * 0.28
            x: App.reducedMotion ? (track.width - width) / 2 : 0
            NumberAnimation on x {
                running: track.indeterminate && track.visible && !App.reducedMotion
                from: -sweep.width; to: track.width
                duration: 1100
                loops: Animation.Infinite
            }
        }
    }
    Text {
        visible: d.st === "downloading" || d.st === "preparing"
        text: Math.round(Updater.progress * 100) + " %"
        color: Theme.textMuted
        font.pixelSize: 12
        font.features: { "tnum": 1 }
    }
    Text {
        visible: d.st === "ready" && App.statusState === "Working"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.warning
        font.pixelSize: Theme.fontSizeSmall
        text: qsTr("A background job is still running. Restarting stops it.")
    }
    Text {
        visible: Updater.updateAvailable
        Layout.topMargin: 2
        text: "<a href=\"" + Updater.releaseUrl + "\">" + qsTr("What's new in FORMA %1").arg(d.newVersion) + "</a>"
        textFormat: Text.StyledText
        color: Theme.accent
        linkColor: Theme.accent
        font.pixelSize: Theme.fontSizeSmall
        onLinkActivated: (link) => Qt.openUrlExternally(link)
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        Accessible.role: Accessible.Link
        Accessible.name: qsTr("What's new in FORMA %1").arg(d.newVersion)
    }
    Text {
        visible: d.st === "available" || d.st === "downloading" || d.st === "preparing" || d.st === "ready"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textMuted
        font.pixelSize: 12
        text: qsTr("Your settings, recent files and autosaves are kept. If the document has unsaved changes, FORMA asks before it closes, then reopens the saved file.")
    }

    footer: [
        FButton { visible: d.st === "error" && Updater.updateAvailable; text: qsTr("Releases page"); onClicked: Qt.openUrlExternally(Updater.releaseUrl) },
        Item { Layout.fillWidth: true },
        FButton { visible: d.st === "downloading" || d.st === "preparing"; text: qsTr("Cancel"); onClicked: Updater.cancel() },
        FButton { visible: d.st === "downloading" || d.st === "preparing"; text: qsTr("Hide")
                  onClicked: d.close()
                  Accessible.description: qsTr("Keep working while the update downloads; the title bar shows when it is ready") },
        FButton { visible: !d.working; text: d.st === "available" || d.st === "ready" ? qsTr("Later") : qsTr("Close"); onClicked: d.close() },
        FButton { visible: d.st === "error"; text: qsTr("Try again"); onClicked: Updater.updateAvailable ? Updater.download() : Updater.check(true) },
        FButton { visible: d.st === "available"; kind: "primary"; text: qsTr("Update now"); onClicked: Updater.download() },
        FButton { visible: d.st === "ready"; kind: "primary"; text: qsTr("Restart now"); onClicked: d.installRequested() }
    ]
}
