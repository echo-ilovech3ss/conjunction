import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as C

// Right-hand pane of Quick Search: what the highlighted result is, and what Enter does.
// File names and file contents are shown as plain text only. Rich text could load images.
Item {
    id: root
    property var item: null
    property bool copied: false
    property bool armed: false
    signal activated()

    readonly property var info: item ? SpotlightEngine.details(item) : ({})
    readonly property bool answer: !!item && item.kind === "answer"
    readonly property bool blocked: !!item && item.disabled === true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 10
        visible: root.item !== null

        // The answer, large
        ColumnLayout {
            visible: root.answer
            Layout.fillWidth: true
            Layout.topMargin: 10
            Layout.bottomMargin: 6
            spacing: 4

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.answer ? root.item.formula : ""
                textFormat: Text.PlainText
                color: Theme.secondaryLabelColor
                font: Typography.callout
                elide: Text.ElideMiddle
            }
            Text {
                objectName: "spotlightHero"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.answer ? root.item.title : ""
                textFormat: Text.PlainText
                color: Theme.labelColor
                font: Typography.makeSpecFont(34, Font.DemiBold, -0.0034, false, true)
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 15
                elide: Text.ElideRight
            }
        }

        // An app, file, setting or action
        SpotlightIcon {
            visible: !root.answer
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 2
            item: root.answer ? null : root.item
            size: 60
        }
        Text {
            visible: !root.answer
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: root.item ? (root.item.title || "") : ""
            textFormat: Text.PlainText
            color: Theme.labelColor
            font: Typography.title2Bold
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.separatorColor
        }

        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: body.implicitHeight
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: body
                width: parent.width
                spacing: 8

                Repeater {
                    model: root.info.facts || []
                    delegate: Item {
                        id: factRow
                        required property var modelData
                        width: body.width
                        height: Math.max(factLabel.implicitHeight, factValue.implicitHeight)
                        Text {
                            id: factLabel
                            anchors.left: parent.left
                            width: Math.min(implicitWidth, parent.width * 0.5)
                            text: factRow.modelData.label
                            textFormat: Text.PlainText
                            color: Theme.secondaryLabelColor
                            font: Typography.callout
                            elide: Text.ElideRight
                        }
                        Text {
                            id: factValue
                            anchors.left: factLabel.right
                            anchors.leftMargin: 12
                            anchors.right: parent.right
                            horizontalAlignment: Text.AlignRight
                            text: factRow.modelData.value
                            textFormat: Text.PlainText
                            color: Theme.labelColor
                            font: Typography.callout
                            elide: Text.ElideMiddle
                        }
                    }
                }

                Text {
                    width: parent.width
                    visible: text !== ""
                    text: root.info.text || (root.item && root.item.kind !== "app" && !root.answer && !(root.info.facts || []).length
                                             ? (root.item.subtitle || "") : "")
                    textFormat: Text.PlainText
                    color: Theme.secondaryLabelColor
                    font: Typography.callout
                    wrapMode: Text.Wrap
                }

                Rectangle {
                    width: parent.width
                    height: visible ? snippet.implicitHeight + 16 : 0
                    visible: !!root.info.snippet
                    radius: Geometry.radiusSmall
                    color: Theme.controlFill
                    Text {
                        id: snippet
                        objectName: "spotlightSnippet"
                        x: 8
                        y: 8
                        width: parent.width - 16
                        text: root.info.snippet || ""
                        textFormat: Text.PlainText
                        color: Theme.secondaryLabelColor
                        font: Typography.makeSpecFont(10, Font.Normal, 0, true, false)
                        wrapMode: Text.Wrap
                        maximumLineCount: 16
                        elide: Text.ElideRight
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: hint.implicitHeight
                Text {
                    id: hint
                    objectName: "spotlightHint"
                    width: parent.width
                    text: root.blocked ? "Nothing to do" : root.armed ? "Press Enter to Confirm"
                        : "Press Enter to " + (root.info.verb || "Open")
                    color: Theme.secondaryLabelColor
                    font: Typography.caption1
                    elide: Text.ElideRight
                    opacity: root.copied ? 0 : 1
                    Behavior on opacity { NumberAnimation { duration: Motion.duration(Motion.fast) } }
                }
                SpotlightCopied {
                    anchors.verticalCenter: parent.verticalCenter
                    shown: root.copied
                }
            }

            C.Button {
                objectName: "spotlightRun"
                text: root.armed ? "Confirm" : (root.info.verb || "Open")
                isDefault: !root.armed
                isDestructive: root.armed
                enabled: !root.blocked
                sizeClass: "small"
                // Typing goes on in the search field after a click.
                focusPolicy: Qt.NoFocus
                activeFocusOnTab: false
                onClicked: root.activated()
            }
        }
    }
}
