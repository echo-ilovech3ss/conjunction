import QtQuick
import QtQuick.Templates as T
import Conjunction.Design

T.Popup {
    id: control

    property Item targetAnchor: null
    property Item invokerItem: null

    readonly property real maxWinW: control.T.Overlay.overlay ? Math.max(180, control.T.Overlay.overlay.width - 16) : 640
    readonly property real maxWinH: control.T.Overlay.overlay ? Math.max(120, control.T.Overlay.overlay.height - 16) : 480

    implicitWidth: 240
    implicitHeight: 160
    width: Math.min(implicitWidth, maxWinW)
    height: Math.min(implicitHeight, maxWinH)
    margins: 8
    padding: Spacing.lg

    modal: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    // Grow away from the anchor without changing the caller's x and y.
    transformOrigin: {
        const anchor = targetAnchor || invokerItem
        if (!anchor || !parent)
            return T.Popup.Top
        const center = anchor.mapToItem(parent, anchor.width / 2, anchor.height / 2)
        return center.y > y + height / 2 ? T.Popup.Bottom : T.Popup.Top
    }
    scale: Appearance.reducedMotion || !visible ? 1 : growth
    property real growth: 0.60
    property bool closing: false
    enabled: !closing

    // Qt restores pre-exit opacity after closed. Only reset on a fresh
    // open so an interrupted transition continues from its current frame.
    onAboutToShow: {
        if (!closing) {
            opacity = 0
            growth = 0.60
        }
        closing = false
    }
    onAboutToHide: closing = true

    enter: Transition {
        NumberAnimation {
            property: "opacity"
            to: 1
            duration: Motion.duration(Math.round(Motion.popoverOpen * 0.40))
            easing.type: Easing.OutQuad
        }
        NumberAnimation {
            target: control
            property: "growth"
            to: 1
            duration: Motion.spatialDuration(Motion.popoverOpen)
            easing.type: Easing.BezierSpline
            // Peak at 324 pt for a 318 pt body after about 167 ms.
            easing.bezierCurve: [0.11, 0.62, 0.23, 1.0475, 0.52, 1.0475,
                                 0.68, 1.0475, 0.84, 1, 1, 1]
        }
    }

    exit: Transition {
        NumberAnimation {
            property: "opacity"
            to: 0
            duration: Motion.duration(Motion.popoverClose)
            easing.type: Easing.InQuad
        }
        NumberAnimation {
            target: control
            property: "growth"
            to: 0.50
            duration: Motion.spatialDuration(Motion.popoverClose)
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.10, 0, 0.18, 0, 1, 1]
        }
    }

    background: Surface {
        elevation: "popover"
        radius: Geometry.radiusPopover // 14 pt SPEC §2.1
    }

    onOpened: forceActiveFocus()
    onClosed: {
        closing = false
        if (invokerItem) invokerItem.forceActiveFocus();
    }
}
