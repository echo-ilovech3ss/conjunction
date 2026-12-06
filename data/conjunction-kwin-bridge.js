// Conjunction KWin Script: Bridge window, minimized, appmenu, desktop, and macOS shortcut events to Conjunction Shell via D-Bus
// Compatible with KWin 6 / Wayland

// Only real application windows are reported: the shell's own layer-shell panels,
// popups, tooltips and the desktop would otherwise show up as a running app in the
// dock and hijack the menu bar.
function isAppWindow(win) {
    return !!win && (win.normalWindow || win.dialog) && !win.specialWindow && !win.skipTaskbar;
}

function sendAppMenu(win) {
    if (!isAppWindow(win)) return;
    var id = win.internalId ? win.internalId.toString() : "";
    var svc = win.applicationMenuServiceName || "";
    var path = win.applicationMenuObjectPath || "";
    if (!id || (!svc && !path)) return;
    callDBus(
        "org.conjunction.Shell",
        "/org/conjunction/Shell/WindowManager",
        "org.conjunction.Shell.WindowManager",
        "WindowAppMenuChanged",
        id, svc, path
    );
}

function sendWindowState(method, win) {
    if (!isAppWindow(win)) return;
    var appId = win.desktopFileName || win.resourceClass || win.appId || "";
    var title = win.caption || "";
    var id = win.internalId ? win.internalId.toString() : "";
    var pid = String(win.pid || 0);
    var isFs = Boolean(win.fullScreen);

    callDBus(
        "org.conjunction.Shell",
        "/org/conjunction/Shell/WindowManager",
        "org.conjunction.Shell.WindowManager",
        method,
        id, title, appId, pid, isFs
    );
    sendAppMenu(win);
}

function sendWindowRemoved(win) {
    if (!win) return;
    var id = win.internalId ? win.internalId.toString() : "";
    callDBus(
        "org.conjunction.Shell",
        "/org/conjunction/Shell/WindowManager",
        "org.conjunction.Shell.WindowManager",
        "WindowRemoved",
        id
    );
}

function connectWindowSignals(win) {
    if (!win) return;
    win.captionChanged.connect(function () {
        if (workspace.activeWindow === win) {
            sendWindowState("WindowActivated", win);
        } else {
            sendWindowState("WindowAdded", win);
        }
    });
    win.fullScreenChanged.connect(function () {
        sendWindowState("WindowActivated", win);
    });
    if (win.applicationMenuChanged) {
        win.applicationMenuChanged.connect(function () {
            sendAppMenu(win);
        });
    }
    win.minimizedChanged.connect(function () {
        var id = win.internalId ? win.internalId.toString() : "";
        var title = win.caption || "";
        var appId = win.desktopFileName || win.resourceClass || win.appId || "";
        callDBus(
            "org.conjunction.Shell",
            "/org/conjunction/Shell/WindowManager",
            "org.conjunction.Shell.WindowManager",
            "WindowMinimizedChanged",
            id, title, appId, Boolean(win.minimized)
        );
    });
}

if (typeof workspace !== "undefined") {
    workspace.windowAdded.connect(function (win) {
        connectWindowSignals(win);
        sendWindowState("WindowAdded", win);
    });
    workspace.windowRemoved.connect(sendWindowRemoved);
    workspace.windowActivated.connect(function (win) {
        sendWindowState("WindowActivated", win);
    });

    var allWins = workspace.windowList();
    for (var i = 0; i < allWins.length; ++i) {
        connectWindowSignals(allWins[i]);
    }
    resyncShell();
}

// Re-send every app window plus the active one. Called on load, and by conj-shelld at
// startup (through the shortcut below) so a restarted shell learns what is open.
function resyncShell() {
    if (typeof workspace === "undefined") return;
    var wins = workspace.windowList();
    for (var i = 0; i < wins.length; ++i) {
        sendWindowState("WindowAdded", wins[i]);
    }
    if (workspace.activeWindow) {
        sendWindowState("WindowActivated", workspace.activeWindow);
    }
}

function findWindow(internalId) {
    var wins = workspace.windowList();
    for (var i = 0; i < wins.length; ++i) {
        if (wins[i].internalId && wins[i].internalId.toString() === internalId) return wins[i];
    }
    return null;
}

// conj-shelld queues "verb:internalId" commands (dock clicks, Window menu, close
// buttons) and pokes this shortcut; fetch them and apply them to the KWin windows.
function runShellCommands() {
    callDBus(
        "org.conjunction.Shell",
        "/org/conjunction/Shell/WindowManager",
        "org.conjunction.Shell.WindowManager",
        "TakePendingCommands",
        function (cmds) {
            if (!cmds) return;
            for (var i = 0; i < cmds.length; ++i) {
                var sep = cmds[i].indexOf(":");
                if (sep < 0) continue;
                var verb = cmds[i].substring(0, sep);
                var win = findWindow(cmds[i].substring(sep + 1));
                if (!win) continue;
                if (verb === "activate" || verb === "unminimize") {
                    win.minimized = false;
                    workspace.activeWindow = win;
                } else if (verb === "minimize") {
                    win.minimized = true;
                } else if (verb === "close") {
                    win.closeWindow();
                } else if (verb === "zoom") {
                    win.setMaximize(!(win.maximizeMode === 3), !(win.maximizeMode === 3));
                }
            }
        }
    );
}

function callShell(method) {
    callDBus("org.conjunction.Settings", "/org/conjunction/Settings", "org.conjunction.Settings", method);
}

if (typeof registerShortcut === "function") {
    registerShortcut("ConjunctionShellResync", "Conjunction Shell Resync (internal)", "", resyncShell);
    registerShortcut("ConjunctionBridgeCommand", "Conjunction Shell Command (internal)", "", runShellCommands);

    // Quick Search (Spotlight): Meta+Space and Ctrl+Space
    registerShortcut("ConjunctionQuickSearch", "Conjunction Quick Search", "Meta+Space", function () {
        callShell("toggleSpotlight");
    });
    registerShortcut("ConjunctionQuickSearchAlt", "Conjunction Quick Search (Ctrl+Space)", "Ctrl+Space", function () {
        callShell("toggleSpotlight");
    });

    // Mission Control: Ctrl+Up and F3
    registerShortcut("ConjunctionMissionControl", "Conjunction Mission Control", "Ctrl+Up", function () {
        callShell("toggleOverview");
    });
    registerShortcut("ConjunctionMissionControlF3", "Conjunction Mission Control (F3)", "F3", function () {
        callShell("toggleOverview");
    });

    // Spaces switching: Ctrl+Left / Ctrl+Right
    registerShortcut("ConjunctionSpaceLeft", "Switch Space Left", "Ctrl+Left", function () {
        if (workspace.desktops && workspace.currentDesktop) {
            var idx = workspace.desktops.indexOf(workspace.currentDesktop);
            if (idx > 0) workspace.currentDesktop = workspace.desktops[idx - 1];
        }
    });
    registerShortcut("ConjunctionSpaceRight", "Switch Space Right", "Ctrl+Right", function () {
        if (workspace.desktops && workspace.currentDesktop) {
            var idx = workspace.desktops.indexOf(workspace.currentDesktop);
            if (idx >= 0 && idx + 1 < workspace.desktops.length) workspace.currentDesktop = workspace.desktops[idx + 1];
        }
    });

    // macOS window & app lifecycle shortcuts
    registerShortcut("ConjunctionAppSwitcher", "Conjunction App Switcher", "Meta+Tab", function () {
        callShell("showAppSwitcher");
    });
    registerShortcut("ConjunctionQuitApp", "Quit Active Application", "Meta+Q", function () {
        if (workspace.activeWindow && isAppWindow(workspace.activeWindow)) {
            workspace.activeWindow.closeWindow();
        }
    });
    registerShortcut("ConjunctionCloseWindow", "Close Active Window", "Meta+W", function () {
        if (workspace.activeWindow && isAppWindow(workspace.activeWindow)) {
            workspace.activeWindow.closeWindow();
        }
    });
    registerShortcut("ConjunctionMinimizeWindow", "Minimize Active Window", "Meta+M", function () {
        if (workspace.activeWindow && isAppWindow(workspace.activeWindow)) {
            workspace.activeWindow.minimized = true;
        }
    });
    registerShortcut("ConjunctionHideWindow", "Hide Active Application", "Meta+H", function () {
        if (workspace.activeWindow && isAppWindow(workspace.activeWindow)) {
            workspace.activeWindow.minimized = true;
        }
    });
    registerShortcut("ConjunctionForceQuit", "Force Quit Applications", "Meta+Alt+Esc", function () {
        callShell("toggleForceQuit");
    });
    registerShortcut("ConjunctionScreenshotFull", "Capture Fullscreen Screenshot", "Meta+Shift+3", function () {
        callDBus("org.conjunction.Settings", "/org/conjunction/Settings", "org.conjunction.Settings", "captureScreenshot", "fullscreen");
    });
    registerShortcut("ConjunctionScreenshotRegion", "Capture Region Screenshot", "Meta+Shift+4", function () {
        callDBus("org.conjunction.Settings", "/org/conjunction/Settings", "org.conjunction.Settings", "captureScreenshot", "region");
    });
}
