import QtQuick
import Conjunction.Design
import Conjunction.Controls as Controls

Controls.Button {
    id: button
    property string description: ""
    sizeClass: "large"
    Accessible.description: description

    // Plain Rectangle background so buttons always render cleanly on both GPU and software backends.
    background: Rectangle {
        radius: button.height * 0.5
        color: {
            if (!button.enabled) return Theme.controlFill;
            if (button.isDestructive) {
                if (button.down) return Qt.darker(Theme.destructive, 1.15);
                if (button.hovered) return Theme.destructiveHover;
                return Theme.destructive;
            }
            if (button.isDefault) {
                if (button.down) return Theme.accentPressed;
                if (button.hovered) return Theme.accentHover;
                return Theme.accent;
            }
            if (button.down) return Theme.controlFillPressed;
            if (button.hovered) return Theme.controlFillHover;
            return Theme.isDark ? Qt.rgba(1, 1, 1, 0.08) : "#FFFFFF";
        }
        border.color: {
            if (Appearance.shouldIncreaseContrast) return Theme.highContrastBorderColor;
            if (button.isDefault || button.isDestructive) return "transparent";
            return Theme.separatorColor;
        }
        border.width: (button.isDefault || button.isDestructive) && !Appearance.shouldIncreaseContrast ? 0 : 1
    }

    KeyRing { control: button; radius: height / 2 }
}
