import QtQuick
import QtQuick.Window
import Conjunction.Design

// Conjunction OS Dynamic Wallpaper (Midnight Cosmic Dark / Horizon Light / Custom Photo)
// Supports automatic Dark<->Light crossfade plus live Setup/Settings wallpaper selection.
Item {
    id: wallpaper

    readonly property string wpPref: ShellState.desktopWallpaper || "cosmic-dark"
    readonly property bool isCustomPhoto: wpPref.indexOf("/") !== -1 && wpPref !== "conjunction-dark.svg" && wpPref !== "conjunction-light.svg"
    readonly property bool forceWarmLight: wpPref === "cosmic-light" || wpPref === "warm-dunes"
    readonly property string darkUrl: "file:///usr/share/wallpapers/Conjunction/conjunction-dark.jpg"
    readonly property string lightUrl: "file:///usr/share/wallpapers/Conjunction/conjunction-light.jpg"
    readonly property string customUrl: isCustomPhoto ? (wpPref.startsWith("file://") ? wpPref : ("file://" + wpPref)) : ""

    // Clean cosmic midnight / sky-horizon fallback while images load or in minimal headless containers
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Vertical
            GradientStop { position: 0.00; color: Appearance.isDark ? "#091732" : "#3E9BE3" }
            GradientStop { position: 0.55; color: Appearance.isDark ? "#14325B" : "#87CAF2" }
            GradientStop { position: 1.00; color: Appearance.isDark ? "#0E1122" : "#E59876" }
        }
    }

    // One wallpaper needs tens of megabytes. Load only the one on screen, at the size of the screen;
    // the other is loaded for a crossfade and let go once it has faded out.
    component Picture: Image {
        required property bool wanted
        required property string file
        anchors.fill: parent
        source: file !== "" && width > 0 && height > 0 && (wanted || opacity > 0) ? file : ""
        sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio), Math.ceil(height * Screen.devicePixelRatio))
        fillMode: Image.PreserveAspectCrop
        smooth: true
        cache: false
        asynchronous: false
        opacity: wanted ? 1.0 : 0.0
        Behavior on opacity {
            NumberAnimation { duration: Motion.duration(320); easing.type: Easing.InOutCubic }
        }
    }

    Picture {
        file: wallpaper.lightUrl
        wanted: !wallpaper.isCustomPhoto && (wallpaper.forceWarmLight || !Appearance.isDark)
    }

    Picture {
        file: wallpaper.darkUrl
        wanted: !wallpaper.isCustomPhoto && !wallpaper.forceWarmLight && Appearance.isDark
    }

    Picture {
        file: wallpaper.customUrl
        wanted: wallpaper.isCustomPhoto
    }
}
