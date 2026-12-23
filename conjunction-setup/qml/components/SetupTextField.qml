import QtQuick
import Conjunction.Design
import Conjunction.Controls as Controls

Controls.TextField {
    id: field
    sizeClass: "extraLarge"
    font: Typography.title3
    leftPadding: 12
    rightPadding: 12

    // Plain Rectangle background so input fields always render cleanly on both GPU and software backends.
    background: Rectangle {
        radius: 10
        color: field.enabled ? (Theme.isDark ? Qt.rgba(1, 1, 1, 0.06) : "#FFFFFF") : Theme.controlFill
        border.color: {
            if (field.isError) return Theme.destructive;
            if (field.activeFocus) return Theme.accent;
            return Theme.separatorColor;
        }
        border.width: field.activeFocus || field.isError ? 2 : 1
    }
}
