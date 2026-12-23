# macOS guest feasibility and licensing review (`M01`)

Date: 2026-12-21
Status: **No-go for shipping a local Apple Silicon emulator in stock images.** Supported path in stock is **paired eligible Mac** (direct host or Mac-hosted `Virtualization.framework` VM).

## 1. What can genuinely run vs what cannot

| Path | Host | Technical reality | Legal / SLA reality | Stock status |
|---|---|---|---|---|
| Direct paired Mac (`PairedMac`) | Eligible Mac running macOS on user hardware | Full native user-space & macOS GUI apps streamed over authenticated encrypted session with pinned fingerprint | Permitted on user's own licensed Mac; single active controlling session (no second graphical login) | **Supported adapter** (requires physical Mac pairing) |
| Mac-hosted VM (`PairedMacVm`) | Eligible Mac running macOS | Apple `Virtualization.framework` with user-owned restore image (IPSW) | Apple macOS SLA §2B(iii) permits limited additional guest instances on eligible Apple hardware | **Supported adapter** (requires physical Mac pairing) |
| Upstream QEMU `VMApple` | Linux PC | Virtual device model only; documented upstream path targets Apple Silicon macOS host | Not a standalone M1/M2 emulator on Linux | **Unavailable** |
| Experimental `merckhung/macos_gg_qemu` | Generic Linux PC | Reported booting ARM macOS guests via CPU translation and translated graphics; minutes to reach desktop in upstream report | Unreviewed redistribution; Apple macOS SLA §2B(iii) restricts macOS virtualization to eligible Apple-branded hardware | **Research only / disabled in stock** |
| Kernel-level macOS software (`.kext`, DriverKit, SIP-bypass, Secure Enclave / FairPlay hardware DRM) | Any Linux PC | Requires XNU kernel, Apple Silicon coprocessors, or hardware root of trust | N/A | **Unsupported** |

## 2. Primary sources checked

- [Upstream QEMU VMApple docs](https://www.qemu.org/docs/master/system/arm/vmapple.html)
- [Experimental macOS ARM-on-Linux QEMU fork (`merckhung/macos_gg_qemu`)](https://github.com/merckhung/macos_gg_qemu)
- [Apple Virtualization framework guest installation](https://developer.apple.com/documentation/virtualization/installing-macos-on-a-virtual-machine)
- [Apple macOS 27 SLA (§2B(iii), §2I)](https://www.apple.com/legal/sla/docs/macOS27.pdf)

## 3. Concrete implementation shipped in Conjunction

- `conjunction-core/src/macos.rs`:
  - `is_apple_udif_dmg` detects real Apple UDIF `koly` trailers even if renamed to `.cdmg`
  - `classify_app_path` separates `ConjunctionLinuxApp` (`Contents/Info.toml`) from `AppleMacApp` (`Contents/Info.plist`) and refuses local Linux execution
  - `inspect_macho_header` detects Mach-O / Universal Fat headers and `.kext`/`.dext` kernel extensions
  - `MacPairingRecord` implements fail-closed peer fingerprint pinning, expiry, nonce replay defense, and revocation (zero Apple passwords, zero open client listeners)
  - `local_mac_guest_status()` keeps local Apple Silicon emulation explicitly disabled in stock
- `conj-open/src/main.rs` routes Apple `.dmg` and `.app` safely with explicit user messaging instead of feeding them to `.cdmg` or ELF loaders.

## 4. What would be required to revisit local emulation

1. Written legal/SLA clearance covering the exact macOS release, hardware, and territory.
2. Isolated unprivileged lab benchmark on a 16 GiB Linux laptop (4 vCPU, 6 GiB guest, 4 GiB host reserve):
   - Zero crashes across 10 cold boots
   - Usable desktop within 60 s
   - Input-to-paint p95 < 100 ms
   - Complete process exit on shutdown, zero auto-start
   - Paired 30-minute battery comparison meeting `docs/stock/ENERGY.md` limits
