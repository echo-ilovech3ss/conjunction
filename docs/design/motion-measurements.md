# Motion measurements

## What the timings mean

On December 14, 2026, we recorded macOS 27.2.1, build 26B131, on Apple silicon. The display was 1800 by 1169 logical points with a maximum refresh rate of 120 Hz. Reduce Motion was off. The captures use ScreenCaptureKit presentation timestamps. Some adjacent samples are farther apart than a single refresh. All distances below use logical points. All times use milliseconds.

The numbers describe visible movement. The time between a request and the first changed frame varies with launch, layout and compositor scheduling. We excluded that delay when fitting motion and kept it in the raw recordings. A fitted duration is an implementation target. There is no way to infer an exact system animation constant from a recording alone.

## Windows

We opened a solid color AppKit document with horizontal reference lines against a contrasting background. We then minimized, restored and closed it. We recorded two cycles for each of three frames. The top left coordinates below use the top left of the screen as the origin.

| Origin | Size | Minimize top error | Restore top error |
| --- | --- | --- | --- |
| 245, 314 | 810 by 520 | 1.01%, 0.82% | 0.65%, 0.52% |
| 655, 358 | 710 by 590 | 0.75%, 0.96% | 0.78%, 0.67% |
| 411, 291 | 970 by 704 | 0.79%, 0.72% | 0.79%, 0.67% |

We read the leading edge and both ends of each visible row. We excluded the first 16 and last 15 rows, sampled every tenth row, and used a common fit to locate the start of the bend for each trial. Restore runs backward on the same time axis. The table gives the root mean square error in the top edge as a percentage of its travel to the Dock. The model uses a target spanning x = 1522 to 1608. Across 24,217 sampled rows, the pooled root mean square error of the left and right edges was 4.81 points. The mean of the 12 individual errors was 4.76 points.

We also evaluated the compiled model on a separate minimize and restore with the target at x = 1474 to 1570. Across 3,522 rows, lateral errors were 10.89 points on minimize and 6.17 on restore. Top edge errors were 1.76% and 0.59% respectively. Destination size, onset alignment and the last few clipped rows affect the result.

We compared rendered pixels separately at the second target. For each late frame with the top edge at or below y = 600 on the Mac, we selected the KWin frame with the closest top edge and compared overlapping screen rows. The lateral root mean square error was 9.00 points on minimize and 8.62 on restore. Matching by height measures the contour independently of frame timing. The side by side video instead aligns the onset of motion, uses a common crop and color scale, and holds each captured sample until the next one. The largest gaps between KWin samples were 31.4 ms on minimize and 19.8 ms on restore.

The first visible opening frame was opaque at about 98.56% of final width. The fitted opening lasts 110 ms. Closing shrinks toward 95.4% and loses contrast over 120 ms. The model in `motion_geometry.h` keeps the center fixed in local window coordinates.

The Genie bend begins before vertical travel. The visible interval was about 445 ms. Conjunction uses a reversible 450 ms path. The delay before vertical travel depends on the window height divided by the distance to the Dock, about 87 to 122 ms across the captured geometry. The bend uses each row's destination height. A half cosine extends 3% beyond the clip line and is normalized to end at the tile. Width and lateral offset change with elapsed travel and taper near the destination. This keeps the edges in order as the narrow strip widens near the bottom. The compositor crops the texture before subdividing it.

A minimized thumbnail can appear after the app icon has already supplied a destination. Conjunction blends in the new rectangle over up to 90 ms and ignores new destinations in the last 40 ms. These limits are local choices.

## Dock

We queried the Accessibility frames of the Dock children before, during and after pointer movement. A regular resting slot was 105 points wide, a separator was 47.25, and the largest slot was 132. The two neighboring tiles shared an edge. Moving that edge once accounts for both width and displacement, including fractional separator slots. See the equation in [the motion specification](SPEC.md#32-dock-magnification).

For the 288 recorded position and width values in the geometry check, the maximum absolute error was below 0.005 points and the root mean square error was 0.00193 points. This checks steady positions at the recorded pointer coordinates. It does not establish the speed of a running desktop. The measured reveal had a dwell near 280 ms followed by a slide near 300 ms. The 16 ms tracking target follows the observed response to pointer changes.

We launched calibration applications with different delays before the first window. One bounce takes about 700 ms. A 105 point slot rose 25 points and a 132 point slot rose about 31. The shell scales a parabolic arc with the current slot width. It finishes the current arc after the first window appears and stops after eight cycles if no window appears. The cap is a local policy.

The shell hides the tooltip until the Dock finishes sliding in, including after a reversal. At double magnification the context menu previously covered 76 points of an enlarged icon in the interaction test. The menu now reserves 10 points above the maximum icon bounds. The layer window keeps that space through the exit fade.

## Controls and shell

| Transition | Observations and implementation |
| --- | --- |
| Menu | The first visible frame was already open. Keep its rows for the 120 ms fade on close. |
| Sheet | Travel is about 26 points. Use 200 ms to open and 140 ms to retract. The content and hit area move together. |
| Popover | Scale starts at 0.60, reaches about 1.019 at 167 ms, then settles at 320 ms. Close takes 80 ms. |
| Modal alert | Peak scale was 1.20 at 300 ms. It settled over another 150 ms. The OK action removed the dialog without a visible exit. Opacity uses a fit to color contrast. |
| Control Center | Geometry settles over 175 ms, faster than the 300 ms fade. Close takes 200 ms. |
| Notification Center | Four entries and four exits gave fits of 380 ms and 230 ms. Rounded cubic control points gave horizontal root mean square errors of 3.32 to 4.22 points on entry and 2.75 to 4.78 points on exit. |
| Applications | The panel starts oversized, shrinks slightly past its resting size and settles over 300 ms. It fades in over 100 ms and closes in 90 ms. |
| Quick Search | The 80 ms dismissal was visible after collapsing Applications. The standalone shortcut was disabled, so the previous 170 ms opening remains provisional. |
| Mission Control | Eight transitions averaged 76% of travel at 100 ms and 97% at 200 ms. The composite preview uses a 400 ms fit. The Wayland session delegates to KWin Overview, whose base duration in the tested version is 300 ms times the global speed factor. We left the global speed alone. |

The native notification banner did not appear in the calibration capture. Banners reuse the Notification Center travel curves. The short entry fade, row reflow and retention through replacement are local choices. We did not independently measure Scale minimize, magnification entry and exit with auto hide off, Spaces swipes, or reduced motion on this Mac. Other overlays share the nearest control timing. The 180 ms reduced motion fade is a Conjunction accessibility choice.

## Keeping the layers together

Qt Quick samples the transformed bounds and the product of ancestor opacities after advancing animations. During scene synchronization the shell sends a list of regions on the same Wayland connection as the window buffer. The KWin effect applies the list on that surface's commit. An omitted list preserves the last one. An explicit empty list clears it. The glass draw respects the compositor's damage region so a menu bar repaint cannot cover a stationary card. The shell releases pointer and keyboard grabs as soon as dismissal starts, even while the exit is visible.

The shell uses KWayland and Qt Wayland Client when available. Older builds or compositors without `conjunction_glass_v1` use the existing D-Bus messages. A separate shell build without KWayland sent 32 region updates and eight clears across four panels. D-Bus cannot guarantee delivery with the corresponding pixels. The matching Fedora builder needs `wayland-devel` and `kwayland-devel`. Rebuild both the shell and the KWin effect together.

## Panel response under load

We delayed media and notification replies and slowed the application registry on the Mac. The table gives the median time in milliseconds for the shell to acknowledge an open request. We timed the first request in each trial. The animation can continue after the reply.

| Panel | Trials per build | Before | After |
| --- | --- | --- | --- |
| Control Center | 5 | 825 | 7 |
| Notification Center | 3 | 406 | 1 |
| Applications | 3 | 479 | 5 |

The shell now requests media properties together and reads notification history asynchronously. Late replies cannot replace newer media information or restore cleared history. The first application scan still runs at startup to identify Dock items. Later scans run on a worker thread while the panel uses the last catalog.

In a separate Wayland run, Control Center and Notification Center both disappeared before the delayed services replied. Applications began closing while the catalog scan was still running. The `panel_bus` test checks dismissal and stale replies on a private session bus.

## Repeating the checks

Run these from the repository root on the Fedora build image with Qt 6, its Quick Test runner, D-Bus and the KWin development packages. Each directory is a separate CMake project. The notification integration test starts a private bus and stores its history in a temporary directory.

```sh
set -eu
for project in conjunction-design conj-shelld conj-notificationd kwin
do
    timeout 60 cmake -S "$project" -B "build/$project" -G Ninja -DBUILD_TESTING=ON
    timeout 180 cmake --build "build/$project" --parallel 3
done
for project in conjunction-design conj-shelld conj-notificationd kwin
do
    timeout 60 ctest --test-dir "build/$project" --output-on-failure --no-tests=error
done
```

For another capture, repeat the three document sizes above on a display with the same logical size. Record event and presentation timestamps separately. Track the top edge and width against visible elapsed time, including a second run at a different destination. Record the Dock at rest and after each pointer position settles. Preserve any gaps in the recording and compare intermediate frames as well as endpoints.

The compositor checks used a Fedora 45 aarch64 VM, Qt 6.12.1 and KWin 6.8.4 on a virtual Wayland output with Mesa software rendering. A test effect recorded the framebuffer after drawing. We checked the installed shell QML and both plugins against the build, then exercised the shell, decoration, bridge and notification service together in isolated sessions. We checked minimize and restore, interruption, a short pointer visit to the Dock edge, reversing a hide, context menus at normal and double magnification, reduced motion and expiry during banner entry. Reloading glass during motion passed three consecutive trials.

In the decorated window capture the center of the visible lower edge was x = 740.5 on the last minimize frame and first restore frame. The shell reported a thumbnail center of x = 746.30. The Dock covered the bottom of the transition, so the visible pixels alone cannot establish the final position. The VM used fallback icons for Firefox and Discover.

The VM cannot establish hardware frame pacing or touchpad behavior. Offscreen tests cover logic, geometry and lifecycle. They do not exercise the compositor. The Mac captures and VM frame files stay outside the source tree.
