import QtQuick
import Conjunction.Design

// Full-colour application icon, in the spirit of macOS 27's brighter layered icons.
// Uses the icon theme's own art when it has some (MacTahoe by default); otherwise
// draws a bright gradient squircle with a white glyph and a glass sheen. The dock
// used to draw monochrome glyphs on grey tiles, which blended into the dock itself.
Item {
    id: root

    property string appId: ""
    property string iconName: ""
    // Glyph for the drawn fallback (Conjunction.Design Icon name).
    property string glyph: builtin ? builtin.glyph : (iconName !== "" ? iconName : "applications")
    // Drawn-fallback colours; Conjunction's own apps have fixed ones, others derive
    // a hue from the app id.
    property color topColor: builtin ? builtin.top : Qt.hsla(hue, 0.78, 0.62, 1.0)
    property color bottomColor: builtin ? builtin.bottom : Qt.hsla((hue + 0.04) % 1.0, 0.82, 0.44, 1.0)

    readonly property var builtin: ({
        "org.conjunction.files": { "top": "#7FD0FF", "bottom": "#1468F0", "glyph": "folder" },
        "org.kde.plasma-systemmonitor": { "top": "#56E08D", "bottom": "#1B9E56", "glyph": "activity" }
    })[appId]

    // Dark symbolic theme icons (e.g. System Monitor) disappear into the Dark Glass Dock;
    // render them inside a luminous macOS 27 layered squircle plate.
    readonly property bool needsPlate: appId === "org.kde.plasma-systemmonitor"
        || iconName === "utilities-system-monitor"
        || iconName === "ksysguardd"

    readonly property real hue: {
        var h = 0;
        for (var i = 0; i < appId.length; ++i) h = (h * 31 + appId.charCodeAt(i)) % 360;
        return h / 360.0;
    }
    readonly property string themeIcon: needsPlate ? "" : ShellState.appIconName(appId, iconName)

    implicitWidth: 54
    implicitHeight: 54

    Image {
        anchors.fill: parent
        visible: root.themeIcon !== ""
        source: root.themeIcon === "" ? ""
            : (root.themeIcon.charAt(0) === "/" ? "file://" + root.themeIcon
                                                 : "image://icon/" + encodeURIComponent(root.themeIcon))
        // Rendered at 2x so it stays crisp under dock magnification.
        sourceSize: Qt.size(Math.ceil(width * 2), Math.ceil(height * 2))
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
        asynchronous: true
    }

    Item {
        id: drawn
        visible: root.themeIcon === ""
        anchors.fill: parent
        // Theme icons carry ~8% transparent margin; match it so both kinds line up.
        anchors.margins: width * 0.08

        Rectangle {
            id: plate
            anchors.fill: parent
            radius: width * 0.225
            gradient: Gradient {
                GradientStop { position: 0.0; color: root.topColor }
                GradientStop { position: 1.0; color: root.bottomColor }
            }
        }
        // Glass sheen on the upper half and a bright rim, the layered look.
        Rectangle {
            anchors.fill: parent
            radius: plate.radius
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.38) }
                GradientStop { position: 0.48; color: Qt.rgba(1, 1, 1, 0.06) }
                GradientStop { position: 0.5; color: Qt.rgba(1, 1, 1, 0.0) }
            }
            border.width: Math.max(0.75, width * 0.012)
            border.color: Qt.rgba(1, 1, 1, 0.30)
        }
        Icon {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 0.5
            name: root.glyph
            size: Math.round(parent.width * 0.56)
            color: "#FFFFFF"
        }
    }
}
