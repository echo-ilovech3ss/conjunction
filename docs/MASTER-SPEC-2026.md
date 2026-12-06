# Conjunction OS — Master Engineering & Design Specification (2026)

> **Purpose:** Single source of truth for achieving **maximum Windows compatibility** and **authentic macOS 27 ("Golden Gate") Liquid Glass look, feel, and motion** on **Conjunction OS (Fedora 45 Kinoite `bootc`, multi-arch `x86_64` + `aarch64`)**.
>
> **Designed for zero-drift handoff:** Every requirement below specifies exact file paths, symbols, D-Bus signatures, GLSL/QML/CSS contracts, **DO** rules, **DO NOT** guardrails, live-VM deploy commands, and objective pass/fail verification criteria so any engineer or model (Neon or Hydrogen) can resume from `docs/EXECUTION-MATRIX.md` / `docs/EXECUTION-MATRIX.csv` without ever going off-spec or breaking working features.

---

## 0. Prime Directives & Non-Negotiable Guardrails ("DO NOT" Laws)

Violating ANY rule below is an immediate failure. Always verify against these laws before every edit and commit:

| # | Rule | Why It Exists (Verified Failure Mode) |
|---|---|---|
| **L01** | **ONLY edit inside `C:\Users\Way4U\Coding-projects\conjunction\`.** NEVER edit files in the outer `C:\Users\Way4U\Coding-projects\` root. | The outer folder is a stale Arch clone at `dbc2087`. Editing or creating worktrees there silently diverges from the real Fedora 45 bootc repo. |
| **L02** | **Clean-room legal compliance is absolute.** ZERO proprietary Apple assets, ZERO SF Pro / SF Mono / SF Symbols fonts, ZERO Apple logos/bitmaps, ZERO macOS trademark strings (`Finder`, `AirDrop`, `Apple`, `Spotlight` branding in user-facing brand marks — use `Files`, `Nearby Share`, `Conjunction`, `Quick Search`), ZERO Hackintosh reverse-engineering. | Protects the project legally and is enforced by `docs/design/SPEC.md §7` and `os/ASSETS-LICENSES.md`. |
| **L03** | **NEVER use raw `QVariant` in Qt D-Bus `Q_SIGNALS` or `QDBusConnection::connect` slots.** Always use `QDBusVariant` for D-Bus `v` parameters (`void SettingChanged(const QString &key, const QDBusVariant &value)`). | Qt6 `QtDBus` silently refuses to deliver/match `(sv)` signals when typed as `QVariant`. This single bug broke live Dark/Light/Accessibility syncing in `LiquidGlassEffect`, `MotionEffect`, `GlassDecoration`, `SettingsManager`, and `ThemeBridge`. |
| **L04** | **NEVER use `QSettings::beginGroup("General")` when writing KDE/XDG INI files (`~/.config/kdeglobals`).** | `QSettings` escapes `"General"` as `[%General]`, which KConfig/Plasma/Qt completely ignore — causing Dark titlebars with blinding Light app interiors. Use KConfig or a clean INI writer (or top-level `QSettings` keys without `beginGroup`). |
| **L05** | **NEVER call `QColor::name()` for translucent colors in Qt Stylesheets (QSS).** Always serialize RGBA as `rgba(r, g, b, a)`. | `QColor(255, 255, 255, 25).name()` strips alpha and outputs `#ffffff` (solid blinding white!), which caused the harsh white horizontal bars in `conjunction-terminal`. |
| **L06** | **NEVER declare a QML `Window` inside an `Item` root.** Keep `ShellWindow.qml` root as `QtObject` with `property list<QtObject> shellObjects`. | Since Qt 6.7, a `Window` inside a windowless `Item` never maps on Wayland (completely black desktop). |
| **L07** | **NEVER destroy a QML delegate before running its click action.** Run the action FIRST (or capture callbacks/arguments to local variables), THEN call `closeMenus()`. | Calling `closeMenus()` first destroys the `Repeater` delegate and throws `ReferenceError: ShellState is not defined`, causing every menu item to silently fail. |
| **L08** | **NEVER call `LayerShellQt::Window::get(w)` after a window is shown.** Every LayerShell window MUST start with `visible: false`, bind LayerShell in `Component.onCompleted`, and ONLY THEN set `visible = Qt.binding(...)`. | Binding LayerShell after `show()` creates a normal `xdg-toplevel` floating in the middle of the screen. |
| **L09** | **NEVER pass `uint` from KWin JS `callDBus()` to a C++ `uint` slot.** Pass strings (`String(win.pid || 0)`) and parse in C++. | KWin JS numbers serialize as `int`/`double`, which never match Qt D-Bus `uint` signatures. |
| **L10** | **NEVER try to publish a D-Bus service from a KWin JS script.** Use the proven PR #3 command channel: queue verbs in `WindowManager`, poke `org.kde.kglobalaccel /component/kwin invokeShortcut ConjunctionBridgeCommand`, and pull via `TakePendingCommands`. | KWin scripts cannot own D-Bus names; direct calls from shell to non-existent KWin script services always fail silently. |
| **L11** | **NEVER leave `TopBar` or `Dock` LayerShell windows with `KeyboardInteractivityOnDemand`.** Keep them `KeyboardInteractivityNone`. | `OnDemand` steals focus on click, turning active window traffic lights grey and breaking active-app menu tracking. |
| **L12** | **NEVER put fake/no-op stubs in Control Center, Menus, Settings, or Windows Compat.** If a system capability is unavailable in a VM (e.g., no Wi-Fi radio or backlight hardware), query the real backend (`nmcli`, `wpctl`, `bluetoothctl`, `brightnessctl`, MPRIS2) and display truthful state (e.g., `"Ethernet"` / `"Unavailable"`), never hardcoded `"Conjunction-5G"` or fake buttons. | Owner explicitly audits live in the VM by clicking every control. |
| **L13** | **NEVER write CRLF into Linux scripts, QML, TOML, desktop files, KWin scripts, systemd units, or Containerfiles.** Respect `.gitattributes` and strip `\r` when pushing to WSL/VM. | CRLF breaks shebangs (`#!/usr/bin/env bash\r`), KWin metadata JSON, and systemd units. |
| **L14** | **NEVER pass unquoted pipes `|` inside `wsl.exe ... bash -c '...'` from PowerShell.** Pipe LF-normalized here-strings via `(@' ... '@).Replace("`r`n","`n") | wsl.exe -d Ubuntu -- bash -s` or run `.sh` scripts. | PowerShell strips quotes when invoking native executables, breaking bash pipelines. |
| **L15** | **NEVER iterate by waiting for full CI ISO builds.** Use the live Fedora 45 KVM/VirGL VM + `cjbuild` Fedora 45 container (~10-15s build+deploy loop). Every live patch MUST ALSO be committed cleanly into `conjunction/` source files so the next bootc image / ISO contains it permanently. | Owner hates 2-hour ISO waits; transient `bootc usr-overlay` edits vanish on reboot unless backed by repo commits. |
| **L16** | **NEVER run `bootc container lint` dirty.** Any file added to `/var` or `/tmp` in `os/Containerfile` MUST either be cleaned before lint or registered in `/usr/lib/tmpfiles.d/`. Every `os/Containerfile` edit MUST preserve multi-arch (`x86_64` AND `aarch64`) builds. | `bootc container lint --fatal-warnings` fails CI on unregistered `/var` paths or leftover `/tmp` caches. |
| **L17** | **NEVER regress PR #2 or PR #3 guarantees:** sealed `.app` Wine bundles keep writable prefixes outside the bundle (`~/.local/share/conjunction/wine/`); bare `.exe`/`.msi` double-clicks work with quarantine prompt; no `pacman` calls; Dock has 3 sections (pinned | recent max 3 | minimized+volumes+bin) + drag-and-drop; `FocusStealingPreventionLevel=0`. | Hard-won fixes already merged to `main` (`c5742f5`, `f85ec62`). |
| **L18** | **NEVER claim an item is `VERIFIED_VM` without running the test command AND inspecting a real screenshot or command stdout proving it works.** | Enforces [[mistake_overclaim_verification]]. |
| **L19** | **NEVER leave stale `conj-shelld` / `kwin` / `conjunction-*` overflow errors.** Run `--audit-overflow` on modified QML apps and `cargo test --workspace --locked` on Rust changes + `pytest tests/ -q` on Python changes before final PR. | Prevents regressions in CI's automated checks. |
| **L20** | **Quota discipline (explicit user directive):** If delegating to subagents, NEVER spawn Neon (`inherit`/`pro`) subagents — use `Model: "flash"` (Hydrogen) or work directly in the main session. | User explicitly requested sparing Neon quota. |

---

## 1. Live GPU-Accelerated Fedora 45 VM & Fast Build Loop (`INFRA`)

### 1.1 Hardware & WSL2 VirGL GPU Acceleration
Host hardware: **NVIDIA GeForce RTX 5060 Ti (16 GB)** + WSL2 `/dev/dxg` + Mesa `d3d12_dri.so` + `libvirglrenderer1` + `qemu-system-gui` (`sdl,gl=on`) + WSLg (`DISPLAY=:0`, `WAYLAND_DISPLAY=wayland-0`).

**Verified Working QEMU GPU Flags:**
```bash
GALLIUM_DRIVER=d3d12 \
MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA \
DISPLAY=:0 \
WAYLAND_DISPLAY=wayland-0 \
XDG_RUNTIME_DIR=/run/user/0 \
qemu-system-x86_64 \
  -enable-kvm -cpu host -smp 4 -m 6144 -machine q35 \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
  -drive if=pflash,format=raw,file="$D/OVMF_VARS.fd" \
  -drive file="$DISK",if=virtio,format=raw,cache=unsafe \
  -device virtio-vga-gl,xres=1440,yres=900 \
  -display sdl,gl=on \
  -vnc 127.0.0.1:1 \
  -device qemu-xhci -device usb-tablet \
  -device intel-hda -device hda-duplex \
  -nic user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:2222-:22 \
  -qmp unix:"$D/qmp.sock",server,nowait \
  -serial file:"$D/serial.log" \
  -pidfile "$D/vm.pid"
```
*Note on daemonization & display:* Do NOT pass `-daemonize` with `-display sdl,gl=on` (fork breaks EGL/SDL contexts); run detached via `nohup ... >/root/cj-vm/qemu.log 2>&1 </dev/null &` and record `$! > "$D/vm.pid"` (or `-pidfile`).

**Verification requirements inside guest:**
1. `glxinfo -B` / `eglinfo -B` shows **`virgl` hardware renderer** (NOT `llvmpipe`!).
2. `journalctl -b _UID=1000 | grep -iE 'kwin.*opengl|virgl|gl_renderer'` confirms KWin OpenGL ES/Core compositing on VirGL.
3. Screenshot capture works reliably (test QMP `screendump`; if `virtio-vga-gl` produces blank PPM on QMP `screendump` with `sdl,gl=on`, add an automatic guest fallback using `spectacle -b -n -o /tmp/shot.png` via `tester@` Wayland session or `kwin` D-Bus `org.kde.KWin.ScreenShot2`!).
4. Live viewing works BOTH via native WSLg QEMU window AND noVNC (`http://localhost:6080/vnc.html`, or if QEMU VNC doesn't mirror VirGL scanouts, start `krdp`/`wayvnc` or document WSLg window).
5. Audio device (`intel-hda` + `hda-duplex`) is attached so PipeWire has a real audio sink and Control Center / Settings volume controls actually change real sink volume!

### 1.2 Base Image Upgrade (Bake PR #3 into VM Disk)
- Before GPU reboot, run `bootc switch ghcr.io/echo-ilovech3ss/conjunction:latest` (or verify current image digest matches `f85ec62`) inside the VM so PR #3 (`f85ec62`) is persisted on disk and survives reboots!
- Preserve `/etc/systemd/system/multi-user.target.wants/sshd.service` and `/etc/plasmalogin.conf.d/` and `/etc/plasma-setup-done` across bootc upgrade (they live in `/etc`, which bootc 3-way merges automatically!).

### 1.3 Fast Multi-Component Build Container (`cjbuild`)
Upgrade `/tmp/buildbox.sh` (and commit a reproducible copy at `scripts/dev-vm-loop.sh`) so `cjbuild` (`registry.fedoraproject.org/fedora:45`) has ALL build dependencies from `os/Containerfile` Stage 1:
- `cmake`, `ninja-build`, `gcc-c++`, `extra-cmake-modules`
- `qt6-qtbase-devel`, `qt6-qtbase-private-devel`, `qt6-qtdeclarative-devel`, `qt6-qtsvg-devel`, `qt6-qtshadertools-devel`
- `kf6-kio-devel`, `kf6-kconfig-devel`, `kf6-solid-devel`, `kf6-networkmanager-qt-devel`, `libkscreen-devel`, `kf6-kparts-devel`, `kf6-kxmlgui-devel`, `kf6-kcoreaddons-devel`, `kf6-ki18n-devel`, `kf6-kwindowsystem-devel`
- `kdecoration-devel`, `kwin-devel`, `libdrm-devel`, `layer-shell-qt-devel`, `libepoxy-devel`
- `cargo`, `rust` (for building updated `conj-open`, `conj-bundle`, `conj-appd`, `conj-appctl`, `conj-sysd`, `application` targeting Fedora 45 glibc!).

Subcommands supported by `buildbox.sh`:
- `build-design` → compiles `.qsb` shaders (`liquid_glass.frag.qsb`, `glass_blur_*.qsb`, etc.) + installs to `/usr/share/conjunction/qml`
- `build-kwin` → builds `conjunctionglass.so`, `conjunctionmotion.so`, `org.conjunction.glass.so` (~8s!)
- `build-shelld` → builds `conj-shelld` (~8s!)
- `build-files` → builds `conjunction-files`
- `build-settings` → builds `conjunction-settings`
- `build-terminal` → builds `conjunction-terminal`
- `build-rust` → builds `conj-open`, `conj-bundle`, `conj-appd`, `conj-appctl`, `conj-sysd`, `application`
- `deploy-all` → pushes all rebuilt artifacts into VM `bootc usr-overlay`, reloads KWin (`qdbus-qt6 org.kde.KWin /KWin reconfigure`), restarts `conj-shelld`, and captures verification screenshot.

---

## 2. True Compositor Liquid Glass, Motion & Mission Control (`GLASS`, `MOT`)

### 2.1 Fix D-Bus `SettingChanged` Signal Globally (`GLASS-01`)
- **`conj-shelld/src/shell_state.h` & `shell_state.cpp`**:
  - Change signal signature from `void SettingChanged(const QString &key, const QVariant &value);` to:
    `void SettingChanged(const QString &key, const QDBusVariant &value);`
  - Emit `Q_EMIT SettingChanged(key, QDBusVariant(val));` in `ShellState::saveSetting()`.
- **Update ALL 6 consumers** to connect and accept `(QString, QDBusVariant)` and unwrap via `value.variant()`:
  1. `kwin/effects/liquidglass/liquidglass_effect.h/.cpp`
  2. `kwin/effects/motion/motion_effect.h/.cpp`
  3. `kwin/decoration/glassdecoration.h/.cpp`
  4. `conjunction-settings/src/settings_manager.h/.cpp`
  5. `conjunction-terminal/src/theme_bridge.h/.cpp`
  6. `conjunction-files/src/main.cpp` (NEW live `ThemeWatcher` helper!)
- **Verification:** `qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.SetSetting appearance.mode light` MUST instantaneously switch TopBar, Dock, KWin `GlassDecoration` titlebars, KWin `LiquidGlassEffect`, `conjunction-files`, `conjunction-settings`, `conjunction-terminal`, Qt/KDE apps, and GTK apps from Dark → Light and back to Dark with ZERO restarts!

### 2.2 True Wayland Compositor Liquid Glass Region Protocol (`GLASS-02`, `GLASS-03`, `GLASS-04`)
**Root Problem Identified:**
1. `conjunction-design/shaders/liquid_glass.frag` painted an OPAQUE (`outAlpha = 1.0`) synthetic grey gradient whenever `hasLiveBackdrop == 0` (always true in Wayland LayerShell mode!), completely hiding KWin's real backdrop blur/refraction behind it.
2. `kwin/effects/liquidglass/liquidglass_effect.cpp` skipped any `conj-shelld` window `>= 900x380` (skipping `lsOverlayWindow` Control Center, Spotlight, Notification Center, App Launcher AND `lsTopBarWindow` whenever a menu opened!) and blurred the ENTIRE bounding box of `lsDockWindow` (including empty transparent air above the dock capsule!).

**Exact Architecture to Implement:**
1. **D-Bus Region Registry on `LiquidGlassEffect`** (or read from `org.conjunction.Shell` / KWin's `EffectWindow` + a tiny D-Bus object `/org/conjunction/KWin/LiquidGlass` registered by `LiquidGlassEffect` on session bus under `org.kde.KWin` — NOTE: C++ KWin plugins CAN register objects on `QDBusConnection::sessionBus()` cleanly; only JS scripts cannot!):
   - Method `SetRegions(QString windowTag, QString jsonRects)`:
     - Each rect entry: `{"x": float, "y": float, "w": float, "h": float, "radius": float, "clear": bool, "tint": "#AARRGGBB"}` in screen logical coordinates (or window-local coordinates relative to `w->frameGeometry().topLeft()`!).
     - Window matching by tag (`"topbar"`, `"dock"`, `"overlay"`, or window class `conjunction-files` / `conjunction-settings`).
     - Fallback when no custom regions registered:
       - Menus / popups → `frameGeometry()`, `r = 12.0`, `Regular`
       - Decorated windows (`hasDecoration() && decorationHasAlpha()`) → titlebar strip `headerH`, `r = 16.0`, `Regular` (rounded TOP corners only — NOT bottom corners of the titlebar!).
       - Windows with `KWindowEffects::enableBlurBehind` (`WindowForceBlurRole` / Wayland blur region) → blur region rect, `r = 16.0`, `Regular`.
   - **`LiquidGlassEffect::drawWindow()`**:
     - For a window with registered regions, iterate over EVERY visible region rect and call `renderBackdropGlass(...)` for EACH capsule/panel/menu/sidebar independently!
     - **CRITICAL:** Fix `LiquidGlassEffect::kLiquidGlassFragmentShader` corner mask for **titlebars** (round top-left & top-right `16 pt`, keep bottom-left & bottom-right square `0 pt` where titlebar meets window client area so there are NO ugly triangular notches at the bottom corners of titlebars!). Add uniform `u_topOnlyCorners` (`0` = all 4 corners, `1` = top corners only, `2` = left corners only for sidebars).
     - Fix `LiquidGlassEffect` multi-FBO / scissor hygiene: restore GL viewport, scissor, active texture, and blend state cleanly after `renderBackdropGlass` so KWin never suffers stale GL state on VirGL!
     - Ensure `renderBackdropGlass` clamps `capRect` cleanly at screen edges (no black bleed at top of screen for Menu Bar or bottom of screen for Dock: mirror/clamp edge texels cleanly!).
2. **`GlassSurface.qml` & `liquid_glass.frag` Dual-Mode Compositing**:
   - Add property `property bool compositorGlass: (typeof ShellState !== "undefined" && ShellState.layerShellMode && backdropItem === null)` (and allow explicit opt-in from `SettingsSidebar` / `FilesSidebar`).
   - When `compositorGlass == true` (Wayland live desktop, NOT `--composite` screenshot mode):
     - `GlassSurface` automatically reports its mapped window-local rect, `cornerRadius`, `isClear`, `tintColor`, and visibility to `ShellState.registerGlassRegion(...)` (debounced on geometry/visibility change) which forwards to KWin's `LiquidGlassEffect`!
     - `liquid_glass.frag` gets a mode flag `u_extra.x`:
       - `1.0` = QML live `backdropItem` (composite mode — unchanged, passes all existing tests!)
       - `2.0` = **Compositor Glass Overlay mode**: KWin ALREADY rendered the blurred + refracted + tone-mapped backdrop behind this exact shape! QML renders ONLY the crisp anti-aliased **directional specular rim highlight (`0.5–1.0 pt` luminous top/bottom glass edge) + ultra-subtle depth glaze (`alpha 0.04–0.12`) + optional tint + `highContrast` border** with premultiplied alpha so KWin's REAL refracted wallpaper & moving windows shine right through with crystal-clear Liquid Glass depth!
       - `0.0` = Standalone fallback (when no backdropItem and no compositorGlass, e.g. standalone app tests): translucent calibrated gradient (`alpha 0.88` instead of flat opaque slab).
   - **macOS 27 Golden Gate Calibration:** Remember the user's explicit reference to macOS 27 (WWDC 2026) — slightly reduced raw muddiness, crisper luminous glass rim, stronger contrast legibility (`MaxLumaSDR` clamping preserved), brighter crisp app icons over glass!

### 2.3 Fix KWin `MotionEffect` & Smooth 60 FPS Animations (`MOT-01`..`MOT-05`)
1. **Fix stuck/broken window opacity bug (`MOT-01`)**:
   - Audit why `conjunction-settings` stayed semi-transparent in `apps-live.png`! Check `MotionEffect::slotWindowAdded`, `prePaintScreen`, `paintWindow`, and `SettingsWindow.qml`.
   - Fix `MotionEffect::prePaintScreen()`: `m_lastNs` MUST be reset when `m_anims` transitions from empty → non-empty (`startAnim`), otherwise the first frame computes a stale huge `dtMs`! AND remove the `std::min(50.0, ...)` cap from skipping completion or ensure `addRepaintFull()` reliably schedules the next compositor frame until every animation completes and removes itself from `m_anims`!
   - Also check `KWin::WindowAddedGrabRole` / `WindowClosedGrabRole`: release the grab data when the animation finishes so subsequent animations work cleanly!
   - Guarantee that once `elapsedMs >= durationMs`, the window is removed from `m_anims`, `unredirect(w)` is called if Genie, and one final `addRepaintFull()` draws the window at **exact `opacity = 1.0, scale = 1.0`**!
2. **Fix Hot Corners D-Bus Target (`MOT-02`)**:
   - In `kwin/effects/motion/motion_effect.cpp:192-196`, change service from `"org.conjunction.Shell"` to `"org.conjunction.Settings"` (Wait: `conj-shelld` registers BOTH `org.conjunction.Shell` via `WindowManager` AND `org.conjunction.Settings` via `ShellState`, and `/org/conjunction/Settings` lives on `ShellState` — calling `org.conjunction.Settings` `/org/conjunction/Settings` `org.conjunction.Settings` is 100% consistent and unambiguous! ALSO make `toggleOverview`, `toggleAppLauncher`, `toggleNotificationCenter`, `lockScreen`, `requestSystemAction` `Q_SCRIPTABLE` in `shell_state.h`!).
   - Fix `kwinrc` / `MotionEffect` default hot corner (`BottomRight=14` Quick Note; configurable in Settings).
3. **Wire Dock Icon Geometry for Real Genie Target (`MOT-03`)**:
   - Pass each window's actual Dock icon X/Y/W/H from `Dock.qml` → `ShellState` → `MotionEffect` (via D-Bus `SetWindowDockRect(windowId, x, y, w, h)`) so Genie/Scale minimize literally sucks the window straight into its EXACT Dock icon (or minimized slot on the right of the Dock) instead of always aiming at screen center!
4. **Fix & Upgrade Mission Control (`conjunction-overview`) (`MOT-04`)**:
   - Test `qdbus-qt6 org.kde.KWin /Effects toggleEffect conjunction-overview` live on VirGL!
   - Fix any KWin 6.8 QML API incompatibilities in `data/conjunction-overview/contents/ui/main.qml` (e.g., `workspace.windowList()`, `KWin.WindowThumbnail`, `+` button actually calling `workspace.createDesktop(workspace.desktops.length, "Desktop " + (workspace.desktops.length + 1))`!).
   - Wire `Ctrl+Up`, `F3`, TopBar/ControlCenter Mission Control tile, and `OverviewOverlay.qml` fallback seamlessly.
5. **Shell QML Spring Animations (`MOT-05`)**:
   - Add crisp macOS spring/cubic-out enter & exit animations to:
     - `ControlCenter.qml` (`150ms` scale `0.92→1.0` + opacity from top-right anchor)
     - `NotificationCenter.qml` (`280ms` horizontal slide from right edge)
     - `Spotlight.qml` (`170ms` pop scale `0.96→1.0` + opacity)
     - `AppLauncher.qml` (`220ms` scale `0.94→1.0` + opacity)
     - `TopBar.qml` dropdown menus (`65ms` opacity + 2pt drop)
     - `Dock.qml` autohide vertical slide (`300ms` slide-in/out when `ShellState.dockAutoHide` is enabled!) + real neighbor horizontal push during cosine magnification!
   - Respect `Appearance.reducedMotion` everywhere (crossfade-only fallback per `SPEC.md §3.3`).

---

## 3. Unified Visual System — Dark/Light Color Schemes, Cursors, Wallpapers, GTK & Firefox (`THEME`, `CSD`)

### 3.1 Fix `kdeglobals` & Ship Real `ConjunctionDark.colors` / `ConjunctionLight.colors` (`THEME-01`, `THEME-02`)
- Ship `/usr/share/color-schemes/ConjunctionDark.colors` and `/usr/share/color-schemes/ConjunctionLight.colors` (in `os/files/usr/share/color-schemes/` and installed by `os/Containerfile`) with exact `SPEC.md §2.8` RGB tokens:
  - **ConjunctionDark:** Window `#323232`, View `#1E1E1E`, Header `#262629`, Selection `#0067F4`, Accent `#007AFF`, Text `#D8FFFFFF` / `#E5E5E7`, Inactive `#8E8E93`.
  - **ConjunctionLight:** Window `#ECECEC`, View `#FFFFFF`, Header `#F5F5F7`, Selection `#0067F4`, Accent `#007AFF`, Text `#262626`, Inactive `#7F7F7F`.
- Rewrite `ShellState::syncPortalAppearance()` (NO `QSettings::beginGroup("General")`!):
  - Write clean `[General]` + `[Colors:*]` + `[KDE]` + `[Icons]` into `~/.config/kdeglobals` via `plasma-apply-colorscheme ConjunctionDark` / `ConjunctionLight` (with clean INI fallback that never emits `[%General]`!).
  - Write `~/.config/gtk-3.0/settings.ini` and `~/.config/gtk-4.0/settings.ini` dynamically (`MacTahoe-Dark` + `gtk-application-prefer-dark-theme=1` vs `MacTahoe-Light` + `gtk-application-prefer-dark-theme=0`, `gtk-icon-theme-name=MacTahoe-dark`/`MacTahoe-light`, `gtk-decoration-layout=close,minimize,maximize:`).
  - Run `gsettings set org.gnome.desktop.interface color-scheme 'prefer-dark'` / `'prefer-light'` AND `gtk-theme` AND `org.gnome.desktop.wm.preferences button-layout 'close,minimize,maximize:'` (when `gsettings` exists) so **xdg-desktop-portal**, **GTK4/libadwaita**, **Firefox**, and **Electron/Chromium** apps switch Dark/Light instantaneously!
  - Notify KDE/Qt apps live via `org.kde.KGlobalSettings /KGlobalSettings notifyChange 0 0` and KWin `reconfigure`.
- Fix `data/gtk-3.0/gtk.css` and `data/gtk-4.0/gtk.css` so they do NOT hardcode Light `#ECECEC` over Dark mode (scope Light tokens vs `@media (prefers-color-scheme: dark)` / let `MacTahoe-Dark` & `MacTahoe-Light` theme CSS control colors!).
- Default session appearance: **Dark mode** (`Appearance/mode=dark` in default config, or user-toggleable live in Control Center & Settings) so everything on first boot is 100% unified (zero dark-bar-on-white-body clashes!).

### 3.2 Cursors, Fonts & Rich macOS 27 Wallpaper (`THEME-03`, `THEME-04`)
- **Cursor theme:** Install **Bibata-Modern-Classic** (and **Bibata-Modern-Ice**) in `os/Containerfile` Stage 1 from upstream GitHub release (MIT/GPL clean-room, recorded in `os/ASSETS-LICENSES.md`) into `/usr/share/icons/`, AND verify `XCURSOR_THEME=Bibata-Modern-Classic` + `XCURSOR_SIZE=24` in `conjunction-session` + `kdeglobals`!
- **Wallpaper (`DesktopWallpaper.qml` + `data/wallpapers/`):** Upgrade from flat 2-wave dark blue to a **luminous, gallery-grade clean-room procedural macOS 27 ("Golden Gate" / coastal twilight & sunlit horizon) multi-layer gradient + soft atmospheric light blooms + subtle mesh contours** (both Dark & Light variants + selectable presets in System Settings Wallpaper picker!) so Liquid Glass surfaces refract rich color gradients everywhere on screen!
- **System Monitor Fix (`THEME-05`):** Ensure `ksystemstats` runs in the Conjunction session (add `ksystemstats` / check why System Monitor showed `"This page is missing some sensors"` — usually `ksystemstats` D-Bus service wasn't started or GPU sensor was missing before VirGL GPU!). Verify System Monitor shows live CPU, GPU, Memory, Disk, Network with ZERO red error banner!

### 3.3 Traffic Lights on Firefox, GTK, Electron & Wine Apps (`CSD-01`, `CSD-02`, `CSD-03`)
**User's exact complaint:** *"We don't have the Finder-looking buttons for Firefox and other apps."*

1. **Firefox (`CSD-01`):**
   - Ship `/etc/firefox/policies/policies.json` + `/usr/lib64/firefox/defaults/pref/conjunction.js` (and `/usr/lib64/firefox/browser/defaults/preferences/conjunction.js` — verify exact Fedora 45 Firefox prefs path in live VM!) setting:
     - `widget.gtk.theme` / follow system GTK `MacTahoe-Dark` / `MacTahoe-Light`
     - `browser.tabs.inTitlebar` = `1` (sleek unified tab bar) WITH `gtk-decoration-layout=close,minimize,maximize:` so Firefox's GTK CSD renders **MacTahoe red/yellow/green traffic lights on the TOP-LEFT**!
     - **Verify live in VM:** If Firefox 161 on Wayland renders ugly symbolic GTK icons instead of colored traffic lights with `browser.tabs.inTitlebar=1`, ship clean-room `MacTahoe` GTK3 titlebutton CSS in `/etc/gtk-3.0/gtk.css` styling `.titlebar button.titlebutton.close/minimize/maximize` as exact SPEC §4.6 `#E2685B` / `#F4C32C` / `#62BD2E` `14px` circles with hover glyphs `× − ⤢`, OR set `browser.tabs.inTitlebar = 0` so KWin `GlassDecoration` draws native traffic lights! Choose whichever renders cleaner in the live VM screenshot (ideally unified tab bar + crisp colored left traffic lights!).
     - Also enable Wayland hardware acceleration (`gfx.webrender.all = true`, `widget.use-xdg-desktop-portal.file-picker = 1` so Firefox uses Conjunction/KDE portal dialogs!).
2. **GTK3 / GTK4 / Libadwaita Apps (`CSD-02`):**
   - Ensure `os/files/etc/gtk-3.0/settings.ini` & `gtk-4.0/settings.ini` + `/etc/dconf/db/local.d/00-conjunction-wm` set `button-layout='close,minimize,maximize:'` (note: NO `:menu` clutter on the right!) and `MacTahoe-Dark` / `MacTahoe-Light`.
   - Style GTK3 & GTK4 `.titlebutton.close`, `.titlebutton.minimize`, `.titlebutton.maximize` with exact SPEC §4.6 traffic-light circles + group-hover symbols + inactive grey states!
3. **Electron / Chromium / Wine Apps (`CSD-03`):**
   - Set `XDG_CURRENT_DESKTOP=Conjunction:KDE` (or keep `Conjunction` + `QT_QPA_PLATFORMTHEME=kde` so Qt/KDE apps pick up KDecoration/Breeze/AppMenu!) — WAIT: check `etc/xdg/conjunction-mimeapps.list` compatibility before changing `XDG_CURRENT_DESKTOP`! Keeping `XDG_CURRENT_DESKTOP=Conjunction` preserves `conjunction-mimeapps.list`; set `QT_QPA_PLATFORMTHEME=kde` explicitly in `conjunction-session` so ALL Qt6/KDE apps load `kdeglobals` color schemes, `MacTahoe` icon theme, and `com.canonical.AppMenu.Registrar` global menus!
   - Wine windows: let KWin decorate Wine windows with `GlassDecoration` (`Managed=Y`, `Decorated=Y` in Wine `X11 Driver` / Wayland driver) so EVERY standard Windows app automatically gets **macOS rounded corners + red/yellow/green traffic lights + soft drop shadow**!

---

## 4. macOS 27 Desktop Shell Perfection (`SHELL`, `DOCK`, `CC`, `SPOT`)

### 4.1 Top Bar & Global Menus (`SHELL-01`..`SHELL-05`)
- **Application Menu (`SHELL-01`):** Clicking the bold active app name (`Files`, `Terminal`, `Firefox`, etc.) opens a real macOS Application Menu:
  - `About <AppName>` (opens sleek native About sheet with app icon, version, bundle ID/path!)
  - Separator
  - `Settings...` (`⌘,`) — opens app settings or Conjunction System Settings
  - Separator
  - `Hide <AppName>` (`⌘H`) → `ShellState.hideCurrentApp()`
  - `Hide Others` (`⌥⌘H`) → `ShellState.hideOthers()`
  - `Show All` → `ShellState.showAll()`
  - Separator
  - `Quit <AppName>` (`⌘Q`) → `ShellState.quitCurrentApp()`
- **Real `About This Computer` & `Force Quit Applications...` (`SHELL-02`):**
  - System Menu → `About This Computer` opens `conjunction-settings --page about` (already works? Verify!).
  - Add `Force Quit...` (`⌥⌘⎋`) to System Menu + `Meta+Alt+Esc` global shortcut → opens a sleek Liquid Glass modal listing all running apps/windows with PID, CPU/RAM or status, and a red `Force Quit` button (`SIGTERM` / `SIGKILL` via `ShellState.forceQuitApp(pid)`).
  - Add `App Store...` (launches Discover) and `Recent Items` submenu to System Menu!
- **Real Global Menu (`AppMenu.Registrar`) Integration (`SHELL-03`):**
  - Ensure `QT_QPA_PLATFORMTHEME=kde` is set in `conjunction-session` AND `org.kde.kded6` (`appmenu` module) / Qt `QPlatformMenuBar` registers with `conj-shelld`'s `com.canonical.AppMenu.Registrar`!
  - Fix `ShellState::updateActiveApp()` matching: on Wayland, Qt/KWin global menus are keyed by D-Bus service + object path (`org.kde.kwin` / `appmenu` surface property OR `MenuRegistrar` matching by window PID / service name when `winId` is a Wayland UUID string instead of an X11 integer!!).
  - **CRITICAL BUG FOUND:** Look at `shell_state.cpp:873`: `uint winId = activeWin.internalId.toUInt();` — on KWin 6 Wayland, `win.internalId` is a UUID string like `"{a1b2c3d4-...}"`, NOT an integer, so `toUInt()` ALWAYS returns `0`!!
  - **FIX:** Have `conjunction-kwin-bridge.js` also pass `win.applicationMenuServiceName` and `win.applicationMenuObjectPath` (native KWin 6 `Window` properties exposed for Wayland `org_kde_kwin_appmenu` protocol!) into `WindowManager`, and let `MenuRegistrar::fetchLayout(service, objectPath)` fetch the real `com.canonical.dbusmenu` tree directly!! That unlocks **TRUE macOS Global Menus on Wayland** for KDE/Qt apps (`conjunction-terminal`, Dolphin, Kate, System Monitor, etc.)!
- **Right Status Tray (`SHELL-04`):**
  - Show live Audio icon (muted/low/med/high, scroll wheel adjusts volume!), real Wi-Fi/Ethernet icon, Battery indicator (if battery present in `/sys/class/power_supply/BAT*`), Bluetooth icon (when enabled), Search icon, Control Center icon, and Notification Center / Clock (`ddd MMM d  h:mm AP` with `tnum`, subtle unread badge dot when notifications exist).

### 4.2 Dock Perfection & macOS 27 Polish (`DOCK-01`..`DOCK-05`)
- **Fix Pinned App Deduplication (`DOCK-01`):**
  - Set `QGuiApplication::setDesktopFileName(...)` in:
    - `conjunction-files/src/main.cpp` → `"org.conjunction.files"` (and align desktop file alias)
    - `conjunction-settings/src/main.cpp` → `"org.conjunction.settings"`
    - `conjunction-terminal/src/main.cpp` → `"org.conjunction.terminal"`
  - In `ShellState::reloadKnownApps()` & `resolveApp()`:
    - Build a canonical alias map (`conjunction-files` → `org.conjunction.files`, `conjunction-settings` → `org.conjunction.settings`, `conjunction-terminal` → `org.conjunction.terminal`, `firefox` / `org.mozilla.firefox` → `org.mozilla.firefox`, `org.kde.plasma-systemmonitor` / `plasma-systemmonitor` → `org.kde.plasma-systemmonitor`, plus match `StartupWMClass`, executable basename, and lowercased `.desktop` ID).
    - Do NOT add duplicate `conjunction-files` / `conjunction-settings` / `conjunction-terminal` entries when scanning `/usr/share/applications/` if already registered under `org.conjunction.*`!
    - Also scan `/var/lib/flatpak/exports/share/applications` and `~/.local/share/flatpak/exports/share/applications` and `~/.local/share/applications/wine` (recursively!) so **Flatpak apps AND installed Windows `.exe` apps** appear with full names & icons in Dock, App Launcher, and Spotlight!
- **macOS 27 Icon Polish (`DOCK-02`):**
  - Audit every pinned & common app icon in live VM: `System Monitor` (`utilities-system-monitor`) currently renders a dark translucent circle that disappears into the dark dock — give icons with dark/monochrome transparent art (or via `AppIcon.qml` bright macOS-27 squircle tile for known dark/symbolic icons) a vibrant layered squircle plate!
  - Ensure Trash icon switches cleanly between empty `user-trash` and full `user-trash-full` (and morphs into an Eject `⏏` badge when dragging a mounted volume toward Trash per `SPEC.md §5.5`!).
- **Dock Right-Click Context Menu (`DOCK-03`):**
  - Right-clicking any Dock icon opens a Liquid Glass popover menu above the icon:
    - Running app: `Show All Windows`, `New Window`, `Options ▸` (`Keep in Dock` / `Remove from Dock`), `Hide`, `Quit`
    - Non-running pinned app: `Open`, `Remove from Dock`
    - Trash: `Open Trash`, `Empty Trash...`
- **Dock Magnification, Autohide & Neighbor Push (`DOCK-04`):**
  - When `pointerInside` is true, scale icons AND expand slot width proportionally (`width: root.baseTileSize * targetScale`) so magnified icons push neighbors aside smoothly without overlapping (exact `SPEC.md §3.2` cosine bell)!
  - Wire `ShellState.dockAutoHide`: when enabled, Dock slides smoothly below screen bottom (`292ms`) and reveals (`303ms`) when pointer approaches bottom `4px` edge!
- **Active Running Windows Click Cycling (`DOCK-05`):**
  - Clicking a running app's Dock icon: if minimized → unminimize & focus; if unfocused → raise & focus; if already focused with multiple windows → cycle through that app's windows!

### 4.3 Real Control Center (`CC-01`..`CC-04`)
Wire EVERY tile in `ControlCenter.qml` + `ShellState` to real system backends:
1. **Volume slider & mute (`CC-01`):** Read/write real PipeWire default sink via `wpctl get-volume @DEFAULT_AUDIO_SINK@` / `wpctl set-volume @DEFAULT_AUDIO_SINK@ <0.00..1.00>` (fallback `pactl`), polled on CC open + debounced write on drag!
2. **Wi-Fi & Network (`CC-02`):** Query real NetworkManager state via `nmcli` (or NM D-Bus): if Wi-Fi radio exists, show real connected SSID + toggle `nmcli radio wifi on/off`; if wired Ethernet only (like VM), show `"Ethernet"` / `"Connected"` honestly instead of hardcoded `"Conjunction-5G"`!
3. **Bluetooth (`CC-03`):** Query real BlueZ adapter via `bluetoothctl` / D-Bus; toggle `bluetoothctl power on/off`; show `"No Adapter"` if no hardware radio exists.
4. **Display Brightness, Night Shift, MPRIS2 Media Player, DND (`CC-04`):**
   - Brightness: read/write `/sys/class/backlight/*/brightness` (or `brightnessctl` / KWin gamma fallback in VM).
   - Night Shift: toggle KWin Night Light (`org.kde.KWin.NightLight`) via D-Bus.
   - Now Playing card: bind to live `org.mpris.MediaPlayer2.*` on session D-Bus (display track title, artist, album art, working Play/Pause, Previous, Next buttons!).
   - Do Not Disturb: forward to `org.conjunction.Notifications` so banners are genuinely suppressed while DND is active!
   - Fix `"Edit Controls"` button (currently calls `OpenSetting("controlcenter")` which doesn't exist — open `settings://dock` or `settings://appearance`!).

### 4.4 Quick Search (Spotlight), App Switcher HUD & Global Shortcuts (`SPOT-01`..`SPOT-04`)
- **Spotlight (`SPOT-01`):**
  - Replace default empty-query demo items (`Conjunction Gallery`, `Desktop Reference`) with real top/recent apps (`Files`, `Firefox`, `Terminal`, `System Settings`).
  - Add instant **math calculator** (`2+2`, `1440*900`, `(12.5 + 7.5) * 3` — safe recursive-descent arithmetic evaluator in C++, ZERO shell/eval!) shown as Top Hit with click/Enter to copy result to clipboard!
  - Search Windows apps & `.exe` files in `~/Downloads` / `~/Desktop` / `~/Applications` / Wine Start Menu!
  - Show full-color `AppIcon` in search result rows (instead of tiny monochrome icon boxes!).
  - Fix keyboard focus when opening Spotlight in LayerShell mode (`lsOverlayWindow` sets `KeyboardInteractivityExclusive` while Spotlight or AppSwitcher is open so typing goes straight into `queryInput`!).
- **Global Shortcuts (`SPOT-02`):** Register in `data/conjunction-kwin-bridge.js`:
  - `Meta+Space` AND `Ctrl+Space` → Toggle Quick Search (Spotlight)
  - `Ctrl+Up` AND `F3` → Toggle Mission Control
  - `Ctrl+Left` / `Ctrl+Right` → Switch Spaces Left / Right
  - `Meta+Tab` / `Alt+Tab` → App Switcher HUD (or integrate cleanly with KWin switcher)
  - `Meta+Q` → Quit active window
  - `Meta+W` → Close active window
  - `Meta+M` → Minimize active window
  - `Meta+H` → Hide active window
  - `Meta+Alt+Esc` → Force Quit Applications dialog
  - `Meta+Shift+3` / `Meta+Shift+4` → Fullscreen / Area screenshot (via `spectacle` + notification!)

---

## 5. First-Party Conjunction Apps Polish (`APP`)

### 5.1 `conjunction-files` (`APP-01`, `APP-02`, `APP-03`)
- Call `QGuiApplication::setDesktopFileName(QStringLiteral("org.conjunction.files"))`.
- Add live `SettingsWatcher` listening to `org.conjunction.Settings` (`GetSetting("appearance.mode")` + `SettingChanged(QString, QDBusVariant)`) + `~/.config/conjunction/settings.ini` so Files starts in the exact system Dark/Light mode and switches LIVE!
- **Windows File First-Class UX in Files:**
  - Recognize `.exe`, `.msi`, `.msp`, `.lnk`, `.bat`, `.cmd` in `file_item.cpp` with proper kind label (`"Windows Application"`, `"Windows Installer"`, `"Windows Shortcut"`) and extracted PE icon thumbnail (via `wrestool`/`icotool` cached in `~/.cache/conjunction/exe-icons/<sha256>.png`!).
  - In `quicklook_service.cpp`: pressing `Space` on a `.exe` or `.msi` inspects its PE header directly in C++ (32-bit PE32 vs 64-bit PE32+, GUI vs Console subsystem, file size, quarantine status) and displays a rich Quick Look preview card with `"Open with Windows Runner"` and `"Wrap as .app Bundle"` actions!
  - Right-click context menu on `.exe`/`.msi`: `"Open"`, `"Run in Isolated Prefix"`, `"Create .app Bundle in ~/Applications"`, `"Quick Look"`, `"Get Info"`, `"Move to Trash"`.

### 5.2 `conjunction-settings` (`APP-04`, `APP-05`, `APP-06`)
- Call `QGuiApplication::setDesktopFileName(QStringLiteral("org.conjunction.settings"))`.
- Fix `SettingsManager` D-Bus `SettingChanged(QString, QDBusVariant)` signature AND fetch initial settings from `org.conjunction.Settings` on startup if running.
- Fix user profile row in `SettingsSidebar.qml`: read real display name & username from `SystemInfo` (not hardcoded `"Conjunction User"`!).
- Fix `SettingsWindow.qml` / `SettingsSidebar.qml` background so it NEVER renders weirdly transparent over windows behind it (ensure solid opaque `Theme.windowBackgroundColor` on right detail pane and crisp compositor glass or solid tinted sidebar!).
- Add **"Windows Apps"** settings page (`pages/WindowsCompatPage.qml` + `src/windows_backend.h/.cpp`) wired into sidebar under `System`!

### 5.3 `conjunction-terminal` (`APP-07`, `APP-08`)
- Call `QGuiApplication::setDesktopFileName(QStringLiteral("org.conjunction.terminal"))`.
- Fix `ThemeBridge::windowStyleSheet()` RGBA serialization bug (helper `toCssRgba(QColor)` emitting `rgba(r, g, b, alpha)` instead of `.name()`!).
- Fix `ThemeBridge::onSettingChanged(QString, QDBusVariant)`.
- Redesign tab bar to look like authentic macOS Terminal:
  - Subtle hairline separators (`rgba(255,255,255,0.09)` dark / `rgba(0,0,0,0.09)` light), flat modern rounded tabs, clean minimal `×` close button (NO red box!), clean `+` button, styled dark/light slim scrollbar matching macOS overlay scrollbars!
  - Auto-hide in-window `QMenuBar` when `com.canonical.AppMenu.Registrar` is active on the session bus (so menus appear in the top macOS menu bar with ZERO duplicate menu bar inside the Terminal window!).

---

## 6. Maximum Windows Compatibility Stack (`WIN`)

Goal: **Double-click ANY Windows `.exe`, `.msi`, `.msp`, `.bat`, `.cmd`, `.lnk`, or `.app` Wine bundle and have it JUST WORK — with crisp fonts, native Dark/Light theme, HiDPI scaling, DirectX 8/9/10/11/12 via DXVK + VKD3D-Proton, kernel NTSYNC, working audio/controllers, automatic Start Menu discovery with extracted icons, isolated per-app profiles, and helpful missing-runtime recovery.**

### 6.1 Kernel, OS Packages & System Tuning (`WIN-01`..`WIN-04`)
1. **NTSYNC Kernel Driver Auto-Load (`WIN-01`):**
   - `os/files/usr/lib/modules-load.d/conjunction-ntsync.conf`: `ntsync`
   - `os/files/usr/lib/udev/rules.d/70-conjunction-ntsync.rules`: `KERNEL=="ntsync", MODE="0666", TAG+="uaccess"`
   - Tested live in VM (`modprobe ntsync && ls -l /dev/ntsync`).
2. **Gaming & Windows App Sysctl / Limits (`WIN-02`):**
   - `os/files/usr/lib/sysctl.d/80-conjunction-windows-compat.conf`:
     ```ini
     vm.max_map_count = 2147483642
     fs.file-max = 2097152
     kernel.split_lock_mitigate = 0
     ```
   - `os/files/etc/security/limits.d/80-conjunction-nofile.conf`:
     ```
     * soft nofile 1048576
     * hard nofile 1048576
     ```
3. **Complete Fedora 45 Runtime Stack (`WIN-03`, `WIN-04`):**
   - In `os/Containerfile` Stage 2 (x86_64):
     - `wine`, `winetricks`, `wine-dxvk`, `wine-dxvk-d3d8`, `wine-dxvk-d3d9`, `wine-dxvk-d3d10`, `wine-dxvk-dxgi`, `dxvk-native`
     - `mingw64-vkd3d`, `mingw32-vkd3d`, `libvkd3d`
     - `gamemode`, `mangohud`, `gamescope`, `protontricks`, `icoutils`, `7zip`, `cabextract`
     - Windows-metric & system fonts: `liberation-fonts`, `google-carlito-fonts`, `google-caladea-fonts`, `wine-tahoma-fonts-system`, `wine-times-new-roman-fonts-system`
     - Vulkan + Audio + Video codecs: `vulkan-loader`, `mesa-vulkan-drivers`, `pipewire-alsa`, `pipewire-pulseaudio`, `gstreamer1-plugins-good`, `gstreamer1-plugins-ugly`, `gstreamer1-plugins-bad-freeworld`, `gstreamer1-plugin-libav`
   - In `os/Containerfile` Stage 1 (both `x86_64` and `aarch64`):
     - Fetch pinned upstream **`vkd3d-proton`** tarball (for modern DirectX 12 / Shader Model 6.6+ games & apps!) into `/out/usr/share/conjunction/vkd3d-proton/` (with `x64/d3d12.dll`, `x64/d3d12core.dll`, `x86/d3d12.dll`, `x86/d3d12core.dll`).
     - Fetch pinned upstream **`umu-launcher`** (or Proton-compatible launcher wrapper) if unavailable in F45 repos, OR verify availability cleanly so `umu-run` is present on x86_64!
   - Fix `os/files/usr/lib/environment.d/65-conjunction-windows.conf`:
     - Remove global `WINEDLLOVERRIDES=winemenubuilder.exe=d` (so installing Windows apps via double-clicked `.exe`/`.msi` creates desktop shortcuts automatically! Keep `winemenubuilder.exe=d` ONLY inside isolated `.app` bundle launches in `launcher.rs`).
     - Set smart defaults: `WINEESYNC=1`, `WINEFSYNC=1`, `DXVK_LOG_LEVEL=none`, `VKD3D_DEBUG=none`, `DXVK_STATE_CACHE=1`.

### 6.2 Core Windows Compatibility Engine (`conjunction-core/src/windows.rs` + `launcher.rs`) (`WIN-05`..`WIN-10`)
Create dedicated, thoroughly unit-tested module `conjunction-core/src/windows.rs` (wired into `launcher.rs`, `conj-open`, `conj-bundle`, and a new CLI subcommand `conj-open --win-*` or `conj-win` helper binary):

1. **Idempotent Prefix Provisioning (`WIN-05`):**
   - `ensure_prefix_provisioned(prefix: &Path, opts: &WindowsPrefixConfig)`:
     - Checks marker `.conjunction-provisioned-v2` (and `system.reg`).
     - Runs `wineboot --init` on brand-new prefixes (with `DISPLAY` / `WINEDLLOVERRIDES=mscoree,mshtml=` avoided during initial unattended boot OR clean non-interactive init).
     - Installs **DXVK** DLLs (`d3d8.dll`, `d3d9.dll`, `d3d10core.dll`, `d3d11.dll`, `dxgi.dll`) from `/usr/share/dxvk/x64` (or `/usr/lib64/wine/dxvk` — probe actual Fedora `wine-dxvk` path!) into `drive_c/windows/system32/` and 32-bit into `drive_c/windows/syswow64/`.
     - Installs **VKD3D-Proton** DLLs (`d3d12.dll`, `d3d12core.dll`) from `/usr/share/conjunction/vkd3d-proton/x64` & `x86` into `system32/` & `syswow64/`.
     - Applies `.reg` batch via `wine regedit /S` setting:
       - DLL overrides: `d3d8`, `d3d9`, `d3d10core`, `d3d11`, `dxgi`, `d3d12`, `d3d12core` = `"native,builtin"` (respecting `dxvk_enabled` / `vkd3d_enabled` flags!)
       - Windows version default: `Windows 10` / `Windows 11` (`CurrentVersion=6.3`, `CurrentBuildNumber=22631`, `ProductName=Windows 11 Pro` when `win11`, or `19045` for `win10`)
       - Font Substitutions (`HKLM\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes`): `Segoe UI` → `Inter`, `Segoe UI Semibold` → `Inter`, `Consolas` → `JetBrains Mono`, `Calibri` → `Carlito`, `Cambria` → `Caladea`, `Arial` → `Liberation Sans`, `Times New Roman` → `Liberation Serif`, `Courier New` → `Liberation Mono`
       - ClearType RGB smoothing (`HKCU\Control Panel\Desktop`: `FontSmoothing=2`, `FontSmoothingType=2`, `FontSmoothingOrientation=1`, `FontSmoothingGamma=1400`)
       - Dark/Light Theme Sync (`HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize`: `AppsUseLightTheme`, `SystemUsesLightTheme` matching `~/.config/conjunction/settings.ini`!)
       - HiDPI `LogPixels` (`HKCU\Control Panel\Desktop` & `HKLM\System\CurrentControlSet\Hardware Profiles\Current\Software\Fonts`: `96` / `120` / `144` / `192` matching `Displays/scale`)
       - Window Manager Integration (`HKCU\Software\Wine\X11 Driver`: `Managed=Y`, `Decorated=Y`, `UseTakeFocus=Y`) so KWin `GlassDecoration` gives Windows apps native macOS traffic lights!
       - Optional Wayland driver toggle (`HKCU\Software\Wine\Drivers`: `Graphics=wayland,x11` when user enables native Wine Wayland, or `x11,wayland` default for maximum X11/clipboard/game compatibility!).
2. **NTSYNC Auto-Detection (`WIN-06`):**
   - If `/dev/ntsync` is readable/writable, automatically set `WINE_NTSYNC=1` and `PROTON_ENABLE_NTSYNC=1` in launch plans (unless explicitly disabled in profile); otherwise fall back cleanly to `WINEFSYNC=1` + `WINEESYNC=1`.
3. **Expanded Windows File Types & `.lnk` Parser (`WIN-07`):**
   - Extend `WindowsFileKind` in `launcher.rs` + `data/applications/conjunction-windows.desktop` + `data/mimeapps.list`:
     - `.exe`, `.com`, `.scr`, MZ-header executables → `wine <file>`
     - `.msi` → `wine msiexec /i <file>`
     - `.msp` → `wine msiexec /p <file>`
     - `.bat`, `.cmd` → `wine cmd /c <file>`
     - `.reg` → confirmation dialog + `wine regedit <file>`
     - `.lnk` → pure-Rust MS-SHLLINK parser resolving Windows target path (`C:\...` mapped into prefix `drive_c/...`) + arguments + working dir!
     - `.cpl` → `wine control <file>`
4. **Per-App Windows Compatibility Profiles (`WIN-08`):**
   - Stored in `~/.config/conjunction/windows-profiles.json`, keyed by canonical path or normalized filename/app-id:
     - `runner`: `"wine"` | `"proton"` | `"umu"`
     - `prefix_mode`: `"shared"` | `"isolated"` (per-app prefix `~/.local/share/conjunction/wine/apps/<slug>`)
     - `windows_version`: `"win11"` | `"win10"` | `"win7"`
     - `dxvk`: `bool` (default `true`)
     - `vkd3d`: `bool` (default `true`)
     - `gamemode`: `bool` (default `auto` — wrap with `gamemoderun` when enabled)
     - `mangohud`: `bool` (default `false` — wrap with `mangohud` when enabled)
     - `gamescope`: optional `{ width, height, fsr, fullscreen }`
     - `wayland_driver`: `bool` (default `false`)
     - `virtual_desktop`: optional `"1280x720"`
     - `dll_overrides`: `BTreeMap<String, String>`
     - `extra_env`: `BTreeMap<String, String>`
     - `extra_args`: `Vec<String>`
5. **PE Icon Extraction & `.app` Bundle Packaging (`WIN-09`):**
   - `extract_pe_icon(exe_path, out_png)`: runs `wrestool -x -t 14` + `icotool -x` (selecting highest-resolution 32bpp PNG frame, >=48px preferred!) cleanly with zero shell injection.
   - `conj-bundle pack-windows <exe> --name <AppName> [--isolated] [--out ~/Applications]`: creates a valid Conjunction `.app` bundle (`Contents/Info.toml`, extracted high-res icon in `Contents/Resources/icon.png`, Wine launch metadata) so ANY Windows app can live right in `/Applications` or `~/Applications` and pin to the Dock like a native macOS app!
6. **Smart Missing-Runtime Diagnostics & One-Click Recovery (`WIN-10`):**
   - Parse Wine stderr/exit status on failure for common missing runtimes:
     - `vcruntime140`, `msvcp140`, `api-ms-win-crt` → suggest `vcrun2022`
     - `d3dcompiler_47`, `d3dx9_`, `xinput1_3` → suggest `d3dcompiler_47` / `d3dx9`
     - `mscoree`, `.NET`, `hostfxr` → suggest `dotnetdesktop8` / `dotnet48`
     - `WebView2Loader` → suggest `webview2`
     - `mfplat`, `mfreadwrite` → suggest media foundation / GStreamer codecs
   - Offer one-click install via `winetricks` (or `conj-open --install-runtime <name>`) from CLI or `kdialog` / Settings UI!

### 6.3 Settings UI: "Windows Apps" Page (`WIN-11`)
- Add `WindowsBackend` C++ backend (`conjunction-settings/src/windows_backend.h/.cpp`) + `WindowsCompatPage.qml`:
  - Live Runtime Health Grid: Wine version (`wine --version`), Kernel NTSYNC (`/dev/ntsync` active badge), DXVK status, VKD3D-Proton status, GPU Vulkan driver, UMU/Proton status.
  - Global Defaults Card: Windows Version selector (`Windows 11` / `Windows 10` / `Windows 7`), Enable DXVK toggle, Enable VKD3D-Proton (DX12) toggle, Sync Desktop Theme & DPI toggle, Native Wayland Driver toggle, Enable GameMode by default toggle.
  - Quick Tools Card: `Install Visual C++ 2015–2022`, `Install DirectX Shaders`, `Install Core Fonts`, `Open C: Drive in Files`, `Open Wine Configuration (winecfg)`, `Stop All Windows Processes (wineserver -k)`.
  - Installed Windows Apps Card: discovers Start Menu `.desktop`/`.lnk` apps + Wine `.app` bundles with icon, prefix mode toggle (Shared vs Isolated), Launch, Wrap as `.app`, and Remove!

---

## 7. Hydrogen Handoff Protocol

If the user switches from Neon to Hydrogen (or resumes in a fresh session):
1. **FIRST:** Read `docs/MASTER-SPEC-2026.md` (Section 0 Laws + relevant section) AND `docs/EXECUTION-MATRIX.md`.
2. **CHECK GIT & VM STATE:**
   - Verify branch `feat/macos-polish-and-windows-compat` in `C:\Users\Way4U\Coding-projects\conjunction`.
   - Verify VM is running (`wsl.exe -d Ubuntu -- bash -c "ps aux | grep qemu | grep -v grep"`).
3. **PICK THE NEXT `TODO` ROW** in `docs/EXECUTION-MATRIX.md` in priority order (`P0-BLOCKER` → `P1-CORE` → `P2-POLISH` → `P3-EXTRAS`).
4. **FOLLOW THE ROW LITERALLY:**
   - Edit ONLY the listed `Target_Files` following `Exact_Implementation_Spec` and obeying `Hard_DO_NOT_Guardrails`.
   - Run `Build_Deploy_Command` and `Verification_Test_Command`.
   - Inspect real output / screenshot against `Pass_Criterion`.
   - Update `Status` to `VERIFIED_VM` (with evidence) in BOTH `docs/EXECUTION-MATRIX.md` and `docs/EXECUTION-MATRIX.csv`.
   - Make a clean semantic commit after every coherent milestone (never commit broken builds!).
5. **NEVER skip verification, NEVER weaken tests, NEVER invent out-of-spec redesigns.**
