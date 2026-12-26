# Conjunction: daily-driver readiness (dual boot with Windows 11)

Status as of 2026-12-08. Branch `feat/dual-boot-daily-driver`.
Target machine: Windows 11 on a 1 TB NVMe, shared with a family member who relies on
Adobe apps. A 4 TB HDD holds the old Arch install. Bluetooth-only keyboard (Lenovo WL310),
which does not work in the firmware, the firmware boot menu or GRUB. IST (UTC+5:30, no DST).

**Verdict: not ready to install yet.** The dual-boot switching and clock fixes are
implemented and unit-tested, but nothing here has been booted on real hardware, and the
blockers below (Secure Boot with NVIDIA, no-keyboard recovery, the login screen without a
working keyboard, an unproven install path) must be closed first.

---

## 0. What the system actually is (read this first)

| Old assumption (Arch-era "Phase 7B") | Reality on `main` since 2026-11-26 |
|---|---|
| Arch + Calamares installer | Fedora 45 Kinoite **bootc** image (`os/Containerfile`, `os/Containerfile.nvidia`) |
| systemd-boot + UKIs on the ESP | **shim + GRUB installed by bootupd** into `\EFI\fedora\`. Kernels/initramfs stay on the Btrfs root, so the ESP only holds ~10 MB of shim/GRUB, never UKIs |
| Btrfs snapshots (snapper) for rollback | bootc/ostree **A/B deployments** (`bootc rollback`). `/` is not snapper-managed; `/var` and `/home` are not snapshotted at all |
| Calamares partition module | Two install paths: (1) the Anaconda ISO from bootc-image-builder, unguarded; (2) `scripts/dual-boot/install-conjunction-partition.sh`, guarded, which is the **only supported path for this PC** |

The Calamares/systemd-boot files in the `Coding-projects` root repo's Phase 7B commits, and
`archiso/`, `conjunction-core/src/boot.rs`, `tests/qemu/phase7b-*`, are historical. Do not build on them.

Disk layout (verified from Windows by the owner):

| Disk | Partition | Role | Conjunction may... |
|---|---|---|---|
| HDD ST4000DM004 (Windows *dynamic*/LDM disk) | #0 1 MiB LDM metadata | Windows LDM database | **never touch** |
| | #1 1 GiB FAT32 ESP | old Arch ESP, becomes Conjunction's ESP | mount, add `\EFI\fedora\` (never reformat) |
| | #2 512 GiB | old Arch root | **format** (the only partition written) |
| | #3 3209 GiB LDM data | Windows dynamic volumes B: and E: | **never touch** |
| NVMe 1 TB | ESP (100 MB), MSR, C:, Recovery | Windows 11 | **never touch**, never written, not even the ESP |

---

## 1. Pain point 1: switching OS without the BIOS menu

### Decision: firmware BootNext in both directions, Windows as the firmware default

| Direction | How | Keyboard needed? |
|---|---|---|
| Power on, nobody touches it | Firmware `BootOrder` = Windows Boot Manager, then Conjunction (`DEFAULT_OS=windows`) | no |
| Windows -> Conjunction | Desktop shortcut **Boot into Conjunction OS** runs `Reboot-To-Conjunction.ps1`: `bcdedit /set {fwbootmgr} bootsequence {guid}` + restart | no (one UAC click) |
| Conjunction -> Windows | Launcher/Spotlight item **Restart into Windows** runs `conj-reboot-windows --confirm`: `efibootmgr --bootnext <Windows>` + `systemctl reboot` | no (mouse click to confirm) |

Why this and not the options in the original brief:

* **Copying `EFI/Microsoft` to Conjunction's ESP (option a):** that was a systemd-boot
  trick. Conjunction uses GRUB, which can read the NVMe ESP in place, so a copy gains
  nothing, and it creates a second, stale Windows Boot Manager that misses Windows
  updates (Windows Update services `bootmgfw.efi` and the Secure Boot DBX/SBAT revocations
  only on its own ESP).
* **A GRUB menu entry that chainloads `bootmgfw.efi` (option b):** the owner cannot
  select it (no keyboard in GRUB), and booting Windows *through* shim+GRUB extends extra
  measurements into the TPM, so BitLocker/Device Encryption can demand the 48-digit
  recovery key. Firmware BootNext starts Windows exactly like a normal boot.
* **rEFInd (option c):** same keyboard problem, a third bootloader to keep signed for
  Secure Boot, and no gain over BootNext.

GRUB is therefore only seen when booting Conjunction itself. It times out on its own
(Fedora/bootupd defaults, `menu_auto_hide`), and must never be configured with
`timeout=-1`.

### What was implemented

* `scripts/dual-boot/conj_dualboot.py` installed as `/usr/bin/conj-dualboot`:
  * Parses `efibootmgr -v` (old `File(...)` and new path formats).
  * Windows entry = label "Windows Boot Manager" **and** loader `\EFI\Microsoft\Boot\bootmgfw.efi`.
  * Conjunction entry = loader `\EFI\fedora\shimx64.efi` (BootCurrent preferred, ESP PARTUUID
    match during install). The dead Arch `Linux Boot Manager` entry is never picked.
  * `boot-order --apply` only **reorders**: the new BootOrder must be a superset of the old
    one or it refuses (`assert_order_superset`). No code path calls `efibootmgr -B`.
* `conj-boot-order.service` re-applies the policy at each boot. This matters because
  `bootupctl`/firmware updates can put the shim entry first again.
* `conj-reboot-windows` (rewritten as a thin wrapper) plus the polkit action
  `org.conjunction.dualboot.reboot-windows` (allow_active=yes, same trust as Restart), and
  `conjunction-restart-windows.desktop`.
* Installer: after `bootc install`, it verifies the Windows entry survived bootupd's
  `--update-firmware`, which deletes only entries carrying its own label (verified in
  bootupd `src/efi.rs`). It creates a `Conjunction` entry if bootupd made none, then applies `--default-os`.
* `/etc/conjunction/dual-boot.conf` holds the overrides; the defaults are in
  `/usr/share/conjunction/dual-boot.conf`.

### Windows-side setup (one time)

1. Copy `scripts/dual-boot/Reboot-To-Conjunction.ps1` and `scripts/dual-boot/Conjunction-Tray.ps1` to `C:\ProgramData\Conjunction\`.
2. In an elevated PowerShell:
   - Desktop shortcut: `powershell -ExecutionPolicy Bypass -File C:\ProgramData\Conjunction\Reboot-To-Conjunction.ps1 -CreateDesktopShortcut`
   - Start Menu entry + tray switcher (N3): `powershell -ExecutionPolicy Bypass -File C:\ProgramData\Conjunction\Reboot-To-Conjunction.ps1 -CreateStartMenuShortcut -InstallTray`
3. Test: `...\Reboot-To-Conjunction.ps1 -DryRun` and `-StatusJson` (run elevated) print the matched entry and next-boot state.

If `DEFAULT_OS=conjunction` is preferred instead (Linux-first PC), set it in
`/etc/conjunction/dual-boot.conf`. The family member then needs the Restart-into-Windows
item, or the Windows shortcut logic reversed. Keep `windows` while the PC is shared.

---

## 2. Pain point 2: clock off by 5:30 after switching

### Decision: Conjunction keeps the RTC in local time when Windows is present; NTP stays on

* At install time, `install-conjunction-partition.sh` writes `/etc/adjtime` with `LOCAL`
  into the new deployment when Windows is detected. Detection means the firmware has a
  Windows Boot Manager entry, or a disk has an NTFS/BitLocker basic-data partition next to an ESP.
  It also sets `/etc/localtime` (default: the live system's zone, else `Asia/Kolkata`).
* Fallback for other install paths: `conj-rtc-mode.service` runs once on first boot,
  applies the same rule (`RTC_MODE=auto|local|utc`), and leaves a marker in
  `/var/lib/conjunction/rtc-configured`.
* Subtle kernel detail handled: on the boot where the mode switches, systemd has already
  told the kernel the RTC is UTC, so chrony's `rtcsync` (kernel 11-minute mode) would write
  UTC back into the RTC. The service's `ExecStop` re-saves the RTC as local time at
  shutdown, but only once NTP is synchronised. From the next boot on, systemd warps the clock
  correctly at startup.

**Trade-off.** Linux developers discourage a local-time RTC because of DST transitions
and because two OSes can both "correct" the clock. **India has no DST**, so the main
downside does not exist here. The alternative is Windows' `RealTimeIsUniversal=1`
(`HKLM\SYSTEM\CurrentControlSet\Control\TimeZoneInformation`, QWORD 1, then reboot). It is
cleaner in theory, but it requires editing the Windows registry on a PC whose other user
must never be disturbed, and it has a history of bugs after some Windows updates. Changing
only the Linux side never touches Windows. If the owner does set `RealTimeIsUniversal=1`, set
`RTC_MODE=utc` in `/etc/conjunction/dual-boot.conf` and run
`sudo timedatectl set-local-rtc 0 --adjust-system-clock`.

---

## 3. Prioritised readiness checklist

Legend: DONE means implemented in this branch and unit-tested only; nothing is booted.

### Blockers (do not install until these are closed)

| # | Area | Finding | Fix / next step |
|---|---|---|---|
| B1 | Install path | `install-conjunction-partition.sh` has never completed end-to-end (the VM run was stopped midway). The `bootc install to-filesystem` + chroot user creation + NVRAM steps are untested. | Full QEMU/OVMF rehearsal with **persistent OVMF_VARS**. Use two virtual disks that mirror the real layout (disk A: GPT with LDM-metadata, 1 GiB ESP, 512 GiB->small Linux, LDM-data; disk B: Windows-like ESP with a dummy `EFI/Microsoft/Boot/bootmgfw.efi` + NTFS basic data). Pre-create a `Windows Boot Manager` NVRAM entry. Verify: only partition #2 changed, the Windows entry survives, BootOrder = Windows, Conjunction, the login works, SELinux labels are correct. |
| B2 | NVIDIA + Secure Boot | `Containerfile.nvidia` builds the nvidia-open kmod **unsigned**. Windows 11 PCs normally run with Secure Boot on, so the module will not load and the desktop falls back to no/limited GPU. MOK enrollment needs a keyboard in MokManager (the Bluetooth keyboard will not work there). | **Owner decision:** (a) sign the kmod in CI with a project MOK key and enroll it once with a borrowed USB keyboard (recommended). Or (b) disable Secure Boot. That changes BitLocker's PCR7 state, so Windows asks for the recovery key once and Windows security posture drops. Whichever is chosen, verify `mokutil --sb-state` and `nvidia-smi`. |
| B3 | Login without keyboard | **PARTIAL (SDDM DONE, KDE lock screen & hardware open).** SDDM 0.21 Wayland `GreeterEnvironment` now wires `QT_IM_MODULE=qtvirtualkeyboard`, `data/sddm-theme/conjunction/Main.qml` + `OnScreenKeyboard.qml` + `GlassKey.qml` provide a mouse-only login flow (tested under Qt 6.12.1 Wayland), and `os/files/etc/bluetooth/main.conf` sets `FastConnectable=true`. | Verify SDDM mouse-only login in a built VM, check KDE lock screen (`kscreenlocker`) virtual keyboard, and test WL310 reconnect after B5 key sync. |
| B4 | No-keyboard recovery | **DONE (unit-tested, unbooted).** `conj-boot-guard.service` + `conj-health-check.service` track failed/hung starts via boot counter and run `bootc rollback` (clearing greenboot state to prevent double-rollback cancelling out; never rolling back a deployment that has already succeeded). | Verify `grub2-editenv` + `bootc rollback` in a real VM boot test; keep a wired USB keyboard as backup until verified. |
| B5 | Bluetooth key sync | `conj-sync-bt-keys` copies the classic LinkKey and BLE LTK/EDIV/ERand/IRK, but is unverified on hardware. Open questions: IRK byte order (some guides say BlueZ needs it reversed vs the registry), legacy vs Secure-Connections BLE (`PeripheralLongTermKey`), and the device MAC differing between OSes. Exporting the keys needs SYSTEM rights (`psexec -s`), or an offline hive read, which BitLocker blocks. | Test on the real WL310. Procedure: pair in Conjunction first, then in Windows, export from Windows, run `conj-sync-bt-keys --reg ... --apply`. If it does not reconnect, try the reversed IRK and check `btmon`. Do this **before** relying on Conjunction day to day (B3 depends on it). |
| B6 | Anaconda ISO on this PC | The bootc-image-builder ISO uses an empty kickstart and Anaconda's interactive storage. Nothing stops it from offering the NVMe disk or using the 100 MB Windows ESP for `/boot/efi`. blivet's handling of LDM dynamic disks is unknown. | For this PC, install **only** with `install-conjunction-partition.sh` from a live USB. If the ISO must be safe here, add a kickstart `%pre` that emits `ignoredisk --drives=<windows disks>`. Verify that bootc-image-builder accepts `%pre` in `[customizations.installer.kickstart]`; its docs do not say. |
| B7 | Live environment for the installer | The script needs podman, python3, efibootmgr and sfdisk, plus ~11 GB for the image pull. A Fedora live USB keeps that in a RAM overlay, so the pull will fail on most machines. | Use `--podman-root /run/media/<usb-or-external>/conj-storage` (added). Never point it at a Windows/LDM volume. Document a tested live ISO (Fedora KDE live + `dnf install podman`). |

### Should-fix (before calling it a daily driver)

| # | Area | Finding | Fix |
|---|---|---|---|
| S1 | Updates | **PARTIAL (weekly CI publish DONE, image signing open).** `.github/workflows/ci.yml` now publishes weekly scheduled builds (`:latest`, `:45`, `:nvidia`) and validates the NVIDIA image. | Decide whether `:stable` should advance automatically or stay release-tagged; add cosign signing + `policy.json`. |
| S2 | Auto-reboot | **DONE (unit-tested, unbooted).** `bootc-fetch-apply-updates.timer` is masked; `conj-stage-update.{service,timer}` delegates to `conj-update auto` (never re-staging a rolled-back deployment) and sends a desktop notification without auto-rebooting. | Verify desktop notification delivery inside a booted VM. |
| S3 | NVIDIA suspend | **DONE (package & unit verified, unbooted).** `xorg-x11-drv-nvidia-power`, suspend/resume/hibernate units, and `NVreg_PreserveVideoMemoryAllocations=1` are wired in `os/Containerfile.nvidia`. | Verify `systemctl suspend` 5 times on real NVIDIA hardware. |
| S4 | NVIDIA video decode | **DONE (package & env wired, unbooted).** `libva-nvidia-driver` and conditional `os/nvidia/etc/profile.d/conjunction-nvidia-vaapi.sh` (`LIBVA_DRIVER_NAME=nvidia` only when NVIDIA is loaded) are shipped; Firefox `MOZ_DISABLE_RDD_SANDBOX=1` intentionally left off for sandbox security pending owner decision. | Verify VA-API decode in mpv/Firefox on real NVIDIA hardware. |
| S5 | Windows drives (C:) | **DONE (tested on real NTFS images, unbooted).** `conj-ntfs-check` detects active `hiberfil.sys`, dirty volumes, and Fast Startup `$LogFile` state; `os/files/etc/udisks2/mount_options.conf` defaults NTFS to read-only for both `ntfs-3g` and `ntfs3`. | Verify udisks2 mount behavior in a live Files session; unlock BitLocker via `cryptsetup bitlk` if ever enabled. |
| S6 | Windows data drives B:/E: | **DONE (tested with real `ldmtool` on Windows dynamic disk images, unbooted).** `libldm` (`ldmtool`) and read-only-by-default `conj-ldm-mount` are shipped; skips mirrored/RAID5 volumes so kernel resync never writes to disks. | Verify `conj-ldm-mount` on the real 4 TB HDD `B:`/`E:` volumes (read-only first). |
| S7 | Btrfs snapshots / data safety | **DONE (unit-tested).** `engine.py` guards all `snapper` calls on bootc and routes `cj rollback system` to `bootc rollback` (single-shot guard). | Document/configure `/var/home` backup tool (Pika/Borg) separately. |
| S8 | ESP leftovers | The HDD ESP still holds the Arch `\EFI\systemd`, `\EFI\arch` and possibly `\EFI\BOOT\BOOTX64.EFI` (fallback loader), plus an NVRAM `Linux Boot Manager` entry pointing at the dead install. | After a successful install and a few days of use, remove the old Arch loader files and entry **by hand**. Never automate deletion, and never touch an entry whose loader is `bootmgfw.efi`. |
| S9 | Installer UX | **DONE (rehearsed with stubs & tested on Linux).** `install-conjunction-partition.sh` supports `--profile shreyas-pc`, `--password-stdin`/`--password-fd`, explicit `--target-part`/`--esp-part`/`--min-gib`/`--max-gib`, and full `--dry-run` plan; `os/installer/replace/conjunction-replace` now pipes via `--password-stdin`. | Remove deprecated `--password` flag once any remaining callers are gone; run full VM rehearsal (B1). |
| S10 | Shell integration | **DONE (compiled in `cjbuild` & UI-tested, unbooted).** `conj-shelld` TopBar system menu shows "Restart into Windows…" right below "Restart…" whenever Windows is detected, without duplicating generic other-OS entries. | Verify in a booted Wayland session. |

### Nice-to-have

| # | Area | Idea |
|---|---|---|
| N1 | Settings | **DONE (compiled in `cjbuild` & UI-tested, unbooted).** "Startup Disk" pane in `conjunction-settings` (`settings://startup-disk`) displays Conjunction & Windows disks, RTC/order status, one-time Windows restart, and single-prompt default switching via `conj-dualboot boot-order --default <os> --apply --save`. |
| N2 | Bluetooth | **DONE (tested on real Windows `offreg.dll` & 102 local hives, hardware pending).** Zero-dependency read-only REGF parser (`win_regf.py`, installed to `/usr/lib/conjunction`) + `conj-sync-bt-keys --hive PATH` / `--auto-find` extracts Classic & BLE keys directly from an offline `SYSTEM` hive without `psexec -s`. |
| N3 | Windows side | **DONE (tested on Windows PowerShell 5.1, elevated hardware run pending).** `Reboot-To-Conjunction.ps1` fixed GUID-capture bug and added `-StatusJson`, `-CancelNextBoot`, `-CreateStartMenuShortcut`, and `-InstallTray`; new `Conjunction-Tray.ps1` tray app shows next-boot OS and launches one-click reboot. |
| N4 | Printing | Verify `cups` + `print-manager` + `system-config-printer` are present in Kinoite, and add `cups-browsed`/IPP Everywhere notes. |
| N5 | Power | Verify `power-profiles-daemon` (Kinoite default) works with the desktop CPU; no `tlp` needed on a desktop. |
| N6 | Firmware | Verify `fwupd` is present for UEFI/peripheral updates (careful: UEFI capsule updates may reset BootOrder; `conj-boot-order.service` restores it). |

### Area summary (read-only audit)

| Area | State |
|---|---|
| Installer | Guarded partition installer exists (hardened here). Anaconda ISO is not safe for this layout (B1, B6, B7). |
| Boot | shim+GRUB via bootupd on the HDD ESP; switching via BootNext (implemented); Secure Boot with NVIDIA is open (B2). |
| Updates/rollback | bootc A/B deployments; rollback needs a keyboard today (B4); no scheduled rebuilds or signing (S1, S2). |
| Drivers | NVIDIA open kmod image exists (`:nvidia`); unsigned (B2); no suspend units (S3) or VA-API (S4). AMD/Intel: Mesa freeworld VA drivers shipped. |
| Audio | PipeWire from Kinoite + `alsa-sof-firmware`/`alsa-firmware`; verified only in the VM. |
| Wi-Fi/Bluetooth | NetworkManager/BlueZ from Kinoite, `linux-firmware` from the base; Control Center reads real state. Bluetooth dual-boot keys are open (B5). |
| Sleep/power | logind wired in the shell menu; NVIDIA suspend missing (S3). |
| Printing | Not checked in the image (N4). |
| Flatpak/app store | Flathub remote shipped via `/etc/flatpak/remotes.d`; Discover from Kinoite. |
| Browser/codecs | Firefox (base) with policies; `ffmpeg`, `libavcodec-freeworld`, `gstreamer1-plugins-{ugly,bad-freeworld}`, `mesa-va-drivers-freeworld`. |
| NTFS/file sharing | Kernel ntfs3/udisks only; no hibernation guard (S5); dynamic-disk volumes not reachable (S6). |
| Recovery | Windows stays the default and is never written. Conjunction rollback needs a keyboard (B4). Live USB + `bootc` for repair. |

---

## 4. Pre-install checklist (owner, on Windows)

Do all of these **before** booting any installer:

1. **Confirm BitLocker / Device Encryption is still OFF.** Checked 2026-12-08: BitLocker on `C:` is
   **Off**, and `B:`/`E:` are dynamic-disk volumes, which BitLocker doesn't encrypt. The BitLocker recovery-prompt risks
   in B2 and section 5 therefore don't currently apply to this PC. Windows 11 can turn on "Device encryption"
   by itself (for example after a Microsoft-account sign-in), so re-check Settings > Privacy & security > Device
   encryption right before installing. If it has turned on, save the 48-digit recovery key **off this PC** first.
2. **Disable Fast Startup.** Control Panel > Power Options > "Choose what the power buttons do"
   > untick "Turn on fast startup" (or `powercfg /h off`, which also disables hibernation). This
   stops Windows from leaving C: (and possibly B:/E:) in a hibernated state that Linux must not write to.
3. **Back up the HDD.** The 512 GiB Arch partition will be erased. Copy anything you want from it.
   Make sure B:/E: data has a backup elsewhere too: a single mistyped device name is the only
   thing between the installer and that disk. The installer's guard refuses LDM and Windows
   partitions, but backups are the real safety net.
4. **Write down the disk layout** from Disk Management (screenshot): which disk is the NVMe,
   and the HDD's 1 GiB ESP and 512 GiB partition sizes. Compare with the installer's `--dry-run` output.
5. **Check Secure Boot state** (`msinfo32` > Secure Boot State) and decide on B2 before installing.
6. **Get a wired USB keyboard for install day** (borrowed is fine). It is needed for MOK
   enrollment (if NVIDIA is signed), for firmware menus if something goes wrong, and as the B4 recovery tool.
7. **Pause Windows Update** for a week around install day, so a firmware/BootOrder change from
   Windows does not overlap.
8. **Pair the Bluetooth keyboard/mouse plan:** after install, pair in Conjunction first, then
   re-pair in Windows, then run the key sync (B5).
9. **Install the Windows shortcut** (section 1) only after Conjunction is installed and has an NVRAM entry.
10. Keep the family member informed: the PC still boots Windows by default and nothing on the
    NVMe changes.

Install-day command (from a live USB with the external storage mounted):

```bash
sudo ./scripts/dual-boot/install-conjunction-partition.sh --profile shreyas-pc --dry-run
sudo ./scripts/dual-boot/install-conjunction-partition.sh --profile shreyas-pc \
     --podman-root /run/media/liveuser/USB/conj-storage --default-os windows
```

---

## 5. HANDOFF (for the next model, e.g. Gemini)

### What was planned and done (this branch)
1. Committed the previously uncommitted partition guard + partition installer (`94f5b4a`) unchanged.
2. Added `conj-dualboot` (boot-order policy, BootNext to Windows, RTC mode), its systemd units,
   polkit action, desktop entry and config; wired them into `os/Containerfile` (`99fc71a`).
3. Hardened the installer and the Windows PowerShell switcher (`1d4ef16`).
4. Wrote this document.
5. Verification performed: `python -m pytest -q` (49 passed, including 13 new in
   `tests/test_dualboot.py`); `shellcheck` 0.11 clean on `scripts/dual-boot/*.sh`; `bash -n`;
   PowerShell parser clean on the `.ps1`. **No image build, no VM boot, no hardware run.**

### What to do next (in order)
1. B1: the VM rehearsal described above, with persistent OVMF NVRAM and a fake Windows entry.
   Run the installer in a Fedora live VM against loop/virtual disks (`--allow-loop` exists for
   the guard). Afterwards check `/var/lib/conjunction/install/efibootmgr-*.txt`.
2. Build the image in CI (`os/Containerfile`) and confirm `bootc container lint` passes with the
   new units, and that `conj-dualboot status` runs in the VM.
3. B3 (on-screen keyboard at SDDM/lock screen), then B2 (signed NVIDIA kmod + MOK), then B4 (auto rollback).
4. B5 on the real keyboard, with the owner present.

### What NOT to do
* Do **not** delete any NVRAM boot entry automatically (`efibootmgr -B`), and never the
  Windows Boot Manager. `assert_order_superset` exists for this reason; keep it.
* Do **not** write anything to the NVMe, including its 100 MB ESP: no copying of
  `EFI/Microsoft`, no GRUB/shim there, no `bcdboot` from Linux.
* Do **not** add a GRUB chainload entry as the primary way into Windows (BitLocker PCR
  changes, no keyboard). BootNext is the mechanism.
* Do **not** reformat the 1 GiB HDD ESP, run `sgdisk`/`parted` on the HDD, or "fix" the LDM
  disk. Windows' LDM database tracks partitions #0 and #3, and rewriting the GPT can break B:/E:.
* Do **not** make Conjunction the firmware default without the owner's explicit choice (shared PC).
* Do **not** reintroduce Calamares/systemd-boot/UKI code; that is the dead Arch design.
* Do **not** set `RealTimeIsUniversal` on Windows on the owner's behalf.

### Pitfalls found
* `bootc install` runs bootupd with `--update-firmware --auto` unless `--generic-image` is passed.
  bootupd then deletes entries **with its own label** (product name from `/etc/system-release`,
  likely "Fedora") and creates a new one **first** in BootOrder. That is why the installer and
  `conj-boot-order.service` re-apply the policy afterwards.
* bootupd's static GRUB config sources `bootuuid.cfg`, `grubenv` and `console.cfg`, **not**
  `user.cfg`/`custom.cfg`. Hand-written GRUB menu entries will not appear.
* The old Arch NVRAM entry "Linux Boot Manager" points at the same HDD ESP. Never match it
  as "Conjunction" (the old PS1 did).
* `chroot DIR command -v X` always fails (`command` is a builtin). The old installer's restorecon
  never ran, so check SELinux labels of `/etc/shadow` in the VM rehearsal.
* RTC switch on a running system: systemd consumes the kernel's one-time timezone warp at
  boot, so chrony `rtcsync` writes UTC to the RTC for the rest of that boot. Handled by
  `conj-rtc-mode.service` ExecStop; installing via the script avoids it entirely.
* Windows host quirks: the repo checkout is CRLF (autocrlf). Bash heredocs in the agent
  harness eat backslashes; use files/Edit tools. Strip `\r` before running shellcheck.
* `C:\Users\Way4U\Coding-projects` (the parent folder) is a stale Arch-era clone of the same
  repo. Work in `conjunction/` (or a worktree of it).

### How to verify
* `python -m pytest -q`, `shellcheck scripts/dual-boot/*.sh` (`pip install shellcheck-py` on Windows).
* In the VM: `conj-dualboot status` shows `windows_entry` + `conjunction_entry`;
  `conj-dualboot boot-order` says "already matches policy"; `conj-reboot-windows --dry-run`
  prints the Windows entry; `cat /etc/adjtime` ends with `LOCAL`; `timedatectl` shows
  "RTC in local TZ: yes" and "NTP service: active".
* Installer: `sfdisk -d` digests of **every** disk are unchanged (the script checks this and exits non-zero if not);
  the Windows entry is present in `efibootmgr-after-install.txt`.
* On hardware: power on with no input, and Windows starts. Use the Windows shortcut to reach
  Conjunction, where the BT keyboard works at SDDM. Use "Restart into Windows" to get back; the
  clock is correct in both, with no BitLocker recovery prompt.
