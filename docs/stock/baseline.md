# Conjunction stock desktop baseline (`B01`)

Date: 2026-12-21
Branch: `feat/stock-delusional-release` (unified from `origin/main` `b568f3c` + PR #6 `motion/macos-measurements` + PR #5 `feat/dual-boot-daily-driver` + `c1dd527` cosmic brand/SDDM/Setup Assistant)

## 1. Host & build environment verified this session

- Host OS: Windows (PowerShell 5.1) + WSL2 Ubuntu
- WSL tools verified: `/root/.cargo/bin/cargo`, `/root/.cargo/bin/rustc`, `/usr/bin/podman`, `/usr/bin/qemu-system-x86_64`, `/usr/bin/python3`
- Podman containers present: `cjbuild` (`registry.fedoraproject.org/fedora:45`), `cjqemu` (`registry.fedoraproject.org/fedora:45`)
- Pre-built OCI image present locally: `ghcr.io/echo-ilovech3ss/conjunction:sha-c5742f5` (`414c3697ab7a`, 10.6 GB)
- Physical hardware battery lab (`B03` / `P08` / `R03`): **not attached in this session** (requires discharging laptop + calibrated measurements; VM wattage is never substituted)
- Physical Mac host (`M02`-`M05`): **not attached in this session**

## 2. Compatibility route inventory

| Route | Provider / Module | Stock status | Kernel-level / hardware boundary |
|---|---|---|---|
| Native Linux (`.app`, AppImage, ELF) | `conjunction-core/src/bundle.rs`, `registry.rs`, `launcher.rs` | Implemented & tested | Host Linux kernel & CPU |
| Flatpak (Flathub & remotes) | `conjunction-core/src/flatpak.rs`, `catalog.rs` | Implemented; automatic uninstall-on-wrapper-loss removed (`I02`) | Sandboxed userspace |
| Homebrew on Linux (CLI formulas) | `conjunction-core/src/homebrew.rs`, `catalog.rs` | Implemented (user-owned prefix guard, refuses root & macOS casks) | Requires user-writable prefix or toolbox |
| Windows (`.exe`, `.msi`, `.lnk`, DX9–12) | `conjunction-core/src/windows.rs`, `launcher.rs`, `conj-open` | Implemented (Wine/DXVK/VKD3D-Proton, FEX on aarch64, Vulkan probe) | Ring-0 anti-cheat & `.sys` kernel drivers blocked |
| Android (`.apk`, F-Droid) | `conjunction-core/src/android.rs`, `conj-open` | Readiness probe + pure-Rust APK inspector + ABI/signer gates implemented; Waydroid runtime install is first-use | Requires Linux `binder`/`binderfs` + Wayland; no bundled proprietary Google services |
| macOS (`.dmg`, `.app`) | `conjunction-core/src/macos.rs`, `conj-open` | UDIF/Mach-O safety gates + fail-closed pairing protocol implemented | Requires paired eligible Mac for execution; local Apple Silicon emulation disabled (see `mac-feasibility.md`) |

## 3. Idle-work fixes shipped on this branch

- `conj-shelld/src/shell_state.cpp`:
  - `P01`: 1,000 ms clock timer replaced with single-shot boundary-aligned timer (~3,600 -> ~60 calls/hr for minute-only clock; login1 `PrepareForSleep` re-aligns on resume)
  - `P02` / `P03`: 5,000 ms `m_hwTimer` loop removed; replaced with `QFileSystemWatcher` (Trash) + D-Bus signals (NetworkManager, UPower, BlueZ, MPRIS, PipeWire/PulseAudio `NameOwnerChanged`) + 250 ms single-shot debounce
- `conjunction-core/src/watcher.rs` + `conj-appd/src/main.rs`:
  - `P04`: 250 ms idle `libc::poll` timeout replaced with `eventfd` interruptible stop handle + infinite (`-1`) idle wait + `IN_Q_OVERFLOW` full rescan
- `os/Containerfile`:
  - Fixed PR #6 `nonempty-run-tmp` `bootc container lint --fatal-warnings` failure (`find /tmp /var/tmp /run -mindepth 1 -delete`)
  - Added `conjunction-software` to `CMAKE_COMPONENTS` and desktop entry installation

## 4. Inherited historical records (separate, not proof of this release)

- `docs/MASTER-SPEC-2026.md` and `docs/EXECUTION-MATRIX.csv` (80 rows) track the earlier PR #4 milestone only.
- `docs/daily-driver-readiness.md` (merged from PR #5) tracks physical dual-boot hardware blockers.
- `docs/design/motion-measurements.md` (merged from PR #6) records macOS 27 animation measurements.
