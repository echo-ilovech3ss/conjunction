# Memory, power and responsiveness | Acceptance sheet

These are proposed engineering limits. No hardware results have been collected for this plan. Freeze the methodology before changing code. Keep failed and inconclusive runs. A release cannot move a target to make a test green.

## E1. Budgets

Primary reference is an 8 GiB x86_64 integrated-GPU laptop with SSD at 1080p60. Repeat on 16 GiB integrated graphics, hybrid NVIDIA and a real aarch64 laptop. Record actual models before making claims. A 4 GiB machine is a stress test for core Linux, not an Android or VM support claim. Use the same power profile, display, driver and app builds in each comparison.

| Metric | Proposed release limit | Stretch |
|---|---|---|
| Stock desktop, five minutes after login | Total used memory at most 1.5 GiB, Conjunction-owned process PSS at most 180 MiB | 1.1 GiB and 120 MiB |
| Closed compatibility and store components | No worker, Wine server, Android guest, brew, stream or VM attributable to a closed task without a grant. At most 8 MiB incremental PSS in shared services over a build without adapters | 4 MiB |
| Settled shell and app service | Combined idle CPU below 0.5% of one core. Zero periodic helper launches or unchanged glass submissions. At most 0.2 self-scheduled wakeups/s | 10x fewer self-scheduled wakeups than baseline and below 0.1/s |
| Idle whole laptop | At most 0.30 W above matching stock Kinoite and no regression over current Conjunction beyond measurement tolerance | Match or beat Kinoite |
| Fixed 30-minute mixed trace | At most 3% more Wh than current Conjunction for identical completed work | 15% less Wh |
| Software open on 100,000 offers | Up to 120 MiB incremental PSS, search p95 at most 100 ms, key-to-first-feedback p95 at most 50 ms | 80 MiB and 50 ms search |
| Launch, ready for input | Warm native editor p95 at most 1 s, warm Wine editor 3 s, provisioned stopped Android 12 s, warm Android 2 s | Halve each latency |
| Runtime overhead | Android idle session before opening an app at most 1 GiB incremental host used memory. Wine test editor plus helpers at most 350 MiB PSS. Remote viewer at 1080p at most 250 MiB PSS | Reduce each by 25% |
| Quit and recover | Within 90 s of last eligible close, zero ungranted workers and at most 32 MiB residual summed PSS above prelaunch after 20 cycles | 16 MiB |
| Interactive motion | At least 99% of presented intervals within 1.5 refresh periods in a 60 Hz Dock and overview trace, no input stall over 100 ms | Repeat at 120 Hz |
| Sleep | Eight-hour closed-lid drain at most 1% of full charge per hour and within 0.1 percentage point/h of matched base. No unintended runtime wake | Below 0.5%/h |

Use absolute limits on the primary reference. Publish separate measurements and paired regressions by hardware family. An unsupported sensor yields unknown. Do not average a bad GPU into a passing fleet. Proposed stretch failure does not excuse a release-limit miss. Compare new-only workloads with the same runtime and app launched directly on the same device. Keep incremental integration overhead within 5% Wh over the direct run. For a remote session disclose client, network conditions and host measurements separately. An unmetered host cannot support a total-energy claim.

## E2. Runtime policy

No per-provider resident agent. Reuse the current session service. Start transient systemd units for work and subscribe to state changes. Map one session to one installation or a shared runtime with explicit references. Account Android's system container and user session together, avoiding duplicate counts. Keep app and helper units identifiable. Track foreground, audio, call, transfer, installer and user-granted background leases. Losing focus alone never authorizes termination.

| Event | Action |
|---|---|
| Search, preview or boot | Read local metadata only. Do not initialize a prefix, interpreter, network stream or container |
| First actual launch | Acquire one start lock, check prerequisites and space, join concurrent requests, show progress and allow cancel. Release locks after errors |
| Last eligible close | Start a single monotonic grace deadline. Balanced 30 s, Saver 5 s, Performance 60 s. Reopen cancels it. Quit the owned runtime gracefully and verify exit |
| Ongoing call, download, playback, unsaved window or installer | Keep it running. Display reason, duration and a safe stop action. Never drop a call to meet a budget |
| Suspend, resume or logout | Flush journal, pause optional work, stop capture, reconcile leases and devices once on return. Do not replay a completed install or resurrect a closed guest |
| Stop fails | Show the blocking process and mark a leak in evidence. Offer explicit Force Quit with a loss warning. Never kill by global process name |

Subscribe to the existing power-profile provider, UPower and logind. Do not start competing governors. Balanced preserves normal glass and animation. Saver pauses background downloads, slows invisible work to zero, reduces expensive blur and avoids waking a discrete GPU. Performance keeps effects only during visible changes. Do not change refresh rate, suspend inhibitors or GPU routing behind the user's back. Per-app overrides are visible and removable. Accessibility always applies.

Use cgroup v2 accounting and pressure events. Initial policy for lab tuning is memory `some` stalls above 200 ms in 2 s for two consecutive windows or below 10% available RAM. Trim thumbnail and search caches, stop prefetch, pause new background jobs and release eligible idle sessions. At `full` stalls above 100 ms in 2 s or below 5% available, defer new heavy launches with an explanation. Offer a resource view, preserve the foreground and unsaved work. Recover after 30 s below pressure with over 15% available. Implement with PSI triggers and one-shot checks during pressure, never a permanent high-frequency sampler.

Start with a soft `MemoryHigh` of 20% of physical RAM for Android background work and 256 MiB for the catalog builder. Keep interactive work out of background throttles. Validate delegation, page-cache behavior, swap and real low-memory transitions before tuning. Never apply a blind hard cap to a whole session. Keep Fedora's zram and OOM policy as controls. Test changes independently. Bound icon cache to 32 MiB decoded, 256 MiB on disk, paginate 40 rows, pause offscreen decodes and evict by recency. Do not purge installs, rollback images or user data as cache.

## E3. First changes to measure

At `c1dd527`, inspect these paths again before editing. The arithmetic below is a schedule estimate and does not measure CPU wakeups or wattage.

| Source | Current work | Proposed change and regression test |
|---|---|---|
| `conj-shelld/src/shell_state.cpp`, `onTimeTick` | 1,000 ms timer for minute-only text, about 3,600 calls/hour | Single-shot aligned to next visible boundary. Realign on resume, timezone, manual clock and DST changes. Seconds only when shown. About 60 calls/hour by default |
| Same file, `refreshHardwareState` | Every 5 s scans Trash and devices and starts `wpctl` and `nmcli`, about 1,440 combined starts/hour before extra refreshes | Read initial state once. Subscribe to PipeWire or WirePlumber, NetworkManager, BlueZ, UPower, MPRIS, udev and Trash changes. Resubscribe on service restart. Detect absent devices without retry loops |
| `conjunction-core/src/watcher.rs`, `run_watch_loop` | Linux inotify poll has a 250 ms idle timeout, about 14,400 timeout opportunities/hour | Block on inotify plus an interruptible stop descriptor. Use deadlines only while debouncing or retrying. Exercise overflow, atomic rename, partial copy and immediate shutdown |
| `kwin/effects/liquidglass/liquidglass_effect.cpp`, `SetRegions` and `ClearRegions` | Requests full repaint on updates | Ignore equal state. Invalidate the union of previous and new bounds expanded for sampling. Track background damage, overlap, scale, screen changes and removal. Permit full damage on true global changes |
| `conj-shelld/src/shell_state.cpp`, `m_glassFlushTimer` | A 16 ms single-shot coalescer | Keep coalescing. Verify idle traces before changing it. Never infer continuous rendering from the interval alone |

Bound any unavoidable fallback to a diagnosed missing event source, visible UI and exponential backoff. Preserve manual refresh. No blocking process wait on the render thread. Test unplugging a headset, changing volume elsewhere, Wi-Fi roaming, restarting a service, deleting a file and closing a menu during a refresh. Require correct visible state within one second of the underlying event.

## E4. Reproducible benchmark

1. Pin three images. A is unmodified Conjunction `c1dd5270e84cff26ebc78aeb20406f4d7d2f3bc5` or a documented reproducible replacement, B is the candidate and K is matching upstream Kinoite. Save the actual OCI digests, kernel, firmware, BIOS settings, GPU driver, screen, CPU governor, battery health, services and workload hashes. A rebuild from moving feeds does not recreate A automatically.
2. Use real hardware on battery, fixed 150-nit screen or recorded calibrated equivalent, 60 Hz, keyboard lights off, same Wi-Fi, local replay server, Bluetooth state, room temperature within 2 C and charge between 40% and 80%. Stabilize thermals and finish updates and indexing. Reboot each run, settle five minutes. Alternate order AB then BA and KB then BK. Run at least five paired comparisons per workload and three paired overnight sleeps.
3. Idle for 20 minutes with no input. Separately replay 30 minutes consisting of 10 minutes local document editing, 10 minutes fixed local 1080p video with audio, five minutes of Files preview and workspace movement, then five minutes idle. Replay 10-minute Windows, Android and paired-Mac tasks individually. Match typed actions, decoded frames, completed saves and quality. Check returned file hashes and failures.
4. For launch tests do 20 independent runs per route and state. Separate first provision, cold provisioned, warm and reopen. Start at activation and stop at accepted scripted input, not splash. Report nearest-rank p95 and median. Test 20 open/quit cycles with no grant and with a background audio grant. Repeat the mixed trace with two providers under pressure.
5. Read battery energy at both ends from `/sys/class/power_supply/BAT*/energy_now` in microWh where available. Sum valid discharging batteries. Wh = drop / 1,000,000. Average W = Wh / elapsed hours. Reject charging, counter resets and gaps. Otherwise use a calibrated inline meter with charging disabled and the same method in both arms. RAPL, CPU time and a VM are diagnostic only. Repeat with longer windows if counter resolution masks the limit.
6. Use `MemTotal - MemAvailable` for whole-host used memory. Separately sum `Pss` in `/proc/PID/smaps_rollup` once per unique process in the named units. Record `memory.current`, `memory.peak`, `memory.events`, swap, GPU memory and PSI separately. Never add cgroup totals to PSS. Sample memory at five-second intervals in a separate instrumented replay, report settled median and peak. For idle memory limits use the settled median. For active ceilings use peak. Record unreadable PIDs as missing evidence.
7. Measure CPU from cgroup `cpu.stat` usage delta divided by wall microseconds. Count timer expirations and helper execs by source in separate traces with perf or equivalent and application counters. Record compositor damage and frame presentation timestamps. Mark observer overhead. Never leave profiling enabled in a stock image.
8. Keep all paired values. Compare medians of paired differences and report min, max and a paired 95% bootstrap interval with fixed seed and 10,000 resamples. For percentages compute per pair before aggregation. Require the upper bound plus instrument uncertainty within the allowed increase. For "no regression" allow at most 0.10 W above A. For minimum improvements use the lower bound. Inconclusive results require more pairs or a better meter. Report failures even if a median passes.

Store redacted raw runs, traces, replay script, summary, meter tolerance and hashes together. Required run fields are `run_id, pair_id, order, image_digest, commit, device, profile, scenario, app_versions, runtime_versions, start, elapsed_s, energy_start_uWh, energy_end_uWh, uncertainty_Wh, host_used_MiB, pss_MiB, cpu_us, wakeups, frame_intervals_ms, ready_ms, completed, errors, artifact_paths`. Use explicit missing values with reasons. Never fill absent readings with zero.

References for implementers include [Linux PSI](https://docs.kernel.org/accounting/psi.html), [cgroup v2](https://docs.kernel.org/admin-guide/cgroup-v2.html) and [power supply units](https://docs.kernel.org/power/power_supply_class.html).
