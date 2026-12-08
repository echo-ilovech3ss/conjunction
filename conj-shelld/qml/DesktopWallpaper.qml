import QtQuick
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

    Image {
        id: lightImg
        anchors.fill: parent
        source: wallpaper.lightUrl
        fillMode: Image.PreserveAspectCrop
        smooth: true
        mipmap: true
        asynchronous: false
        visible: !wallpaper.isCustomPhoto
        opacity: (wallpaper.forceWarmLight || !Appearance.isDark) ? 1.0 : 0.0
        Behavior on opacity {
            NumberAnimation { duration: Motion.duration(320); easing.type: Easing.InOutCubic }
        }
    }

    Image {
        id: darkImg
        anchors.fill: parent
        source: wallpaper.darkUrl
        fillMode: Image.PreserveAspectCrop
        smooth: true
        mipmap: true
        asynchronous: false
        visible: !wallpaper.isCustomPhoto && !wallpaper.forceWarmLight
        opacity: (!wallpaper.forceWarmLight && Appearance.isDark) ? 1.0 : 0.0
        Behavior on opacity {
            NumberAnimation { duration: Motion.duration(320); easing.type: Easing.InOutCubic }
        }
    }

    Image {
        id: customImg
        anchors.fill: parent
        source: wallpaper.customUrl
        fillMode: Image.PreserveAspectCrop
        smooth: true
        mipmap: true
        asynchronous: false
        visible: wallpaper.isCustomPhoto && status === Image.Ready
    }
}
