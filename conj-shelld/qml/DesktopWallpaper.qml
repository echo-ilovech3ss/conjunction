import QtQuick
import Conjunction.Design

// Conjunction OS Dynamic Wallpaper ("Obsidian Dunes" Dark / "Warm Dunes" Light / Custom Photo)
// Supports automatic Dark<->Light crossfade plus live Setup/Settings wallpaper selection.
Item {
    id: wallpaper

    readonly property string wpPref: ShellState.desktopWallpaper || "obsidian-dunes"
    readonly property bool isCustomPhoto: wpPref.indexOf("/") !== -1 && wpPref !== "conjunction-dark.svg" && wpPref !== "conjunction-light.svg"
    readonly property bool forceWarmLight: wpPref === "warm-dunes"
    readonly property string darkUrl: "file:///usr/share/wallpapers/Conjunction/conjunction-dark.jpg"
    readonly property string lightUrl: "file:///usr/share/wallpapers/Conjunction/conjunction-light.jpg"
    readonly property string customUrl: isCustomPhoto ? (wpPref.startsWith("file://") ? wpPref : ("file://" + wpPref)) : ""

    // Clean obsidian / warm-alabaster fallback while images load or in minimal headless containers
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Vertical
            GradientStop { position: 0.00; color: Appearance.isDark ? "#08080A" : "#F3ECE4" }
            GradientStop { position: 0.55; color: Appearance.isDark ? "#1C1411" : "#E5D5C3" }
            GradientStop { position: 1.00; color: Appearance.isDark ? "#0C0908" : "#C4A080" }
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
