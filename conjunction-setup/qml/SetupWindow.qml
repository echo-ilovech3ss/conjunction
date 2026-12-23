import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Conjunction.Design
import "components"

ApplicationWindow {
    id: root
    // Fits a 1024x640 screen with the menu bar and Dock showing.
    width: Math.max(minimumWidth, Math.min(900, Screen.desktopAvailableWidth - 40))
    height: Math.max(minimumHeight, Math.min(660, Screen.desktopAvailableHeight - 110))
    minimumWidth: 640
    minimumHeight: 460
    visible: true
    title: qsTr("Welcome")
    color: Theme.windowBackgroundColor

    readonly property var pageInfo: ({
        "welcome":  { file: "WelcomePage.qml",  name: qsTr("Welcome") },
        "wifi":     { file: "WifiPage.qml",     name: qsTr("Internet") },
        "you":      { file: "YouPage.qml",      name: qsTr("About you") },
        "look":     { file: "LookPage.qml",     name: qsTr("Look") },
        "graphics": { file: "GraphicsPage.qml", name: qsTr("Graphics") },
        "apps":     { file: "AppsPage.qml",     name: qsTr("Apps") },
        "done":     { file: "DonePage.qml",     name: qsTr("All set") }
    })
    readonly property string step: Setup.currentStep
    readonly property bool first: Setup.stepIndex === 0
    readonly property bool last: Setup.stepIndex === Setup.steps.length - 1
    readonly property bool waitingForInternet: step === "wifi" && !Net.online

    function syncAppearance() {
        Appearance.setMode(Setup.appearanceMode === "dark" ? "dark" : "light");
        Appearance.setAccent(Setup.accentColor);
        Appearance.setReduceTransparency(Setup.reduceTransparency);
    }
    function next() { if (!last) Setup.stepIndex = Setup.stepIndex + 1; }
    function back() {
        if (loader.item && loader.item.goBack && loader.item.goBack()) return;
        if (!first) Setup.stepIndex = Setup.stepIndex - 1;
    }
    function skip() {
        if (step === "apps") Apps.clearSelection();
        next();
    }
    function finish(restart) {
        Apps.commit(!restart);
        Setup.applyAndFinish();
        if (restart) Setup.restartComputer();
    }

    Component.onCompleted: syncAppearance()
    onClosing: function(close) {
        close.accepted = true;
        if (!Setup.applying && !root.done) { root.done = true; Setup.finishLater(); }
    }
    property bool done: false
    onActiveFocusItemChanged: if (loader.item && loader.item.reveal && root.activeFocusItem) {
        for (var p = root.activeFocusItem; p; p = p.parent) {
            if (p === loader.item) { loader.item.reveal(root.activeFocusItem); break; }
        }
    }

    Connections {
        target: Setup
        function onPreferencesChanged() { root.syncAppearance(); }
        function onSetupFinished() { root.done = true; root.visible = false; }
    }

    Shortcut { sequences: ["Alt+Left"]; onActivated: root.back() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            visible: !root.first
            color: Theme.windowBackgroundColor
            z: 10

            Row {
                anchors.centerIn: parent
                spacing: 8
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Step %1 of %2: %3").arg(Setup.stepIndex + 1).arg(Setup.steps.length)
                                 .arg(root.pageInfo[root.step].name)
                Repeater {
                    model: Setup.steps.length
                    delegate: Rectangle {
                        required property int index
                        width: index === Setup.stepIndex ? 24 : 8
                        height: 8
                        radius: 4
                        color: index <= Setup.stepIndex ? Theme.accent : Theme.controlFillPressed
                        opacity: index < Setup.stepIndex ? 0.5 : 1
                    }
                }
            }
        }

        Loader {
            id: loader
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            focus: true
            source: "pages/" + root.pageInfo[root.step].file
            onLoaded: Qt.callLater(function() {
                var target = loader.item && loader.item.firstFocus ? loader.item.firstFocus : mainButton;
                if (target.visible) target.forceActiveFocus(Qt.OtherFocusReason);
                else skipButton.forceActiveFocus(Qt.OtherFocusReason);
            })
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.separatorColor
            z: 10
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: footerRow.implicitHeight + 28
            color: Theme.windowBackgroundColor
            z: 10

            RowLayout {
                id: footerRow
                anchors.fill: parent
                anchors.leftMargin: 24
                anchors.rightMargin: 24
                anchors.topMargin: 14
                anchors.bottomMargin: 14
                spacing: 12

                SetupButton {
                    visible: root.first && Setup.isFirstRun
                    text: qsTr("Set up later")
                    description: qsTr("Closes this window. We'll ask again next time you sign in.")
                    onClicked: Setup.finishLater()
                }
                SetupButton {
                    visible: !root.first
                    text: qsTr("Back")
                    onClicked: root.back()
                }
                Label {
                    horizontalAlignment: Text.AlignHCenter
                    text: Setup.statusMessage
                    font: Typography.body
                    color: Theme.secondaryLabelColor
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    Accessible.role: Accessible.AlertMessage
                }
                SetupButton {
                    id: skipButton
                    visible: !root.first && !root.last
                    text: root.waitingForInternet ? qsTr("Skip for now") : qsTr("Skip")
                    description: qsTr("Go to the next step without changing anything here")
                    onClicked: root.skip()
                }
                SetupButton {
                    id: mainButton
                    visible: !root.waitingForInternet
                    isDefault: true
                    text: root.first ? qsTr("Get started")
                        : !root.last ? qsTr("Continue")
                        : Driver.rebootRequired ? qsTr("Finish without restarting") : qsTr("Start using my computer")
                    enabled: !Setup.applying
                    onClicked: root.last ? root.finish(false) : root.next()
                }
            }
        }
    }
}
