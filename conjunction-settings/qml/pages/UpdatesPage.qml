import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import Conjunction.Design
import Conjunction.Controls as Controls

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    property bool confirmRollback: false

    function stateHeadline() {
        if (UpdatesBackend.busy && UpdatesBackend.activeTask !== "nvidia") {
            return UpdatesBackend.progressMessage || "Working…"
        }
        switch (UpdatesBackend.updateState) {
        case "up-to-date": return "You're up to date"
        case "available": return "Update available"
        case "staged": return "Restart to finish updating"
        default: return UpdatesBackend.updateToolAvailable ? "Check for updates" : "Updates aren't available here"
        }
    }

    function stateColor() {
        switch (UpdatesBackend.updateState) {
        case "up-to-date": return Theme.systemGreen
        case "available": return Theme.accent
        case "staged": return Theme.systemOrange
        default: return Theme.textSecondary
        }
    }

    function gpuSummary() {
        var list = UpdatesBackend.gpus || []
        if (list.length === 0) return "Built-in graphics"
        var names = []
        for (var i = 0; i < list.length; ++i) {
            var n = list[i].name || list[i].vendor || ""
            if (n) names.push(n)
        }
        return names.length > 0 ? names.join(" · ") : "Built-in graphics"
    }

    ColumnLayout {
        width: Math.min(root.availableWidth - 36, 480)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 18

        Item { height: 10 }

        Text {
            Layout.fillWidth: true
            text: "Updates"
            font: Typography.title
            color: Theme.textPrimary
            Layout.leftMargin: 4
            elide: Text.ElideRight
        }

        Text {
            Layout.fillWidth: true
            text: "Keep Conjunction OS safe, smooth, and up to date. Your files and apps stay untouched during updates."
            font: Typography.body
            color: Theme.textSecondary
            Layout.leftMargin: 4
            wrapMode: Text.Wrap
        }

        // Error banner
        Rectangle {
            visible: UpdatesBackend.lastError !== ""
            Layout.fillWidth: true
            implicitHeight: errRow.implicitHeight + 20
            radius: 12
            color: Theme.isDark ? "#2EFF453A" : "#1AFF3B30"
            border.color: "#FF453A"
            border.width: 1
            RowLayout {
                id: errRow
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    text: UpdatesBackend.lastError
                    font: Typography.caption1
                    color: Theme.isDark ? "#FF8A82" : "#B31910"
                    wrapMode: Text.Wrap
                }
                Controls.Button {
                    text: "Dismiss"
                    sizeClass: "small"
                    onClicked: UpdatesBackend.clearError()
                }
            }
        }

        // System Updates Card
        Rectangle {
            Layout.fillWidth: true
            radius: 14
            color: Theme.isDark ? "#18FFFFFF" : "#0B000000"
            border.color: Theme.separator
            border.width: 1
            implicitHeight: updCol.implicitHeight + 32

            ColumnLayout {
                id: updCol
                anchors.fill: parent
                anchors.margins: 16
                spacing: 14

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 14

                    Rectangle {
                        Layout.preferredWidth: 48
                        Layout.preferredHeight: 48
                        radius: 12
                        color: root.stateColor()
                        Icon {
                            anchors.centerIn: parent
                            name: UpdatesBackend.updateState === "up-to-date" ? "check" : "refresh"
                            size: 24
                            color: "#FFFFFF"
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: root.stateHeadline()
                            font: Typography.headlineBold
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: {
                                if (UpdatesBackend.updateState === "staged" && UpdatesBackend.stagedVersion)
                                    return "Version " + UpdatesBackend.stagedVersion + " is ready to finish installing."
                                if (UpdatesBackend.currentVersion)
                                    return "Current version: " + UpdatesBackend.currentVersion
                                return UpdatesBackend.updateMessage || "Updates install quietly in the background."
                            }
                            font: Typography.caption1
                            color: Theme.textSecondary
                            wrapMode: Text.Wrap
                        }
                        Text {
                            visible: UpdatesBackend.lastChecked !== ""
                            Layout.fillWidth: true
                            text: "Last checked: " + UpdatesBackend.lastChecked
                            font: Typography.caption2
                            color: Theme.textSecondary
                            elide: Text.ElideRight
                        }
                    }
                }

                // Active progress bar for system update actions
                ColumnLayout {
                    visible: UpdatesBackend.busy && UpdatesBackend.activeTask !== "nvidia"
                    Layout.fillWidth: true
                    spacing: 6
                    Rectangle {
                        Layout.fillWidth: true
                        height: 8
                        radius: 4
                        color: Theme.isDark ? "#26FFFFFF" : "#18000000"
                        Rectangle {
                            height: parent.height
                            radius: 4
                            width: UpdatesBackend.progress >= 0
                                   ? parent.width * (UpdatesBackend.progress / 100.0)
                                   : parent.width * 0.35
                            color: Theme.accent
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: UpdatesBackend.progress >= 0
                              ? (UpdatesBackend.progressMessage + " (" + UpdatesBackend.progress + "%)")
                              : UpdatesBackend.progressMessage
                        font: Typography.caption1
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                    }
                }

                // Action buttons
                Flow {
                    Layout.fillWidth: true
                    spacing: 8

                    Controls.Button {
                        text: "Check Now"
                        enabled: !UpdatesBackend.busy && UpdatesBackend.updateToolAvailable
                        sizeClass: "regular"
                        onClicked: UpdatesBackend.checkForUpdates()
                    }

                    Controls.Button {
                        visible: UpdatesBackend.updateState === "available"
                        text: "Install Update"
                        isDefault: true
                        enabled: !UpdatesBackend.busy
                        sizeClass: "regular"
                        onClicked: UpdatesBackend.installUpdate()
                    }

                    Controls.Button {
                        visible: UpdatesBackend.updateState === "staged" || UpdatesBackend.rebootRequired
                        text: "Restart to Finish"
                        isDefault: true
                        enabled: !UpdatesBackend.busy
                        sizeClass: "regular"
                        onClicked: UpdatesBackend.restartComputer()
                    }
                }

                // Extra explanation if tool sent a message
                Text {
                    visible: UpdatesBackend.updateMessage !== "" && UpdatesBackend.updateState !== "unknown" && !UpdatesBackend.busy
                    Layout.fillWidth: true
                    text: UpdatesBackend.updateMessage
                    font: Typography.caption1
                    color: Theme.textSecondary
                    wrapMode: Text.Wrap
                }
            }
        }

        // Rollback Card (shown when a previous version exists)
        Rectangle {
            visible: UpdatesBackend.canRollback
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#14FFFFFF" : "#08000000"
            border.color: Theme.separator
            border.width: 1
            implicitHeight: rbCol.implicitHeight + 28

            ColumnLayout {
                id: rbCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: "Go back to previous version"
                            font: Typography.headline
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: "If something feels wrong after an update, you can switch back. Your personal files stay safe."
                            font: Typography.caption1
                            color: Theme.textSecondary
                            wrapMode: Text.Wrap
                        }
                    }
                    Controls.Button {
                        text: "Go Back…"
                        enabled: !UpdatesBackend.busy
                        sizeClass: "regular"
                        onClicked: root.confirmRollback = true
                    }
                }

                // Inline confirmation card
                Rectangle {
                    visible: root.confirmRollback
                    Layout.fillWidth: true
                    radius: 10
                    color: Theme.isDark ? "#26FF9F0A" : "#18FF9F0A"
                    border.color: Theme.systemOrange
                    border.width: 1
                    implicitHeight: confCol.implicitHeight + 20
                    ColumnLayout {
                        id: confCol
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            text: "Switch back to the previous system version? You'll need to restart afterwards."
                            font: Typography.caption1
                            color: Theme.textPrimary
                            wrapMode: Text.Wrap
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignRight
                            spacing: 8
                            Controls.Button {
                                text: "Cancel"
                                sizeClass: "small"
                                onClicked: root.confirmRollback = false
                            }
                            Controls.Button {
                                text: "Confirm Go Back"
                                isDefault: true
                                sizeClass: "small"
                                onClicked: {
                                    root.confirmRollback = false
                                    UpdatesBackend.rollbackUpdate()
                                }
                            }
                        }
                    }
                }
            }
        }

        // Graphics Driver Card
        Text {
            Layout.fillWidth: true
            text: "Graphics Driver"
            font: Typography.headline
            color: Theme.textPrimary
            Layout.leftMargin: 4
        }

        Rectangle {
            Layout.fillWidth: true
            radius: 12
            color: Theme.isDark ? "#14FFFFFF" : "#08000000"
            border.color: Theme.separator
            border.width: 1
            implicitHeight: gpuCol.implicitHeight + 28

            ColumnLayout {
                id: gpuCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                        radius: 10
                        color: UpdatesBackend.nvidiaPresent && UpdatesBackend.nvidiaSupported && !UpdatesBackend.nvidiaDriverActive
                               ? Theme.accent : Theme.systemGreen
                        Shape {
                            anchors.centerIn: parent
                            width: 22; height: 22
                            ShapePath {
                                fillColor: "#FFFFFF"
                                strokeColor: "transparent"
                                scale: Qt.size(22.0 / 24.0, 22.0 / 24.0)
                                PathSvg { path: "M21 2H3a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h7l-2 3v1h8v-1l-2-3h7a2 2 0 0 0 2-2V4a2 2 0 0 0-2-2zm0 14H3V4h18v12z" }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: root.gpuSummary()
                            font: Typography.headline
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: {
                                if (!UpdatesBackend.hardwareToolAvailable)
                                    return "Your built-in graphics driver is active and ready to use."
                                if (UpdatesBackend.nvidiaDriverActive)
                                    return "NVIDIA graphics driver is installed and working."
                                if (UpdatesBackend.nvidiaPresent && UpdatesBackend.nvidiaSupported)
                                    return "An official NVIDIA driver is available for better game and video performance."
                                if (UpdatesBackend.nvidiaReason !== "")
                                    return UpdatesBackend.nvidiaReason
                                return "Your built-in graphics driver is active and working smoothly."
                            }
                            font: Typography.caption1
                            color: Theme.textSecondary
                            wrapMode: Text.Wrap
                        }
                    }
                }

                // Driver install progress
                ColumnLayout {
                    visible: UpdatesBackend.busy && UpdatesBackend.activeTask === "nvidia"
                    Layout.fillWidth: true
                    spacing: 6
                    Rectangle {
                        Layout.fillWidth: true
                        height: 8
                        radius: 4
                        color: Theme.isDark ? "#26FFFFFF" : "#18000000"
                        Rectangle {
                            height: parent.height
                            radius: 4
                            width: UpdatesBackend.progress >= 0
                                   ? parent.width * (UpdatesBackend.progress / 100.0)
                                   : parent.width * 0.35
                            color: Theme.accent
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: UpdatesBackend.progress >= 0
                              ? (UpdatesBackend.progressMessage + " (" + UpdatesBackend.progress + "%)")
                              : UpdatesBackend.progressMessage
                        font: Typography.caption1
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                    }
                }

                RowLayout {
                    visible: UpdatesBackend.nvidiaRecommended
                    Layout.fillWidth: true
                    spacing: 8
                    Controls.Button {
                        text: "Install Driver"
                        isDefault: true
                        enabled: !UpdatesBackend.busy
                        sizeClass: "regular"
                        onClicked: UpdatesBackend.installNvidiaDriver()
                    }
                    Item { Layout.fillWidth: true }
                }
            }
        }

        Item { height: 18 }
    }
}
