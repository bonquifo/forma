pragma Singleton
import QtQuick
import Forma

// Design tokens (reference: 1586x992 logical px). High-contrast variant follows the system or the View menu.
QtObject {
    readonly property bool hc: App.highContrast
    readonly property color shell: hc ? "#000000" : "#191C21"
    readonly property color dock: hc ? "#000000" : "#1B1E23"
    readonly property color raised: hc ? "#000000" : "#22262D"
    readonly property color field: hc ? "#000000" : "#1E2228"
    readonly property color hover: hc ? "#202020" : "#2A2F37"
    readonly property color pressed: hc ? "#303030" : "#323844"
    readonly property color separator: hc ? "#FFFFFF" : "#393E47"
    readonly property color separatorSoft: hc ? "#BFBFBF" : "#2C3038"
    readonly property color text: hc ? "#FFFFFF" : "#F0F2F5"
    readonly property color textSecondary: hc ? "#FFFFFF" : "#B3BAC6"
    readonly property color textMuted: hc ? "#D8D8D8" : "#868D99"
    readonly property color accent: hc ? "#FFD400" : "#9BADFF"
    readonly property color accentHover: hc ? "#FFE45C" : "#B0BEFF"
    readonly property color accentText: "#121521"
    readonly property color selection: hc ? "#003A8C" : "#404968"
    readonly property color selectionBorder: hc ? "#FFD400" : "transparent"
    readonly property color focus: hc ? "#FFD400" : "#9BADFF"
    readonly property color success: "#46C08A"
    readonly property color warning: "#E3A13B"
    readonly property color danger: "#F0717A"
    readonly property color overlayBg: hc ? "#000000" : "#E6191C21"
    readonly property string fontFamily: "Segoe UI"
    readonly property int fontSize: 14
    readonly property int fontSizeSmall: 13
    readonly property int fontSizeMenu: 15
    readonly property int titleSize: 21
    readonly property int radius: 4
    readonly property int topBarHeight: 45
    readonly property int toolBarHeight: 50
    readonly property int statusHeight: 40
    readonly property int leftDockDefault: 285
    readonly property int rightDockDefault: 318
    readonly property int rowHeight: 35
    readonly property int fieldHeight: 27
    readonly property int animMs: App.reducedMotion ? 0 : 140
    function alpha(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }
}
