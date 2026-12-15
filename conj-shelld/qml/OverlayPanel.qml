import QtQuick
import Conjunction.Design

// Dismissal releases input immediately. Keep the same instance and its contents
// until the fade ends, including when a new request reverses it mid-flight.
FocusScope {
    id: panel
    required property bool open
    property Item backdropItem: null
    property int openDuration: Motion.windowOpen
    property int closeDuration: Motion.windowClose
    property int fadeInDuration: openDuration
    property int openEasing: Motion.easingStandard
    property int closeEasing: Easing.InOutSine
    property var travelIn: null
    property var travelOut: null
    property real closedScale: 0.96
    property real inputInset: 0
    readonly property bool presented: open || opacity > 0
    readonly property real spatialProgress: Appearance.reducedMotion ? 1 : (travelIn ? travel : opacity)

    // Some panels keep moving after their contents are fully visible.
    // Use a separate timeline for those, retaining the current pose on reversal.
    property real travel: open ? 1 : 0
    Behavior on travel {
        id: slide
        enabled: !!panel.travelIn && !Appearance.reducedMotion
        NumberAnimation {
            duration: slide.targetValue ? panel.openDuration : panel.closeDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: (slide.targetValue ? panel.travelIn : panel.travelOut) || Motion.curvePanelClose
        }
    }

    // A model refresh caused by the next foreground app must not replace the
    // outgoing rows. Resume the live model on reversal or once hidden.
    property var sourceModel: []
    property var displayedModel: []
    Binding {
        target: panel
        property: "displayedModel"
        value: panel.sourceModel
        when: panel.open || !panel.presented
        restoreMode: Binding.RestoreNone
    }

    visible: presented
    enabled: open
    focus: open
    opacity: open ? 1 : 0
    scale: closedScale + (1 - closedScale) * spatialProgress

    // The binding for open can notify before the animation has read its new
    // duration. Use the destination supplied by Behavior for both directions.
    Behavior on opacity {
        id: fade
        NumberAnimation {
            duration: Motion.duration(fade.targetValue ? panel.fadeInDuration : panel.closeDuration)
            easing.type: Appearance.reducedMotion ? Motion.easingReduced
                : (fade.targetValue ? panel.openEasing : panel.closeEasing)
        }
    }

    // Consume presses on empty panel space before they reach the outside-click handler.
    MouseArea {
        z: -1
        anchors.fill: parent
        anchors.margins: panel.inputInset
    }
}
