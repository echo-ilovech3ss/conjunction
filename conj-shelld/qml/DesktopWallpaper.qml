import QtQuick
import Conjunction.Design

// Conjunction OS Dynamic Wallpaper ("Obsidian Dunes" Dark / "Warm Dunes" Light)
// High-resolution photographic desert sculpture (zero blue cast) with smooth Dark<->Light crossfade.
Item {
    id: wallpaper

    readonly property string darkUrl: "file:///usr/share/wallpapers/Conjunction/conjunction-dark.jpg"
    readonly property string lightUrl: "file:///usr/share/wallpapers/Conjunction/conjunction-light.jpg"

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
        opacity: Appearance.isDark ? 0.0 : 1.0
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
        opacity: Appearance.isDark ? 1.0 : 0.0
        Behavior on opacity {
            NumberAnimation { duration: Motion.duration(320); easing.type: Easing.InOutCubic }
        }
    }
}
