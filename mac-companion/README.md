# Conjunction Mac Companion (`M02`–`M05`)

Runs ONLY on an eligible physical Mac owned by the user. Never bundled with Apple restore images, firmware, keys, or passwords.

## Allowed operations (fixed allowlist, matches `conjunction-core/src/macos.rs`)
- `HostCapabilities` — macOS version, chip arch, `Virtualization.framework` availability
- `InspectDmg` — read-only SHA-256 + size check before transfer
- `OpenDmgReadOnly` — mount read-only with quarantine preserved; user picks app/installer on the Mac
- `LaunchRemoteApp` — launch verified bundle ID on the Mac or Mac-hosted guest
- `EjectDmg` — unmount and clean temporary transfer copy
- `ReturnFile` — return edited document with SHA-256 check and conflict prompt
- `RevokePairing` — immediately invalidate pinned peer identity & nonces

## Build note
Compile `HostHelper.swift` on macOS 13+ with Apple Virtualization entitlement (`com.apple.security.virtualization`). Cannot be compiled or executed on Linux/Windows.
