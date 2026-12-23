import QtQuick
import QtQuick.Window
import Conjunction.Design

// Close, minimise and zoom for windows that draw their own header.
// Size, spacing and colours match kwin/decoration so every window looks the same.
Item {
    id: root

    readonly property var win: Window.window
    readonly property bool lit: (win && win.active) || hover.hovered

    implicitWidth: 60
    implicitHeight: 14

    HoverHandler { id: hover; margin: 6 }

    Repeater {
        model: [
            { name: "Close", glyph: "close", base: Theme.trafficLightClose },
            { name: "Minimise", glyph: "minus", base: Theme.trafficLightMinimize },
            { name: "Zoom", glyph: "zoom", base: Theme.trafficLightZoom }
        ]

        delegate: Item {
            id: button
            required property var modelData
            required property int index

            x: index * 23 - 3
            y: -3
            width: 20
            height: 20

            Accessible.role: Accessible.Button
            Accessible.name: modelData.name

            Rectangle {
                anchors.centerIn: parent
                width: 14
                height: 14
                radius: 7
                color: !root.lit ? Theme.trafficLightInactive
                                 : (area.pressed ? Qt.darker(button.modelData.base, 1.25) : button.modelData.base)
                border.width: 0.75
                border.color: Qt.rgba(0, 0, 0, Theme.isDark ? 0.31 : 0.14)

                Canvas {
                    anchors.fill: parent
                    visible: hover.hovered
                    onPaint: {
                        var c = getContext("2d");
                        c.reset();
                        c.lineWidth = 1.45;
                        c.lineCap = "round";
                        c.strokeStyle = "rgba(0,0,0,0.57)";
                        c.fillStyle = "rgba(0,85,0,0.82)";
                        c.beginPath();
                        if (button.modelData.glyph === "close") {
                            c.moveTo(3.7, 3.7); c.lineTo(10.3, 10.3);
                            c.moveTo(10.3, 3.7); c.lineTo(3.7, 10.3);
                            c.stroke();
                        } else if (button.modelData.glyph === "minus") {
                            c.moveTo(3.2, 7); c.lineTo(10.8, 7);
                            c.stroke();
                        } else {
                            c.moveTo(3.5, 3.5); c.lineTo(9.8, 3.5); c.lineTo(3.5, 9.8); c.closePath();
                            c.moveTo(10.5, 10.5); c.lineTo(4.2, 10.5); c.lineTo(10.5, 4.2); c.closePath();
                            c.fill();
                        }
                    }
                }
            }

            MouseArea {
                id: area
                anchors.fill: parent
                onClicked: {
                    if (button.index === 0) root.win.close();
                    else if (button.index === 1) root.win.showMinimized();
                    else if (root.win.visibility === Window.Maximized) root.win.showNormal();
                    else root.win.showMaximized();
                }
            }
        }
    }
}
