pragma Singleton
import QtQuick

QtObject {
    id: root

    // Material Symbols Rounded ligatures (SPEC §2.4 & §2.9)
    readonly property var materialMap: ({
        "check": "check",
        "close": "close",
        "settings": "settings",
        "search": "search",
        "warning": "warning",
        "arrow-left": "arrow_back",
        "arrow-right": "arrow_forward",
        "chevron-left": "chevron_left",
        "chevron-right": "chevron_right",
        "chevron-down": "expand_more",
        "chevron-up": "expand_less",
        "refresh": "refresh",
        "copy": "content_copy",
        "wifi": "wifi",
        "wifi-off": "wifi_off",
        "bluetooth": "bluetooth",
        "bluetooth-disabled": "bluetooth_disabled",
        "volume": "volume_up",
        "volume-mute": "volume_off",
        "brightness": "brightness_6",
        "sun": "light_mode",
        "moon": "dark_mode",
        "bell": "notifications",
        "bell-off": "notifications_off",
        "folder": "folder",
        "folder-open": "folder_open",
        "file": "description",
        "image": "image",
        "apps": "apps",
        "grid": "grid_view",
        "list": "view_list",
        "column": "view_column",
        "gallery": "view_carousel",
        "eject": "eject",
        "trash": "delete",
        "trash-full": "delete_forever",
        "plus": "add",
        "minus": "remove",
        "more": "more_horiz",
        "info": "info",
        "tag": "label",
        "sidebar": "dock_to_right",
        "terminal": "terminal",
        "lock": "lock",
        "shield": "shield",
        "key": "key",
        "keyboard": "keyboard",
        "mouse": "mouse",
        "trackpad": "touch_app",
        "display": "desktop_windows",
        "battery": "battery_full",
        "network": "lan",
        "vpn": "vpn_lock",
        "user": "account_circle",
        "printer": "print",
        "sound": "graphic_eq",
        "focus": "do_not_disturb_on",
        "share": "ios_share",
        "nearby": "sensors",
        "mirror": "cast",
        "stage": "space_dashboard",
        "play": "play_arrow",
        "pause": "pause",
        "prev": "skip_previous",
        "next": "skip_next",
        "note": "sticky_note_2",
        "rotate-left": "rotate_left",
        "edit": "edit",
        "desktop": "wallpaper",
        "home": "home",
        "music": "music_note",
        "video": "movie",
        "computer": "computer",
        "folder-add": "create_new_folder",
        "panel-right": "right_panel_open",
        "download": "download",
        "applications": "apps",
        "drive": "hard_drive",
        "sliders": "tune",
        "spotlight": "search",
        "screenshot": "screenshot_monitor"
    })

    // Phosphor SVG fallback icon names in data/icons/phosphor/ (SPEC §2.9)
    readonly property var phosphorMap: ({
        "eject": "eject",
        "sidebar": "sidebar-simple",
        "terminal": "terminal-window",
        "utilities-terminal": "terminal-window",
        "settings": "gear",
        "preferences-system": "gear",
        "sun": "sun",
        "moon": "moon",
        "focus": "moon",
        "nearby": "share-network",
        "stage": "layout",
        "window": "app-window",
        "browsers": "browsers",
        "command": "command",
        "corners-out": "corners-out",
        "squares-four": "squares-four",
        "hard-drive": "hard-drive",
        "sliders": "sliders",
        "layout": "layout"
    })

    function preferPhosphorFallback(name) {
        return name === "terminal" || name === "utilities-terminal"
            || name === "settings" || name === "preferences-system"
            || name === "sun" || name === "moon" || name === "focus"
            || name === "nearby" || name === "stage";
    }

    // Built-in SVG vector paths for zero-dependency fallback
    readonly property var pathMap: ({
        "check": "M9 16.17L4.83 12l-1.42 1.41L9 19 21 7l-1.41-1.41z",
        "close": "M19 6.41L17.59 5 12 10.59 6.41 5 5 6.41 10.59 12 5 17.59 6.41 19 12 13.41 17.59 19 19 17.59 13.41 12z",
        "settings": "M19.14 12.94c.04-.3.06-.61.06-.94 0-.32-.02-.64-.07-.94l2.03-1.58c.18-.14.23-.41.12-.61l-1.92-3.32c-.12-.22-.37-.29-.59-.22l-2.39.96c-.5-.38-1.03-.7-1.62-.94l-.36-2.54c-.04-.24-.24-.41-.48-.41h-3.84c-.24 0-.43.17-.47.41l-.36 2.54c-.59.24-1.13.57-1.62.94l-2.39-.96c-.22-.08-.47 0-.59.22L2.74 8.87c-.12.21-.08.47.12.61l2.03 1.58c-.05.3-.09.63-.09.94s.02.64.07.94l-2.03 1.58c-.18.14-.23.41-.12.61l1.92 3.32c.12.22.37.29.59.22l2.39-.96c.5.38 1.03.7 1.62.94l.36 2.54c.05.24.24.41.48.41h3.84c.24 0 .44-.17.47-.41l.36-2.54c.59-.24 1.13-.56 1.62-.94l2.39.96c.22.08.47 0 .59-.22l1.92-3.32c.12-.22.07-.47-.12-.61l-2.01-1.58zM12 15.6c-1.98 0-3.6-1.62-3.6-3.6s1.62-3.6 3.6-3.6 3.6 1.62 3.6 3.6-1.62 3.6-3.6 3.6z",
        "search": "M15.5 14h-.79l-.28-.27A6.471 6.471 0 0 0 16 9.5 6.5 6.5 0 1 0 9.5 16c1.61 0 3.09-.59 4.23-1.57l.27.28v.79l5 4.99L20.49 19l-4.99-5zm-6 0C7.01 14 5 11.99 5 9.5S7.01 5 9.5 5 14 7.01 14 9.5 11.99 14 9.5 14z",
        "warning": "M1 21h22L12 2 1 21zm12-3h-2v-2h2v2zm0-4h-2v-4h2v4z",
        "arrow-left": "M20 11H7.83l5.59-5.59L12 4l-8 8 8 8 1.41-1.41L7.83 13H20v-2z",
        "arrow-right": "M12 4l-1.41 1.41L16.17 11H4v2h12.17l-5.58 5.59L12 20l8-8z",
        "refresh": "M17.65 6.35A7.958 7.958 0 0 0 12 4c-4.42 0-7.99 3.58-7.99 8s3.57 8 7.99 8c3.73 0 6.84-2.55 7.73-6h-2.08A5.99 5.99 0 0 1 12 18c-3.31 0-6-2.69-6-6s2.69-6 6-6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z",
        "copy": "M16 1H4c-1.1 0-2 .9-2 2v14h2V3h12V1zm3 4H8c-1.1 0-2 .9-2 2v14c0 1.1.9 2 2 2h11c1.1 0 2-.9 2-2V7c0-1.1-.9-2-2-2zm0 16H8V7h11v14z",
        "sidebar": "M3 5v14h18V5H3zm6 12H5V7h4v10zm10 0h-8V7h8v10z",
        "eject": "M5 17h14v2H5zm7-12L5.33 15h13.34z",
        "plus": "M19 13h-6v6h-2v-6H5v-2h6V5h2v6h6v2z",
        "info": "M12 2C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zm1 15h-2v-6h2v6zm0-8h-2V7h2v2z"
    })

    function getMaterialGlyph(name) {
        var xdgFallback = ({
            "applications": "\ue5c3",
            "application-x-executable": "\ue5c3",
            "dialog-information": "\ue88e",
            "globe": "\ue80b",
            "utilities-terminal": "\ueb8e",
            "system-file-manager": "\ue2c7",
            "preferences-desktop": "\ue8b8",
            "system-search": "\ue8b6",
            "go-previous": "\ue5c4",
            "go-next": "\ue5c8",
            "media-eject": "\ue8fb",
            "folder-new": "\ue2cc",
            "document-properties": "\ue88e"
        });
        return materialMap[name] || xdgFallback[name] || "";
    }

    function getPhosphorUrl(name, bold) {
        var ph = phosphorMap[name];
        if (!ph) return "";
        var suffix = bold ? "-bold.svg" : ".svg";
        return "/usr/share/conjunction/icons/phosphor/" + ph + suffix;
    }

    function getPath(name) {
        return pathMap[name] || "";
    }
}
