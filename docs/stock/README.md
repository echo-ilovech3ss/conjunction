# Conjunction | Stock desktop plan

Start with the [product spec](SPEC.md), [memory and energy limits](ENERGY.md) or [47-task build order](PLAN.md). This is a proposed next release for the Fedora 45 branch inspected at `c1dd527`. The OS has not been changed by this plan. Existing work in the [master specification](../MASTER-SPEC-2026.md) and its 80-row matrix keeps its own history. Never count it as proof of this release.

The main design choice is to ship the handlers and setup experience while keeping unused engines asleep. Linux runs locally. Windows uses the existing Wine path. Android uses a shared, on-demand container. A Mac can host a macOS guest and open a DMG. A local Apple Silicon emulator has a separate feasibility decision. Read [S9](SPEC.md#s9-mac-apps-and-disk-images) before making a claim about it.

## What to build first

1. Pin the baseline and fixtures. Record the shell's work, battery consumption, rendering and application behavior before changing them.
2. Remove periodic process launches, idle watcher timeouts and unnecessary repaints. Build the installation journal and the rule for who owns each app.
3. Demonstrate one complete slice. Find a Flatpak in Software, compare sources, install, launch, pin, update, recover from interruption and uninstall while keeping documents. Repeat the same flow with a local bundle.
4. Add the other providers behind that contract. Qualify each independently. Finish customization, cross-app interaction, installation media and real-device release tests.

Critical dependencies are in [PLAN.md](PLAN.md). First demonstration needs B01, B04, I01 through I06, P06 and C01 through C05. Hardware measurement, Android readiness, Homebrew and Mac eligibility can advance independently when their listed prerequisites are met. No date estimates assume a team size or access to particular hardware.

## Prompt for a small model

Copy this into a coding session at the root of the Fedora `conjunction` repository. It needs Python 3.9 or later and no packages. A fresh session can resume from the same files.

```text
Run python docs/stock/next.py next. Work on the one printed task only.
Read its named source files and applicable repo guardrails. Reproduce the
problem or add a failing check first. Make the smallest complete change.
Use the task's check recipe and prove every listed outcome. Keep raw evidence.
Write its progress record as described below, run the checker and inspect
git diff --check and git status. Never claim an unrun test, change a gate,
silently drop a platform or mark a mock as real hardware.
If blocked, record what failed and the precise next action. Run next again
for independent work. Repeat until the requested scope is complete or all
remaining work is blocked. On context pressure leave a resumable record.
```

```sh
python docs/stock/next.py check
python docs/stock/next.py next
python docs/stock/next.py show A02
python docs/stock/next.py status
python -B docs/stock/test_next.py
```

`show` previews even a locked task. Only `next` selects work. It resumes a ready task marked `working` before picking a new one. Resolve a blocked task by updating its record to `working` once the missing condition changes. The reader never runs commands from the plan or writes progress for you. This is a sequence and evidence check. Someone still has to inspect the evidence.

## Working rules

Work inside the Fedora repository containing `os/Containerfile`. Verify `git rev-parse --show-toplevel` and `git status --short` first. Preserve unrelated work. Use [master rules L01 to L20](../MASTER-SPEC-2026.md) where applicable, particularly Qt D-Bus `QDBusVariant`, LayerShell initialization, XWayland, sealed prefixes and LF endings. Preserve accessibility, documents, undo, offline Linux use and dual boot. Do not install to the development host or use a personal disk for destructive tests. No new persistent polling service, unreviewed privileged installer or automatic upload.

Read the task's source before relying on historical docs. For each touched language run its build and tests as well as the named recipe. A recipe is a minimum. Build new test fixtures when the existing suite cannot prove the behavior. Split large tasks into testable changes in the same record. After each step save the remaining assertions and a recovery path. Revert only your failing change or restore a disposable snapshot. Do not reset unrelated edits.

## Check recipes

| Key | Required action |
|---|---|
| DOC | Check paths, versions and primary sources against the checkout. Run `python docs/stock/next.py check` and `git diff --check`. Save an inventory or decision with evidence and unknowns. |
| PY | Run `python3 -m pytest tests/test_stock_bench.py -q` after creating the specified tests, then `python3 -m pytest tests -q`. Save actual output and one manually recomputed pair. |
| RUST | In Linux or WSL run `cargo test -p conjunction-core --locked` and `cargo test --workspace --locked`. Include the named negative and interruption cases. Test real provider behavior in a disposable guest when applicable. |
| QT | In the Fedora 45 builder set `part` to each changed CMake project, then run `cmake -S "$part" -B "/tmp/cj-$part"` and `cmake --build "/tmp/cj-$part" -j2`. Deploy only to the test session, run supported overflow audits, exercise the flow, inspect captures, errors, keyboard and focus. Include VM steps. |
| VM | Inspect `scripts/dev-vm-loop.sh` for local paths first. Use an isolated Fedora guest or the required real endpoint. Record image digest, runtime versions, exact actions, exit output, saved files and a negative case. For Mac work use an eligible physical Mac. Mock output cannot pass. |
| LAB | Run the E4 protocol on physical hardware. Attach raw pairs, replay, sensor uncertainty, summary, failures and decision for each applicable E1 limit. No VM wattage, single sample or unsupported hardware substitution. |
| IMAGE | On a disposable builder follow the repository README Quickstart per architecture, run `bootc container lint --fatal-warnings` in the image build, then boot and exercise the built digest. Keep installer, rollback and offline evidence. Never target the host drive. |

## Progress record

Write one UTF-8 JSON object per task in `docs/stock/progress/ID.json`. Use the exact lowercase state `working`, `blocked` or `passed`. An absent file means pending. Keep redacted proof as nonempty ordinary files under `docs/stock/evidence/ID/`. For large private traces keep a redacted index with immutable artifact location, digest, access instructions and the actual measured summary. Never include credentials, personal documents or raw device identifiers. Keep shareable records and evidence together across machines.

```json
{
  "state": "working",
  "summary": "Inspecting the image inventory. Runtime versions still need confirmation.",
  "next": "Compare installed package output with the pinned Containerfile."
}
```

For `passed` replace `next` with `revision`, `environment`, `commands`, `observed` and `evidence`. The first four are nonempty strings describing the tested source revision or tree digest, device, exact commands and results. The last is a nonempty list of file names relative to that task's evidence directory. Include measured values, failure cases and recovery in the evidence. When a prerequisite changes, invalidate affected records before resuming. A valid record cannot establish whether the commands actually ran. The release reviewer must match the artifacts to the shipping digest.

## Ambitious target and proof

The [be-delusional skill](https://github.com/DannyMac180/skills/tree/a2d3ed4bec23a5ca2fb32507a192416cb799d20d/be-delusional) is DannyMac180's implementation of [Poteto's prompt](https://x.com/poteto/status/2126754224843473374). A small timer adjustment would still pay for idle work. The harder target is to eliminate that work at the source.

```text
Against the pinned A image, remove at least 90% of self-scheduled idle
wakeups from the shell and app service. Launch zero periodic query helpers.
Leave zero unrequested compatibility workers after the last app quits.
Keep every tested app, document, accessibility and recovery flow working.
Prove it with paired laptop runs, process traces and saved-output checks.
If the full reduction is out of reach, name each remaining wake source,
show why removing it breaks a named test and report the best measured
result. Never relabel a missed threshold as a pass.
```

## Implementation references

- [Waydroid kernel probes](https://docs.waydro.id/debugging/getting-essential-information), [APK compatibility](https://docs.waydro.id/usage/install-and-run-android-applications), [window properties](https://docs.waydro.id/usage/waydroid-prop-options) and [GPU fallback](https://docs.waydro.id/faq/get-waydroid-to-work-through-a-vm) guide A01 through A05.
- [Proton](https://github.com/ValveSoftware/Proton), [Flatpak permissions](https://docs.flatpak.org/en/latest/sandbox-permissions.html) and [Homebrew on Linux](https://docs.brew.sh/Homebrew-on-Linux) describe the upstream boundaries for W02 and the Software adapters.
- [Apple guest installation](https://developer.apple.com/documentation/virtualization/installing-macos-on-a-virtual-machine), the [macOS agreement](https://www.apple.com/legal/sla/docs/macOS27.pdf) and the [reported Linux experiment](https://github.com/merckhung/macos_gg_qemu) inform M01. Confirm the terms and capabilities of the specific release before implementation.
