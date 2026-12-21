import QtQuick
import QtQuick.Templates as T
import Conjunction.Design

T.Menu {
    id: control

    readonly property real maxWinW: control.T.Overlay.overlay ? Math.max(180, control.T.Overlay.overlay.width - 16) : 360
    readonly property real maxWinH: control.T.Overlay.overlay ? Math.max(120, control.T.Overlay.overlay.height - 16) : 480

    implicitWidth: Math.min(Math.min(360, maxWinW), Math.max(180, contentItem.implicitWidth + Spacing.xs * 2))
    implicitHeight: Math.min(maxWinH, contentItem.implicitHeight + Spacing.xs * 2)
    margins: 8
    padding: Spacing.xs

    readonly property MenuFade fade: MenuFade { popup: control }
    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: Motion.duration(Motion.menuOpen)
        }
    }

    contentItem: ListView {
        implicitWidth: Math.min(344, Math.max(172, contentWidth > 0 ? contentWidth : 200))
        implicitHeight: contentHeight
        model: control.contentModel
        currentIndex: control.currentIndex
        clip: true
        T.ScrollBar.vertical: ScrollBar {}
    }

    background: Surface {
        elevation: "popover"
        radius: Geometry.radiusMenu
    }
}
