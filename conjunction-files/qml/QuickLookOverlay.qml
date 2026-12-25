import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import Conjunction.Design 1.0
import Conjunction.Controls 1.0

Rectangle {
    id: root
    visible: false
    anchors.fill: parent
    color: "#80000000"

    property string targetPath: ""
    property var previewData: ({})
    // Filled in a moment later by the background reader: { archive: … } or { image: … }.
    property var details: ({})
    readonly property bool isImage: previewData.previewType === "image"
    readonly property var imageInfo: details.image || ({})
    readonly property var archiveInfo: details.archive || ({ entries: [], summary: "", error: "", format: "" })

    function show(path) {
        targetPath = path;
        details = ({});
        previewData = QuickLook.inspect(path);
        if (previewData.loading) QuickLook.requestDetails(path);
        visible = true;
        card.forceActiveFocus();
    }

    function hide() {
        QuickLook.cancelDetails();
        visible = false;
        targetPath = "";
        previewData = ({});
        details = ({});
    }

    Connections {
        target: QuickLook
        function onDetailsReady(path, found) {
            if (root.visible && path === root.targetPath) root.details = found;
        }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: root.hide()
    }

    Rectangle {
        id: card
        width: Math.min(640, root.width - 24)
        height: Math.min(480, root.height - 24)
        anchors.centerIn: parent
        radius: 12
        color: isDarkTheme ? "#242426" : "#F5F5F7"
        border.color: isDarkTheme ? "#3C3C3E" : "#D2D2D7"
        border.width: 1
        clip: true

        focus: true
        Keys.onSpacePressed: root.hide()
        Keys.onEscapePressed: root.hide()

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Header bar
            Rectangle {
                Layout.fillWidth: true
                height: 42
                color: isDarkTheme ? "#1E1E20" : "#EBEBF0"

                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: isDarkTheme ? "#2F2F32" : "#DCDCDE"
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: root.previewData.name || ""
                        textFormat: Text.PlainText
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                        color: isDarkTheme ? "#FFFFFF" : "#1D1D1F"
                    }

                    Text {
                        text: root.previewData.sizeFormatted || ""
                        font.pixelSize: 11
                        color: isDarkTheme ? "#8E8E93" : "#86868B"
                    }

                    Button {
                        text: "Open with..."
                        sizeClass: "compact"
                        onClicked: {
                            QuickLook.openWithDefault(root.targetPath);
                            root.hide();
                        }
                    }

                    Button {
                        text: "✕"
                        sizeClass: "compact"
                        implicitWidth: 26
                        onClicked: root.hide()
                    }
                }
            }

            // Preview Content Body
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                // Image Preview
                ColumnLayout {
                    visible: root.isImage
                    anchors.fill: parent
                    anchors.margins: 16
                    anchors.bottomMargin: 12
                    spacing: 10

                    Image {
                        id: picture
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        // Decoded in the background and no larger than it is shown.
                        asynchronous: true
                        autoTransform: true
                        sourceSize: Qt.size(card.width * Screen.devicePixelRatio, card.height * Screen.devicePixelRatio)
                        fillMode: Image.PreserveAspectFit
                        source: root.isImage ? root.previewData.fileUrl : ""
                        smooth: true
                        Text {
                            anchors.centerIn: parent
                            visible: picture.status === Image.Error
                            text: "This picture can’t be shown."
                            font: Typography.body
                            color: Theme.secondaryLabelColor
                        }
                    }

                    Repeater {
                        // Size and format, then what the camera wrote down, if anything.
                        model: [
                            root.imageInfo.details || "",
                            [root.imageInfo.camera, root.imageInfo.lens, root.imageInfo.taken].filter(Boolean).join(" · "),
                            [root.imageInfo.exposure, root.imageInfo.hasLocation ? "Contains its location" : ""].filter(Boolean).join(" · ")
                        ]
                        delegate: Text {
                            required property string modelData
                            required property int index
                            Layout.fillWidth: true
                            Layout.topMargin: index === 0 ? 0 : -6
                            visible: modelData !== ""
                            text: modelData
                            textFormat: Text.PlainText
                            font: index === 0 ? Typography.bodyMedium : Typography.callout
                            color: index === 0 ? Theme.labelColor : Theme.secondaryLabelColor
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                        }
                    }
                }

                // Archive contents: names and sizes only, nothing is unpacked
                ColumnLayout {
                    visible: root.previewData.previewType === "archive"
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Image {
                            Layout.preferredWidth: 44
                            Layout.preferredHeight: 44
                            sourceSize: Qt.size(88, 88)
                            fillMode: Image.PreserveAspectFit
                            source: root.previewData.previewType === "archive" ? "image://icon/package-x-generic" : ""
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                text: root.archiveInfo.format || "Archive"
                                font: Typography.headline
                                color: Theme.labelColor
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: root.details.archive ? root.archiveInfo.summary : "Reading the contents…"
                                font: Typography.callout
                                color: Theme.secondaryLabelColor
                                elide: Text.ElideRight
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: !!root.archiveInfo.error
                        text: root.archiveInfo.error || ""
                        font: Typography.body
                        color: Theme.secondaryLabelColor
                        wrapMode: Text.Wrap
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: root.archiveInfo.entries.length > 0
                        radius: Geometry.radiusSmall
                        color: Theme.controlFill
                        border.width: 1
                        border.color: Theme.separatorColor

                        ListView {
                            id: entryList
                            anchors.fill: parent
                            anchors.margins: 6
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: root.archiveInfo.entries
                            QQC2.ScrollBar.vertical: ScrollBar {}
                            delegate: RowLayout {
                                required property var modelData
                                width: entryList.width - 20 // clear of the scroll bar
                                height: 24
                                spacing: 8
                                Icon {
                                    Layout.leftMargin: 6
                                    Layout.preferredWidth: 14
                                    Layout.preferredHeight: 14
                                    name: modelData.isDir ? "folder" : "file"
                                    size: 14
                                    color: modelData.isDir ? Theme.accent : Theme.secondaryLabelColor
                                }
                                Text {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: modelData.name
                                    textFormat: Text.PlainText // names in an archive can be anything
                                    font: Typography.callout
                                    color: Theme.labelColor
                                    elide: Text.ElideMiddle
                                }
                                Text {
                                    text: modelData.size
                                    font: Typography.callout
                                    color: Theme.secondaryLabelColor
                                }
                            }
                            footer: Text {
                                width: entryList.width
                                height: visible ? 26 : 0
                                visible: root.archiveInfo.entries.length < (root.archiveInfo.totalEntries || 0)
                                text: "Showing the first " + root.archiveInfo.entries.length
                                font: Typography.subheadline
                                color: Theme.tertiaryLabelColor
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                    Item { Layout.fillHeight: true; visible: root.archiveInfo.entries.length === 0 }
                }

                // Text / Code Preview
                Item {
                    visible: root.previewData.previewType === "text"
                    anchors.fill: parent
                    anchors.margins: 12

                    QQC2.ScrollView {
                        id: qlScroll
                        anchors.fill: parent
                        contentWidth: availableWidth
                        clip: true

                        QQC2.TextArea {
                            readOnly: true
                            text: root.previewData.textContent || ""
                            font.family: "monospace"
                            font.pixelSize: 11
                            color: isDarkTheme ? "#E5E5EA" : "#1D1D1F"
                            padding: 12
                            wrapMode: Text.WrapAnywhere
                            background: Rectangle {
                                color: isDarkTheme ? "#1C1C1E" : "#FFFFFF"
                                radius: 8
                                border.color: isDarkTheme ? "#38383A" : "#D2D2D7"
                                border.width: 1
                            }
                        }
                    }
                }

                // App Bundle Preview
                Item {
                    visible: root.previewData.previewType === "app"
                    anchors.fill: parent

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 12
                        width: parent.width - 64

                        Image {
                            Layout.alignment: Qt.AlignHCenter
                            width: 96
                            height: 96
                            fillMode: Image.PreserveAspectFit
                            source: (root.previewData.bundleIcon && root.previewData.bundleIcon !== "")
                                    ? ("file://" + root.previewData.bundleIcon)
                                    : "image://icon/application-x-executable"
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideMiddle
                            text: root.previewData.bundleName || root.previewData.name || ""
                            font.pixelSize: 18
                            font.weight: Font.Bold
                            color: isDarkTheme ? "#FFFFFF" : "#1D1D1F"
                        }

                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter
                            height: 22
                            width: Math.min(parent.width, bIdText.implicitWidth + 16)
                            radius: 11
                            color: isDarkTheme ? "#333336" : "#E2E2E6"

                            Text {
                                id: bIdText
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, parent.width - 12)
                                elide: Text.ElideMiddle
                                horizontalAlignment: Text.AlignHCenter
                                text: root.previewData.bundleId || ""
                                font.pixelSize: 11
                                color: isDarkTheme ? "#A1A1A6" : "#6E6E73"
                            }
                        }

                        Button {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Open Application"
                            isDefault: true
                            onClicked: {
                                FileOps.openItem(root.targetPath);
                                root.hide();
                            }
                        }
                    }
                }

                // Windows PE / Installer / Shortcut Preview
                Item {
                    visible: root.previewData.previewType === "windows"
                    anchors.fill: parent
                    anchors.margins: 20

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 12
                        width: Math.min(parent.width, 520)

                        Image {
                            Layout.alignment: Qt.AlignHCenter
                            width: 72
                            height: 72
                            fillMode: Image.PreserveAspectFit
                            source: "image://icon/application-x-ms-dos-executable"
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideMiddle
                            text: root.previewData.name || ""
                            font.pixelSize: 18
                            font.weight: Font.Bold
                            color: isDarkTheme ? "#FFFFFF" : "#1D1D1F"
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: winMetaCol.implicitHeight + 20
                            radius: 10
                            color: isDarkTheme ? "#1C1C1E" : "#FFFFFF"
                            border.color: isDarkTheme ? "#38383A" : "#D2D2D7"
                            border.width: 1

                            ColumnLayout {
                                id: winMetaCol
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 6

                                Repeater {
                                    model: ["Kind", "Format", "Architecture", "Subsystem", "Runtime", "Size"]
                                    delegate: RowLayout {
                                        required property string modelData
                                        readonly property var meta: root.previewData.metadata || ({})
                                        visible: meta[modelData] !== undefined && String(meta[modelData]).length > 0
                                        Layout.fillWidth: true
                                        spacing: 12

                                        Text {
                                            Layout.preferredWidth: 96
                                            text: modelData
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                            color: isDarkTheme ? "#8E8E93" : "#6E6E73"
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: meta[modelData] !== undefined ? String(meta[modelData]) : ""
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                            color: isDarkTheme ? "#F2F2F7" : "#1D1D1F"
                                        }
                                    }
                                }
                            }
                        }

                        Button {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Open with Windows Layer"
                            isDefault: true
                            onClicked: {
                                QuickLook.openWithDefault(root.targetPath);
                                root.hide();
                            }
                        }
                    }
                }

                // Generic / Fallback Document Preview
                Item {
                    visible: root.previewData.previewType === "generic" || root.previewData.previewType === "pdf" || root.previewData.previewType === "directory"
                    anchors.fill: parent

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 12
                        width: parent.width - 64

                        Image {
                            Layout.alignment: Qt.AlignHCenter
                            width: 80
                            height: 80
                            fillMode: Image.PreserveAspectFit
                            source: root.previewData.previewType === "directory"
                                    ? "image://icon/folder"
                                    : (root.previewData.previewType === "pdf"
                                       ? "image://icon/application-pdf"
                                       : "image://icon/text-x-generic")
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideMiddle
                            text: root.previewData.name || ""
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            color: isDarkTheme ? "#FFFFFF" : "#1D1D1F"
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: root.previewData.mimeType || ""
                            font.pixelSize: 12
                            color: isDarkTheme ? "#8E8E93" : "#86868B"
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: "Last modified: " + (root.previewData.modifiedFormatted || "--")
                            font.pixelSize: 11
                            color: isDarkTheme ? "#8E8E93" : "#86868B"
                        }
                    }
                }
            }
        }
    }
}
