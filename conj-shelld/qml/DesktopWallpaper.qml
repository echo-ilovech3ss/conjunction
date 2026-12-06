import QtQuick
import Conjunction.Design

// Procedural light/dark Conjunction desktop wallpaper. Used as the backdrop of the
// composite verification window and as the Wayland background layer surface.
Item {
    id: wallpaper

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Vertical
            GradientStop { position: 0.0; color: Appearance.isDark ? "#0A1A36" : "#4CA5E8" }
            GradientStop { position: 0.45; color: Appearance.isDark ? "#132E52" : "#80C7F2" }
            GradientStop { position: 0.85; color: Appearance.isDark ? "#1F1D48" : "#F3D3B8" }
            GradientStop { position: 1.0; color: Appearance.isDark ? "#0F1224" : "#E59876" }
        }
    }

    // Abstract layered coastal/ridge contours for natural refraction detail
    Canvas {
        anchors.fill: parent
        property bool dark: Appearance.isDark
        onDarkChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);

            ctx.fillStyle = dark ? "rgba(38, 125, 195, 0.28)" : "rgba(255, 255, 255, 0.26)";
            ctx.beginPath();
            ctx.moveTo(0, height * 0.62);
            ctx.bezierCurveTo(width * 0.28, height * 0.44, width * 0.55, height * 0.72, width, height * 0.48);
            ctx.lineTo(width, height);
            ctx.lineTo(0, height);
            ctx.closePath();
            ctx.fill();

            ctx.fillStyle = dark ? "rgba(18, 42, 82, 0.45)" : "rgba(48, 128, 196, 0.22)";
            ctx.beginPath();
            ctx.moveTo(0, height * 0.78);
            ctx.bezierCurveTo(width * 0.35, height * 0.65, width * 0.72, height * 0.86, width, height * 0.68);
            ctx.lineTo(width, height);
            ctx.lineTo(0, height);
            ctx.closePath();
            ctx.fill();
        }
    }
}
