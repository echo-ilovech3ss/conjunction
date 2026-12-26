import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import Conjunction.Design
import Conjunction.Controls

// Renames one item or many. Every new name is shown before anything happens, and Rename stays
// off while any of them has a problem.
QQC2.Popup {
    id: root

    property var paths: []
    property int mode: 0 // 0: Replace Text, 1: Add Text, 2: Format
    property string failure: ""
    property var plan: ({ rows: [], changed: 0, problems: 0, ok: false })
    readonly property bool single: paths.length === 1

    // What BatchRename::Options::fromMap() reads.
    readonly property var options: {
        if (single) return { mode: "name", name: nameField.text };
        if (mode === 1) return { mode: "add", prefix: prefixField.text, suffix: suffixField.text };
        // "001" means: start at 1, with three digits.
        if (mode === 2) return { mode: "format", baseName: baseField.text,
                                 start: parseInt(startField.text || "1", 10), digits: Math.max(1, startField.text.length) };
        return { mode: "replace", find: findField.text, replaceWith: replaceField.text, includeExtension: extensionBox.checked };
    }
    onOptionsChanged: if (visible) Qt.callLater(refresh)

    signal renamed(var newPaths)

    function show(list) {
        paths = list;
        failure = "";
        for (const field of [findField, replaceField, prefixField, suffixField, baseField]) field.clear();
        startField.text = "1";
        extensionBox.checked = false;
        if (single) nameField.text = list[0].substring(list[0].lastIndexOf("/") + 1);
        modes.selectIndex(0);
        refresh();
        open();
    }

    function refresh() {
        failure = "";
        plan = FileOps.previewBatchRename(paths, options);
    }

    function apply() {
        refresh(); // what is on screen may be a keystroke or a file change behind
        if (!plan.ok) return;
        const result = FileOps.batchRename(paths, options);
        if (result.ok) {
            close();
            renamed(result.paths);
        } else {
            refresh();
            failure = result.message;
        }
    }

    function focusFirstField() {
        if (single) {
            nameField.forceActiveFocus();
            // The name without its extension, ready to type over.
            const dot = nameField.text.lastIndexOf(".");
            if (dot > 0) nameField.select(0, dot);
            else nameField.selectAll();
        } else {
            [findField, prefixField, baseField][mode].forceActiveFocus();
        }
    }
    onOpened: focusFirstField()

    parent: QQC2.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(560, parent ? parent.width - 24 : 560)
    // 84 leaves room for the dialog's shadow in a small window.
    height: Math.min(single ? layout.implicitHeight + 2 * padding : 470, parent ? parent.height - 84 : 470)
    padding: 18
    modal: true
    focus: true
    closePolicy: QQC2.Popup.CloseOnEscape
    enter: null
    exit: null

    QQC2.Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.42) }

    background: Surface {
        elevation: "dialog"
        radius: Geometry.radiusCard
    }

    component FieldLabel: Text {
        font: Typography.callout
        color: Theme.secondaryLabelColor
        elide: Text.ElideRight
        Layout.maximumWidth: 110
    }
    component Field: TextField {
        id: field
        sizeClass: "large"
        Layout.fillWidth: true
        Layout.minimumWidth: 60
        onAccepted: root.apply()
        // The shared TextField doesn't draw its placeholder.
        Text {
            anchors { fill: parent; leftMargin: field.leftPadding; rightMargin: field.rightPadding }
            visible: field.text === "" && field.preeditText === ""
            text: field.placeholderText
            font: field.font
            color: Theme.tertiaryLabelColor
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    contentItem: ColumnLayout {
        id: layout
        LayoutMirroring.enabled: Appearance.isRTL
        LayoutMirroring.childrenInherit: true
        spacing: 12

        Text {
            Layout.fillWidth: true
            text: root.single ? "Rename" : "Rename " + root.paths.length + " Items"
            font: Typography.title3SemiBold
            color: Theme.labelColor
            elide: Text.ElideRight
        }

        SegmentedControl {
            id: modes
            visible: !root.single
            Layout.fillWidth: true
            onSegmentSelected: (index) => {
                if (root.mode === index) return;
                root.mode = index;
                if (root.opened) root.focusFirstField();
            }
            Segment { text: "Replace Text" }
            Segment { text: "Add Text" }
            Segment { text: "Format" }
        }

        Field {
            id: nameField
            visible: root.single
            placeholderText: "Name"
        }

        // Replace Text
        RowLayout {
            visible: !root.single && root.mode === 0
            Layout.fillWidth: true
            spacing: 8
            FieldLabel { text: "Find" }
            Field { id: findField; placeholderText: "Text" }
            FieldLabel { text: "Replace with" }
            Field { id: replaceField; placeholderText: "Nothing" }
        }
        CheckBox {
            id: extensionBox
            visible: !root.single && root.mode === 0
            sizeClass: "small"
            text: "Also change extensions like .jpg"
        }

        // Add Text
        RowLayout {
            visible: !root.single && root.mode === 1
            Layout.fillWidth: true
            spacing: 8
            FieldLabel { text: "Before" }
            Field { id: prefixField; placeholderText: "Prefix" }
            FieldLabel { text: "After" }
            Field { id: suffixField; placeholderText: "Suffix" }
        }

        // Format
        RowLayout {
            visible: !root.single && root.mode === 2
            Layout.fillWidth: true
            spacing: 8
            FieldLabel { text: "Name" }
            Field { id: baseField; placeholderText: "Holiday " }
            FieldLabel { text: "Start at" }
            Field {
                id: startField
                Layout.fillWidth: false
                Layout.preferredWidth: 84
                text: "1"
                placeholderText: "001"
                inputMethodHints: Qt.ImhDigitsOnly
                validator: RegularExpressionValidator { regularExpression: /[0-9]{0,6}/ }
            }
        }

        // Before -> after
        Rectangle {
            visible: !root.single
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 60
            radius: Geometry.radiusSmall
            color: Theme.controlFill
            border.width: 1
            border.color: Theme.separatorColor

            ListView {
                id: preview
                anchors { fill: parent; margins: 6 }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.plan.rows
                QQC2.ScrollBar.vertical: ScrollBar {}

                delegate: Item {
                    id: line
                    required property var modelData
                    width: preview.width
                    height: 24 + (problemText.visible ? problemText.implicitHeight + 2 : 0)

                    RowLayout {
                        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 8; rightMargin: 12 }
                        height: 24
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            text: line.modelData.oldName
                            textFormat: Text.PlainText
                            font: Typography.callout
                            color: Theme.secondaryLabelColor
                            elide: Text.ElideMiddle
                        }
                        Icon {
                            name: Appearance.isRTL ? "arrow-left" : "arrow-right"
                            size: 12
                            color: Theme.tertiaryLabelColor
                            Layout.preferredWidth: 12
                            Layout.preferredHeight: 12
                        }
                        Text {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            text: line.modelData.newName
                            textFormat: Text.PlainText
                            font: Typography.callout
                            color: line.modelData.problem ? Theme.destructive
                                 : (line.modelData.changed ? Theme.labelColor : Theme.tertiaryLabelColor)
                            elide: Text.ElideMiddle
                        }
                    }
                    Text {
                        id: problemText
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 8; rightMargin: 12; bottomMargin: 2 }
                        visible: line.modelData.problem !== ""
                        text: line.modelData.problem
                        textFormat: Text.PlainText
                        font: Typography.subheadline
                        color: Theme.destructive
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                id: status
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                readonly property bool bad: root.failure !== "" || root.plan.problems > 0
                text: {
                    if (root.failure !== "") return root.failure;
                    if (root.single) return root.plan.rows.length > 0 ? root.plan.rows[0].problem : "";
                    if (root.plan.problems > 0) return root.plan.problems === 1 ? "1 name can’t be used" : root.plan.problems + " names can’t be used";
                    if (root.plan.changed === 0) return "No names change yet";
                    return root.plan.changed === 1 ? "1 item will be renamed" : root.plan.changed + " items will be renamed";
                }
                textFormat: Text.PlainText
                font: Typography.callout
                color: bad ? Theme.destructive : Theme.secondaryLabelColor
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Button {
                text: "Cancel"
                sizeClass: "pill"
                onClicked: root.close()
            }
            Button {
                text: "Rename"
                sizeClass: "pill"
                isDefault: true
                enabled: root.plan.ok
                onClicked: root.apply()
            }
        }
    }
}
