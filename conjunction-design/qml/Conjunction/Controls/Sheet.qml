import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Conjunction.Design

T.Popup {
    id: control

    property string titleText: ""
    property string messageText: ""
    property string defaultButtonText: "Done"
    property string cancelButtonText: "Cancel"
    property Item invokerItem: null

    signal defaultTriggered()
    signal cancelTriggered()

    readonly property real maxWinW: control.T.Overlay.overlay ? Math.max(260, control.T.Overlay.overlay.width - 32) : 420
    readonly property real maxWinH: control.T.Overlay.overlay ? Math.max(180, control.T.Overlay.overlay.height - 32) : 600

    modal: true
    focus: true
    closePolicy: T.Popup.CloseOnEscape
    margins: 12
    y: 0
    x: parent ? Math.round((parent.width - width) / 2) : 0
    implicitWidth: Math.min(420, maxWinW)
    implicitHeight: Math.min(sheetLayout.implicitHeight + Spacing.lg * 2, maxWinH)

    dim: true
    T.Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, 0.28)
        Behavior on opacity {
            id: scrimFade
            NumberAnimation {
                duration: Motion.duration(scrimFade.targetValue === 0 ? Motion.sheetClose : Motion.sheetOpen)
            }
        }
    }

    // The popup's margins clamp y. Translate the body and its input
    // together, keeping the resting position independent of its height.
    readonly property Translate slide: Translate {
        y: Appearance.reducedMotion ? 0 : control.offset
    }
    property real offset: -26
    property bool closing: false
    enabled: !closing

    // Qt restores pre-exit opacity after closed. Only reset on a fresh
    // open so an interrupted transition continues from its current frame.
    onAboutToShow: {
        if (!closing) {
            opacity = 0
            offset = -26
        }
        closing = false
    }
    onAboutToHide: closing = true

    enter: Transition {
        NumberAnimation {
            property: "opacity"
            to: 1
            duration: Motion.duration(Math.round(Motion.sheetOpen / 3))
        }
        NumberAnimation {
            target: control
            property: "offset"
            to: 0
            duration: Motion.spatialDuration(Motion.sheetOpen)
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.16, 0, 0.55, 1, 1, 1]
        }
    }

    exit: Transition {
        NumberAnimation {
            property: "opacity"
            to: 0
            duration: Motion.duration(Motion.sheetClose)
        }
        NumberAnimation {
            target: control
            property: "offset"
            to: Math.min(control.offset, -20)
            duration: Motion.spatialDuration(Motion.sheetClose)
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.37, 0.11, 1, 0.89, 1, 1]
        }
    }

    background: Surface {
        transform: control.slide
        elevation: "dialog"
        radius: Geometry.radiusSheet // 16 pt
    }

    contentItem: ColumnLayout {
        id: sheetLayout
        transform: control.slide
        Keys.onEscapePressed: function(event) {
            control.cancelTriggered();
            control.close();
            event.accepted = true;
        }

        anchors.fill: parent
        anchors.margins: Spacing.lg
        anchors.bottomMargin: Spacing.md // 12 pt bottom margin concentric w/ cr=14 pills (SPEC §2.1)
        spacing: Spacing.md

        Text {
            text: control.titleText
            font: Typography.title2Bold
            color: Theme.textPrimary
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            Layout.fillWidth: true
        }

        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: sheetMsgText.implicitHeight
            Layout.maximumHeight: Math.max(48, control.maxWinH - 160)
            contentWidth: width
            contentHeight: sheetMsgText.implicitHeight
            clip: true
            T.ScrollBar.vertical: ScrollBar {}

            Text {
                id: sheetMsgText
                width: parent.width
                text: control.messageText
                font: Typography.body
                color: Theme.textSecondary
                wrapMode: Text.Wrap
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: Geometry.separatorThickness
            color: Theme.separator
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Spacing.sm

            Item { Layout.fillWidth: true }

            Button {
                sizeClass: "pill" // 28 pt cr=14 (SPEC §2.1 & §2.3)
                text: control.cancelButtonText
                onClicked: {
                    control.cancelTriggered();
                    control.close();
                }
            }

            Button {
                id: sheetDefBtn
                sizeClass: "pill"
                text: control.defaultButtonText
                isDefault: true
                focus: true
                onClicked: {
                    control.defaultTriggered();
                    control.close();
                }
            }
        }
    }

    onOpened: sheetDefBtn.forceActiveFocus()
    onClosed: {
        closing = false
        if (invokerItem) invokerItem.forceActiveFocus();
    }
}
