import QtQuick
import Conjunction.Design

// Rich macOS 27-inspired clean-room procedural Light/Dark wallpaper ("Coastal Twilight" / "Golden Horizon").
// Layered atmospheric blooms, mountain/bay depth silhouettes, and fine luminous horizon bands
// give KWin Liquid Glass and QML Clear Glass genuine color refraction detail.
Item {
    id: wallpaper

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Vertical
            GradientStop { position: 0.00; color: Appearance.isDark ? "#081229" : "#2D7FD3" }
            GradientStop { position: 0.34; color: Appearance.isDark ? "#10284D" : "#5AAEE8" }
            GradientStop { position: 0.68; color: Appearance.isDark ? "#232559" : "#F0C89F" }
            GradientStop { position: 0.88; color: Appearance.isDark ? "#331D47" : "#F19E72" }
            GradientStop { position: 1.00; color: Appearance.isDark ? "#0C1020" : "#C96A5B" }
        }
    }

    Canvas {
        anchors.fill: parent
        property bool dark: Appearance.isDark
        onDarkChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d");
            var w = width, h = height;
            if (w <= 0 || h <= 0) return;
            ctx.clearRect(0, 0, w, h);

            // 1. Primary atmospheric solar/aurora bloom (creates warm/cool refraction across TopBar & Center)
            var g1 = ctx.createRadialGradient(w * 0.72, h * 0.26, w * 0.02, w * 0.72, h * 0.26, w * 0.58);
            if (dark) {
                g1.addColorStop(0.0, "rgba(72, 184, 255, 0.36)");
                g1.addColorStop(0.45, "rgba(116, 86, 232, 0.20)");
                g1.addColorStop(1.0, "rgba(12, 18, 42, 0.0)");
            } else {
                g1.addColorStop(0.0, "rgba(255, 245, 214, 0.62)");
                g1.addColorStop(0.45, "rgba(255, 198, 134, 0.26)");
                g1.addColorStop(1.0, "rgba(255, 198, 134, 0.0)");
            }
            ctx.fillStyle = g1;
            ctx.fillRect(0, 0, w, h);

            // 2. Secondary horizon magenta/amber glow behind Dock for luminous Liquid Glass refraction
            var g2 = ctx.createRadialGradient(w * 0.32, h * 0.84, w * 0.02, w * 0.32, h * 0.84, w * 0.52);
            if (dark) {
                g2.addColorStop(0.0, "rgba(222, 92, 168, 0.34)");
                g2.addColorStop(0.5, "rgba(66, 132, 236, 0.16)");
                g2.addColorStop(1.0, "rgba(0, 0, 0, 0.0)");
            } else {
                g2.addColorStop(0.0, "rgba(255, 168, 118, 0.55)");
                g2.addColorStop(0.55, "rgba(128, 198, 248, 0.22)");
                g2.addColorStop(1.0, "rgba(0, 0, 0, 0.0)");
            }
            ctx.fillStyle = g2;
            ctx.fillRect(0, 0, w, h);

            // 3. Distant translucent mountain crest
            var m1 = ctx.createLinearGradient(0, h * 0.42, 0, h);
            if (dark) {
                m1.addColorStop(0.0, "rgba(68, 148, 224, 0.32)");
                m1.addColorStop(0.55, "rgba(38, 62, 128, 0.46)");
                m1.addColorStop(1.0, "rgba(14, 22, 48, 0.72)");
            } else {
                m1.addColorStop(0.0, "rgba(255, 255, 255, 0.38)");
                m1.addColorStop(0.55, "rgba(120, 178, 226, 0.32)");
                m1.addColorStop(1.0, "rgba(74, 126, 186, 0.44)");
            }
            ctx.fillStyle = m1;
            ctx.beginPath();
            ctx.moveTo(0, h * 0.58);
            ctx.bezierCurveTo(w * 0.22, h * 0.40, w * 0.46, h * 0.66, w * 0.70, h * 0.47);
            ctx.bezierCurveTo(w * 0.84, h * 0.36, w * 0.93, h * 0.48, w, h * 0.44);
            ctx.lineTo(w, h);
            ctx.lineTo(0, h);
            ctx.closePath();
            ctx.fill();

            // 4. Midground ridge wave
            var m2 = ctx.createLinearGradient(0, h * 0.58, 0, h);
            if (dark) {
                m2.addColorStop(0.0, "rgba(88, 72, 168, 0.42)");
                m2.addColorStop(0.5, "rgba(28, 44, 92, 0.65)");
                m2.addColorStop(1.0, "rgba(10, 16, 36, 0.88)");
            } else {
                m2.addColorStop(0.0, "rgba(244, 184, 152, 0.46)");
                m2.addColorStop(0.5, "rgba(92, 148, 206, 0.40)");
                m2.addColorStop(1.0, "rgba(44, 86, 142, 0.58)");
            }
            ctx.fillStyle = m2;
            ctx.beginPath();
            ctx.moveTo(0, h * 0.72);
            ctx.bezierCurveTo(w * 0.30, h * 0.56, w * 0.58, h * 0.82, w, h * 0.62);
            ctx.lineTo(w, h);
            ctx.lineTo(0, h);
            ctx.closePath();
            ctx.fill();

            // 5. Foreground bay silhouette + specular water highlight along Dock zone
            var m3 = ctx.createLinearGradient(0, h * 0.76, w, h);
            if (dark) {
                m3.addColorStop(0.0, "rgba(16, 30, 62, 0.78)");
                m3.addColorStop(0.5, "rgba(46, 86, 156, 0.52)");
                m3.addColorStop(1.0, "rgba(12, 18, 38, 0.90)");
            } else {
                m3.addColorStop(0.0, "rgba(56, 112, 174, 0.48)");
                m3.addColorStop(0.5, "rgba(248, 208, 176, 0.44)");
                m3.addColorStop(1.0, "rgba(68, 108, 162, 0.62)");
            }
            ctx.fillStyle = m3;
            ctx.beginPath();
            ctx.moveTo(0, h * 0.86);
            ctx.bezierCurveTo(w * 0.36, h * 0.76, w * 0.68, h * 0.91, w, h * 0.78);
            ctx.lineTo(w, h);
            ctx.lineTo(0, h);
            ctx.closePath();
            ctx.fill();

            // Subtle ribbon specular highlight across upper-mid canvas
            ctx.strokeStyle = dark ? "rgba(148, 212, 255, 0.22)" : "rgba(255, 255, 255, 0.35)";
            ctx.lineWidth = 1.5;
            ctx.beginPath();
            ctx.moveTo(0, h * 0.58);
            ctx.bezierCurveTo(w * 0.22, h * 0.40, w * 0.46, h * 0.66, w * 0.70, h * 0.47);
            ctx.bezierCurveTo(w * 0.84, h * 0.36, w * 0.93, h * 0.48, w, h * 0.44);
            ctx.stroke();
        }
    }
}
