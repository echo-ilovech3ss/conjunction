# Conjunction stock desktop | Product and engineering specification

Proposed release contract, 21 December 2026. Baseline [Fedora 45 tree at c1dd527](../../README.md). Every target below needs evidence. The [delivery plan](PLAN.md) assigns the work. [Efficiency tests](ENERGY.md) define the measurements.

A user should be able to download an app, see who supplies it and what it needs, then open it from the Dock. After they quit, the laptop should return to the same quiet desktop they started with. Searching for an app must never boot its runtime.

## S1. What comes in the box

Ship one Fedora Kinoite bootc family with x86_64, x86_64 NVIDIA and aarch64 images, the existing KWin Wayland session, XWayland, Qt 6 shell, Rust application services, Files, Settings and a new native Software window. Preserve the existing installer, boot recovery, dual-boot controls, theming, notification center and shortcuts. Keep Linux apps usable throughout service failures.

| Payload | Stock install, offline | First explicit use | While closed |
|---|---|---|---|
| Linux | Built-in apps, local compatible bundles and AppImages, Flatpak client, bundled catalog snapshot | Fetch missing dependencies and remote packages after showing size | No running Software window or fetcher |
| Windows | Preserve image-provided Wine and architecture tools. Include a redistributable offline test program | Prepare a private prefix. Offer tested optional components with size and license | Wine exits after the last app quits unless a background grant is active |
| Android | Handler, readiness check, lifecycle service definition, catalog metadata. On full offline media include a verified, redistributable matching image if cleared | On standard media show exact runtime bytes and ask once. Provision Waydroid on eligible devices | Container stopped unless a visible background grant is active |
| Mac | DMG identification, pairing client and saved local shortcuts | Requires a compatible Mac, permissions, a working connection and a user-provisioned guest for VM mode | No active stream or local guest |
| Developer tools | Search cached formula metadata and view installed tools | Offer reviewed Homebrew setup or connect an existing installation | No resident brew process |

Standard media must work without a terminal, manual repository edits or reboot for an ordinary app on supported hardware. A fresh installation without network must say what is missing and allow retry or import of a signed offline pack. Build a second full-media profile for offline Android where redistribution is permitted. Publish both manifests with compressed, installed, temporary and rollback sizes by architecture. Never preaccept third-party terms. No silent network request on opening a local file.

## S2. Execution and support labels

| What opened | Where it runs | Required label and capability gate |
|---|---|---|
| ELF, Conjunction .app, AppImage or Flatpak | Matching Linux userspace and CPU | Native Linux. Show packaging and actual permissions separately |
| EXE or MSI on x86_64 | Wine implements Windows interfaces. Matching instructions can run directly | Windows via Wine. Test graphics, bitness and dependencies |
| x86 Windows binaries on aarch64 | Existing FEX and Wine path when probes and the per-app test pass | Translated. Never infer support from an installed wrapper |
| APK | Android framework and ART in a Waydroid container sharing the kernel | Android container. Match available ABI, GPU and services |
| Apple .app or app inside DMG | macOS on a paired Mac, directly or in its guest | On your Mac or Mac VM. Name the destination before sending data |
| Local Apple Silicon guest on a generic Linux PC | Research only | Unavailable in stock. No default download or claim of native execution |

Use two independent fields. `route` describes how it runs. `status` is `tested`, `limited`, `unknown` or `unavailable` with a reason, evidence date, app version, image digest, CPU, GPU, runtime version and tested workflow. A changed tuple becomes unknown until retested. Missing prerequisites override positive evidence. Explain failures before installation and offer a real alternative where available. Use "Open anyway" only for compatible, untested software after trust review. No bypass for a bad signature, policy denial or impossible ABI.

A test passes when a person can install, launch, complete a named task, save, reopen, update, quit and remove the pinned app without losing a document. Count a title once per platform in coverage results. Report failed and untested titles with the denominator and date. A boot screenshot alone establishes no app compatibility.

## S3. One identity across the desktop

Extend `conjunction-core` and `conj-appd`. Preserve `RuntimeKind` and v1/v2 readers in `bundle.rs`. Use a separate, versioned provider record for remote apps, packages and tools. Keep old manifests readable and unchanged. Never interpret an Apple bundle as a Linux executable by extension. Native Linux bundles require the Conjunction manifest. Inspect Apple metadata as untrusted data only. An ambiguous folder opens an inspector.

| Proposed record | Required values |
|---|---|
| Product | stable curated ID, localized name, icon reference, verified aliases, publisher identity |
| Offer | provider, origin identity, upstream ID, version, channel, arch, scope, route, rights, trust, permissions, download and disk estimates, evidence key |
| Installation | opaque install ID, exact offer key, owning user or system scope, install generation, runtime ref, state roots, exported desktop ID, owning versus linked, receipt |
| Session | install ID, instance token, owning unit or guest session, windows, background grants, last activity, last error |

Use provider + origin + upstream ID + channel + arch + scope for a stable offer key, version separately. Group only by reviewed aliases or verified matching publisher identity and upstream mapping. Never merge on display name. Bind pins, file defaults and recent items to install IDs. Upgrades preserve IDs. Side-by-side installs get a source subtitle. A changed publisher requires fresh trust. Treat downloaded IDs as data, never paths, unit names or shell fragments.

Follow [bundle conventions](../APP_BUNDLES.md) for `Contents/Info.toml`, executable selection and resources. A Conjunction `.app` is a package, not a security boundary. Retain generic Linux desktop entries. Give managed external installations a single proxy in Applications with a receipt-bound ID. A copied proxy offers to locate or install its provider, never exports credentials or implies portability. Expose Show Contents, Get Info, storage and Reset separately. Local `.cdmg` uses the existing reader. An Apple `.dmg` never enters that parser.

## S4. Installation, recovery and ownership

The Rust service owns durable operations. Qt renders state. Extend the per-user Unix socket in `ipc.rs` with version negotiation. Old requests remain valid. Bound input to 64 KiB per request, validate peers and scope, paginate output and reject malformed or unknown operations. Keep package downloads and subprocesses outside the registry mutex and GUI thread. Only a narrowly authorized system helper can change system state. No arbitrary commands, environment inheritance from offers, or root GUI.

1. `Resolve` takes an offer key or inspected file handle. Return a time-limited plan bound to caller, version, hashes, permission diff, touched apps, required free space, rollback support and runtime cost. No mutation.
2. `Apply` requires confirmation of that plan and an idempotency token. Recheck identity, free space and provenance. Deny stale plans. Lock one installation and any shared provider transaction in a fixed order. Persist job ID and stage before writes.
3. Stage outside watched roots. Bound decompression depth, expanded bytes and file count. Reject traversal, escaping links, device files, changed sources and unexpected executables. Verify provider signatures and pinned digests with established libraries. A checksum alone says nothing about who published a file.
4. Commit local bundles by durable same-filesystem rename with previous generation retained. For external providers save their transaction reference, query actual state and reconcile before exporting one launcher. Flush receipts and parent directories. Publish changes only after success. Never promise provider rollback when unsupported.
5. `Watch(job, after_sequence)` replays ordered progress with bytes or unknown, phase, cancelability, typed error and recovery action. Cancel before commit removes staging. During commit finish safely and offer a supported undo. After a crash recover pending jobs before normal reconciliation. Repeated requests must produce one install.
6. `Remove` distinguishes Trash local bundle, Remove shortcut, Uninstall from provider and Erase app data. Show exact scope, dependents and affected files. Keep documents, saves and unrelated prefixes. Require separate explicit confirmation for erasure. Defer replacement or cleanup while in use. Keep a receipt for repair.

Deliberate change to [old deletion semantics](../APP_BUNDLES.md). `AppRegistry::handle_removed_bundles` can currently invoke Flatpak uninstall when the last wrapper disappears. A missing wrapper, rename, unmounted disk or watcher overflow must never authorize an external uninstall. Files may offer provider removal in the same gesture after showing its effect. Migrate old shortcuts as linked until ownership is established. Restore a trashed shortcut without reinstalling. Preserve existing explicit uninstall from CLI and Settings. Test both scopes and two shortcuts to one app.

## S5. Software, the single downloader

The first screen has one search field and Explore, Installed, Updates and Sources. Expose Apps, Games and Command-line tools filters. Keep developer details collapsed. Quick Search shows installed actions first and an explicit "Find in Software" for the rest. Typing stays local. Use the existing Qt controls, keyboard navigation, localization and virtualized result rows. No embedded browser for the catalog.

One result per verified product. Example fixture, not a real listing. Searching for "Sketchpad" shows Open for the installed Flatpak. The source menu lists a native bundle and a Windows build with their publisher, route, maintenance status, version, permission changes, bytes and known limitations. An unrelated publisher using the same title gets its own row. Switching source presents a data migration plan or offers a separate install. Never delete the working copy first.

Rank an installed version first, then explicit user preference, trusted eligible native offers, tested compatibility offers and finally unknowns. Exclude unavailable offers from the primary action. Show the reason under All sources. Put publisher verification, packaging maintainer, permissions, update owner, runtime download and incremental storage above confirmation. Show Retry, Cancel, view details and per-item repair. Keep progress when Software closes. Finish with Open, Pin or Copy command for a CLI tool. Keep OS deployment updates separate and label restart requirements.

| Source | Import and update policy |
|---|---|
| Conjunction bundles and AppImages | Curated signed feed with pinned artifact digests, reviewed rights and revocations. Quarantine local files. No execution during indexing |
| Flathub and opted-in Flatpak remotes | AppStream for discovery, exact remote, ref and scope via Flatpak transactions. Show sandbox exceptions and shared runtime reuse |
| Fedora | Show installed base components as OS-managed. Stage only supported system changes through the image workflow. Offer development packages in an identified toolbox if supported |
| Homebrew | Use formula metadata and compatible Linux bottles. List existing installations separately. Never map a macOS-only cask to a Linux install |
| Android | Start with signed F-Droid indexes and local APKs. Preserve signing identity, versions and licenses. No scraping or bundling proprietary services |
| Windows and games | Reviewed vendor URLs and checksums or official client handoff with license and update owner. No silent repackaging. Show Launch in Steam when Steam owns it |
| Mac | Opt-in inventory from the paired host and locally imported DMGs. Open store-only items on that Mac. Never mirror a private store catalog |

Use an on-disk SQLite FTS index built from bounded, validated metadata. Stage each refresh and swap generations after validation. Keep the last good index with its date. Show expiry and disable unsafe installs. Coalesce refreshes on unmetered AC at most daily by default. Manual refresh remains available. Disable a source without uninstalling anything. Index search must not invoke package managers. Publish counts of distinct, installable products by architecture, tools separately, duplicate rate and stale offers. Claim a larger catalog only after a dated comparison using equivalent criteria.

## S6. Homebrew and developer tools

Detect the Linux prefix and executable owner. Probe `brew config` and formula JSON as the owning user only on explicit setup or task. Prefer the [supported Linux prefix](https://docs.brew.sh/Homebrew-on-Linux) where the deployment permits it. Test Fedora bootc home layout, persistence across deployments, SELinux labels, path ownership, multi-user access and binary bottles separately for each architecture. Never share a user-writable prefix across mutually untrusted users. If unavailable, offer an isolated, clearly labeled development container with its own prefix and terminal. Do not silently modify host PATH.

Preview dependencies, license, origin, download and service changes. Use argument arrays, reject options in IDs, restrict taps to approved origins and require separate consent for third-party code, source builds and auto-start. Recheck resolved versions before commit. Never pipe an online installer into a shell. Never run brew as root. Offer a reviewed setup transaction. Show where the executable runs, Copy command and Open terminal here. Inspect dependents before removal. Never automatically uninstall shared dependencies. Test install, version, upgrade, failed upgrade recovery and removal using a pinned small formula.

## S7. Windows path

Retain `conj-open`, `windows.rs`, `launcher.rs`, Windows Settings, quarantine and XWayland compatibility. Identify PE architecture or MSI content before creating state. Present Run once and Install. Give new installs independent prefixes keyed by installation, a pinned runner and profile. Keep legacy shared prefixes discoverable. Never silently move existing users. Offer a backed-up copy with explicit confirmation. Preserve the unsealed portable exception and `ensure_writable_wine_prefix` for sealed or read-only bundles. Verify the seal after two launches.

Run installers in an unprivileged restricted environment with explicit document grants. A prefix separates configuration, it cannot isolate hostile code. Describe real filesystem, network and display access, including X11 limits. Fail closed if required containment is missing. Capture created shortcuts, allow choosing the main executable and discard broken installs without deleting user saves. Snapshot before runner changes. Use Wine by default, official Steam/Proton for Steam-owned games and tested profiles elsewhere. Probe hardware Vulkan before DXVK or VKD3D, offer a tested fallback or explain the missing feature. Respect vendor anti-cheat, DRM and driver limits. No universal game promise.

Exercise a redistributable Win32 editor, x64 MSI, 32-bit program, graphics sample, failing driver-dependent fixture and user-owned game where available. Track keyboard layout, IME, file arguments with spaces, audio, focus, scaling and exit. Do not kill another prefix's processes or a visible background job. Retry a runner change only with approval.

## S8. Android path

Probe Wayland, binder or binderfs, memfd support, SELinux policy, user identity, GPU render node and actual EGL acceleration against the exact kernel and image. Supply bootc integration and labels. No disabling SELinux, global writable device nodes or blanket home mounts. Keep Android off at boot. Block unsupported devices with the failing probe. Software rendering needs explicit opt-in and an energy warning.

Provision a signed, architecture-matched image into versioned persistent storage with enough space for rollback. Protect user data when switching image versions. Separate users and reject a second login if isolation cannot be proven. Parse package name, split completeness, min SDK, native libraries, signer and declared permissions before installation. Reject missing splits, signer changes and incompatible ABIs. Never assume an ARM-only APK works on x86. Show dependency on Play services or integrity checks when known. Ship no assumed Google services.

Use one Android session for eligible apps of one user. Map package and activity to stable window identity in multi-window mode. Forward back, keyboard, IME, rotation, scaling, audio focus and actionable notifications. Use picker-scoped file copies with explicit write-back conflicts. Clipboard, camera, microphone and background delivery are revocable. No broad storage access. When the last window closes, honor active calls, audio, transfers and grants, then stop cleanly per E2. Tell users stopped apps cannot deliver live notifications. Verify two apps running, closing one, sleep, resume, relaunch, a denied permission and full cleanup.

## S9. Mac apps and disk images

A DMG is a disk image. The user wants the app inside it. Files should show "Open on [Mac name]" with the destination and bytes. Pair over an authenticated encrypted channel with user-confirmed identity on both machines. Use maintained transport and OS key storage, pin the peer and allow revocation. No discovery broadcast, open listener on the Linux client, saved Apple password, silent upload or shared home by default.

1. Offer direct use on a paired Mac and a separate VM option hosted on an eligible Mac already running macOS. The Mac owner provisions the guest through Apple's Virtualization framework and a compatible restore image. Check OS terms, use case, concurrency, entitlements, storage and app rights before enabling it. Never include Apple images, firmware, keys or private assets.
2. A Mac-side helper or guest helper accepts only fixed operations from a paired user. Transfer the selected file after consent, check its digest, quarantine it and open the image read-only in the destination. Preserve Gatekeeper and system prompts. Let the user choose the app or installer there. Eject and clean temporary data on cancellation or completion. Never auto-run mounted content.
3. Share the desktop already displayed on the Mac through an authorized session, with the VM visible in a host window. Allow one controlling device. Reject a second controller. Check [section 2I of the macOS 27 agreement](https://www.apple.com/legal/sla/docs/macOS27.pdf) for the actual deployment. Do not open a separate graphical login for the Linux client. Gate any other mode on a separate rights review. Request only needed screen and input permissions. Expose a local launch proxy for a verified remote bundle ID. Test focus, secure prompts, dialogs and clipboard. Limit frames to changed content, use hardware decode where possible and report network and host energy separately.
4. Disconnect stops capture and revokes temporary sharing. Keep unsaved work on the Mac. Reconnect by session ID without duplicate launch. Save a local copy only after choosing a path and resolving version conflicts. Test revoked pairing, wrong peer, damaged DMG, denied installation, interrupted transfer, offline host, guest reboot and loss of network mid-save.

**Local VM research.** [Upstream QEMU VMApple](https://www.qemu.org/docs/master/system/arm/vmapple.html) describes a virtual device model, not a full M1 or M2 replica. Its documented path requires Apple silicon and macOS. [An experimental QEMU fork](https://github.com/merckhung/macos_gg_qemu) reports ARM guest execution on Linux via CPU translation and translated graphics. Its maintainers report minutes to reach a desktop in one test. That evidence makes a Linux investigation worthwhile. It establishes neither production support nor redistribution rights.

Record a source and license review first. [Apple's macOS 27 agreement, section 2B(iii)](https://www.apple.com/legal/sla/docs/macOS27.pdf) describes limited additional guest instances, eligible Apple hardware already running the software and specific purposes. Review the exact version, territory and any separate written rights. With no applicable permission, record the blocker and stop the local experiment. Do not ship the fork or attempt a bypass. If cleared, isolate the lab, pin sources and inventory host requirements. Measure cold boot, accelerated rendering, input, audio, sleep, DMG install, two apps, update and recovery across ten boots. Require zero crashes, usable desktop within 60 s, input-to-paint p95 below 100 ms, and E1 energy and memory evidence before even proposing promotion. Separate review must approve a supported host matrix. A paired guest never counts as local success.

For a cleared local lab, compare x86_64 CPU translation and aarch64 execution separately. Do not assume KVM can run the guest unmodified. Start with an unprivileged isolated process, no host shares, no host credentials, a disposable copy-on-write disk and a disabled network. Verify a clean shutdown before adding display, input, audio and file exchange one at a time. Record software versus hardware rendering and any untranslated graphics features. On a 16 GiB lab laptop test a four-vCPU, 6 GiB guest with a host reserve of 4 GiB available. Stop if pressure persists or a foreground save stalls. Require all VM processes to exit after shutdown, no auto-start and a measured 30-minute battery comparison against the paired workflow with equivalent completed work. If any gate fails, publish the failure and leave the adapter disabled.

## S10. Customization and finish

Keep the current Conjunction visual identity and shared design tokens. In the default layout, dragging a bundle into Applications adds one icon. Space previews a document, Get Info explains its source and footprint, Quick Search opens it, and the Dock focuses the same window. A notification opens the correct document. Every supported app appears once in overview, recent apps, search and Open With. Restore focus on dismissal and preserve the active display. Never draw fake system chrome over secure, remote or client-drawn dialogs.

| Settings group | Editable behavior |
|---|---|
| Appearance | Light, dark, scheduled, accents, contrast, type scale, density, icons, cursors, window controls, corners, blur, opacity, shadows and motion duration |
| Desktop and Dock | Per-display wallpapers, Dock edge, size, magnification, auto-hide, sections, pinned order, badges, recent count and minimized behavior |
| Menu bar and controls | Per-display visibility, item order, clock format and seconds, indicators, control tiles, global menu fallback and notification privacy |
| Workspaces | Tiling zones, snap, gaps, overview, hot corners, per-app rules, window placement and focus behavior |
| Input and Files | Remappable shortcuts with conflict resolution, gestures, scroll direction, modifier mapping, list, columns, gallery, preview, extensions, defaults and sidebar |
| Applications and power | Preferred source, per-app runner, GPU, background access, permissions, storage, updates, startup and profile overrides |

Each key has a type, range, default, owner, preview behavior, reset action and migration. Resolve shipped defaults, named profile, per-display or per-app settings, then temporary power overrides. Accessibility requirements and security policy win. Show inherited and effective values. Never overwrite personal settings on battery change. Keep a safe keyboard route to Settings. Revert unconfirmed disruptive changes after 15 seconds and boot with the last good profile after repeated shell failures. Support selective export, diff, import, undo and factory appearance reset. Reject executable themes, arbitrary commands and path escapes. Preserve unknown future keys inertly. Omit secrets, account IDs and private recent items.

Every page needs loading, empty, offline, denied, error, retry and successful states where applicable. Verify light and dark, reduced motion, transparency off, high contrast, screen-reader names and actions, complete keyboard use, RTL, long names, 200% text, 100/125/150/200% display scaling, mixed-DPI hotplug and touch. Test 1280x720 and 4K. No clipped controls, duplicate focus, hidden confirmation or inaccessible error. Record before and after captures and interaction traces. Screenshots alone cannot establish keyboard or screen-reader behavior.
