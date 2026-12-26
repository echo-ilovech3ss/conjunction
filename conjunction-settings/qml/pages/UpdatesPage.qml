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

    Component.onCompleted: refreshHealth()

    Connections {
        target: UpdatesBackend
        // Installing or going back changes what starts next.
        function onActionChanged() { if (!UpdatesBackend.busy) BootHealthBackend.refresh() }
    }

    function refreshHealth() {
        BootHealthBackend.refresh()
        UpdatesBackend.refreshStatus()
    }

    function healthLabel() {
        if (!BootHealthBackend.checked) return "Checking…"
        switch (BootHealthBackend.status) {
        case "healthy": return "Confirmed Healthy"
        case "verifying":
            return "Verifying New Update (" + BootHealthBackend.failures + "/" + BootHealthBackend.maxFailures + " failed starts)"
        case "rollback-queued": return "Rollback Queued"
        default: return "Not Available"
        }
    }

    function healthColor() {
        switch (BootHealthBackend.status) {
        case "healthy": return BootHealthBackend.failures > 0 ? Theme.systemOrange : Theme.systemGreen
        case "verifying": return BootHealthBackend.failures > 0 ? Theme.systemOrange : Theme.accent
        case "rollback-queued": return Theme.systemOrange
        default: return Theme.systemGray
        }
    }

    function healthNote() {
        if (!BootHealthBackend.checked) return ""
        var problem = BootHealthBackend.failures > 0 && BootHealthBackend.lastProblem !== ""
                      ? " Last problem: " + BootHealthBackend.lastProblem + "." : ""
        switch (BootHealthBackend.status) {
        case "healthy":
            return BootHealthBackend.failures > 0
                   ? "This version has worked before, but it didn't start properly last time." + problem
                   : "The version you're using starts properly."
        case "verifying": return "Conjunction hasn't seen this version start properly yet." + problem
        case "rollback-queued": return "The previous version starts the next time you restart."
        default: return "Startup health isn't tracked on this system."
        }
    }

    function rollbackNote() {
        switch (BootHealthBackend.rollback) {
        case "queued": return "It takes over at the next restart. Your personal files stay as they are."
        case "automatic":
            return "If this version fails to start " + BootHealthBackend.maxFailures
                   + " times in a row, Conjunction goes back by itself. You can also go back below."
        case "manual": return "You can go back to it below at any time."
        default: return "There's nothing to go back to until the first update is installed."
        }
    }

    component HealthRow: ColumnLayout {
        id: healthRow
        property string label: ""
        property string value: ""
        property string note: ""
        Layout.fillWidth: true
        spacing: 1

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: healthRow.label
                font: Typography.body
                color: Theme.textPrimary
                elide: Text.ElideRight
            }
            Text {
                Layout.maximumWidth: healthRow.width / 2
                text: healthRow.value
                font: Typography.callout
                color: Theme.textSecondary
                elide: Text.ElideRight
            }
        }
        Text {
            Layout.fillWidth: true
            text: healthRow.note
            font: Typography.caption1
            color: Theme.textSecondary
            wrapMode: Text.Wrap
        }
    }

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

        // System Health & Recovery
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: healthCol.implicitHeight + 32
            radius: Geometry.radiusCard
            color: Theme.controlFill
            border.color: Theme.separator
            border.width: 1

            ColumnLayout {
                id: healthCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 16
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                        radius: 10
                        color: root.healthColor()
                        Icon { anchors.centerIn: parent; name: "shield"; size: 22; color: "#FFFFFF" }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 4
                        Text {
                            Layout.fillWidth: true
                            text: "System Health & Recovery"
                            font: Typography.headline
                            color: Theme.textPrimary
                            wrapMode: Text.Wrap
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.maximumWidth: healthText.implicitWidth + 32
                            implicitHeight: healthText.implicitHeight + 8
                            radius: Math.min(height / 2, 12)
                            color: Theme.controlFill
                            border.color: Theme.separator
                            border.width: 1
                            Rectangle {
                                anchors.left: parent.left
                                anchors.leftMargin: 9
                                anchors.verticalCenter: parent.verticalCenter
                                width: 8
                                height: 8
                                radius: 4
                                color: root.healthColor()
                            }
                            Text {
                                id: healthText
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.leftMargin: 22
                                anchors.rightMargin: 9
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.healthLabel()
                                font: Typography.caption2
                                color: Theme.textPrimary
                                wrapMode: Text.Wrap
                            }
                        }
                        Text {
                            visible: text !== ""
                            Layout.fillWidth: true
                            text: root.healthNote()
                            textFormat: Text.PlainText
                            font: Typography.callout
                            color: Theme.textSecondary
                            wrapMode: Text.Wrap
                        }
                    }
                }

                Rectangle {
                    visible: BootHealthBackend.available
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.separator
                }
                HealthRow {
                    visible: BootHealthBackend.available
                    label: "Previous version"
                    value: BootHealthBackend.rollback === "queued" ? "Starts next"
                           : BootHealthBackend.rollback === "none" ? "None yet" : "Ready"
                    note: root.rollbackNote()
                }
                Rectangle {
                    visible: BootHealthBackend.available
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.separator
                }
                HealthRow {
                    // conj-update also reports "staged" when it is the previous version that waits.
                    readonly property bool staged: UpdatesBackend.updateState === "staged"
                                                   && BootHealthBackend.rollback !== "queued"
                    visible: BootHealthBackend.available
                    label: "Waiting update"
                    value: !staged ? "None" : UpdatesBackend.stagedVersion || "Ready"
                    note: staged ? "Ready to install on next restart — Conjunction never restarts automatically."
                                 : "Updates are prepared in the background and wait for you to restart."
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Controls.Button {
                        text: "Refresh"
                        enabled: !BootHealthBackend.busy
                        onClicked: root.refreshHealth()
                    }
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
