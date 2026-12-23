import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import Conjunction.Design

T.Dialog {
    id: control

    property string titleText: ""
    property string messageText: ""
    property string defaultButtonText: "OK"
    property string cancelButtonText: "Cancel"
    property bool isDestructive: false
    property Item invokerItem: null

    signal defaultTriggered()
    signal cancelTriggered()

    modal: true
    focus: true
    anchors.centerIn: parent
    margins: 12
    closePolicy: T.Popup.CloseOnEscape

    background: Rectangle {
        color: "transparent"
    }

    dim: true
    T.Overlay.modal: Rectangle {
        color: Qt.rgba(0, 0, 0, 0.28)
    }

    property real progress: 0
    property bool closing: false
    enabled: !closing
    scale: visible ? Motion.alertScale(progress) : 1
    onAboutToShow: {
        if (!closing) {
            progress = 0
            opacity = 0
        }
        closing = false
    }
    onAboutToHide: closing = true

    enter: Transition {
        NumberAnimation {
            property: "opacity"
            to: 1
            duration: Motion.duration(Motion.alertOpen)
            // Approximate contrast at 150, 300 and 400 ms of the AppKit alert.
            easing.type: Appearance.reducedMotion ? Motion.easingReduced : Easing.BezierSpline
            easing.bezierCurve: [0.33, 0.14, 0.67, 0.60, 1, 1]
        }
        NumberAnimation {
            target: control
            property: "progress"
            to: 1
            duration: Motion.spatialDuration(Motion.alertOpen)
        }
    }

    exit: Transition {
        NumberAnimation {
            property: "opacity"
            to: 0
            duration: Appearance.reducedMotion ? Motion.reducedMotionFade : Motion.alertClose
        }
    }

    contentItem: Surface {
        readonly property real maxWinW: control.T.Overlay.overlay ? Math.max(260, control.T.Overlay.overlay.width - 32) : 420
        readonly property real maxWinH: control.T.Overlay.overlay ? Math.max(180, control.T.Overlay.overlay.height - 32) : 600
        elevation: "dialog"
        radius: Geometry.radiusSheet // 16 pt
        implicitWidth: Math.min(380, maxWinW)
        implicitHeight: Math.min(dialogLayout.implicitHeight + Spacing.lg + Spacing.md, maxWinH)

        ColumnLayout {
            id: dialogLayout
            anchors.fill: parent
            anchors.topMargin: Spacing.lg
            anchors.leftMargin: Spacing.lg
            anchors.rightMargin: Spacing.lg
            anchors.bottomMargin: Spacing.md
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
                Layout.preferredHeight: msgText.implicitHeight
                Layout.maximumHeight: Math.max(48, (control.T.Overlay.overlay ? control.T.Overlay.overlay.height : 600) - 200)
                contentWidth: width
                contentHeight: msgText.implicitHeight
                clip: true
                T.ScrollBar.vertical: ScrollBar {}

                Text {
                    id: msgText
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
                    sizeClass: "pill" // 28 pt cr=14
                    text: control.cancelButtonText
                    onClicked: {
                        control.cancelTriggered();
                        control.close();
                    }
                }

                Button {
                    id: defBtn
                    sizeClass: "pill"
                    text: control.defaultButtonText
                    isDefault: !control.isDestructive
                    isDestructive: control.isDestructive
                    focus: true
                    onClicked: {
                        control.defaultTriggered();
                        control.close();
                    }
                }
            }
        }
    }

    onRejected: cancelTriggered()
    onOpened: defBtn.forceActiveFocus()
    onClosed: {
        closing = false
        if (invokerItem) invokerItem.forceActiveFocus();
    }
}
