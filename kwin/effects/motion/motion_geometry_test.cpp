#include "motion_geometry.h"

#include <cstdio>
#include <cstdlib>

using namespace Conjunction::Motion;

static void check(bool ok, const char *label)
{
    if (!ok) {
        std::fprintf(stderr, "Failed check %s\n", label);
        std::exit(EXIT_FAILURE);
    }
}

static void near(double actual, double expected, double tolerance, const char *label)
{
    if (!(std::abs(actual - expected) <= tolerance)) {
        std::fprintf(stderr, "%s expected %f, got %f\n", label, expected, actual);
        std::exit(EXIT_FAILURE);
    }
}

int main()
{
    const QRectF frame(245, 314, 810, 520);
    const QRectF tile(1522, 1100, 86, 69);
    const auto first = opening(frame.size(), 0);
    near(first.sx, 0.98556, 0.001, "first visible width");
    near(first.opacity, 1, 0, "opaque on open");
    near(first.sx * 405 + first.offset.x(), 405, 1e-8, "local center");
    near(opening(frame.size(), 50 / openMs).sx, 0.99645, 0.001, "open at 50 ms");
    near(opening(frame.size(), 110 / openMs).sx, 1, 1e-8, "settled open");
    near(closing(frame.size(), 60 / closeMs).sx, 0.98685, 0.002, "close at 60 ms");
    near(closing(frame.size(), 60 / closeMs).opacity, 0.196, 0.025, "close contrast at 60 ms");
    near(closing(frame.size(), 120 / closeMs).opacity, 0, 1e-8, "closed");

    // Measured top, visible height and row bounds in screen coordinates.
    const auto sample = [&](QRectF source, double ms, int top, int height, int row, int left, int right) {
        const Genie warp(source, tile, ms);
        const double y = source.y() + warp.map(0, 0).y();
        near(y, top, 8, "document top");
        near(std::min(source.height(), warp.clipY(0, source.height())), height, 8, "visible rows");
        near(source.x() + warp.map(0, row + 0.5 - y).x(), left, 12, "row left");
        near(source.x() + warp.map(source.width(), row + 0.5 - y).x(), right, 12, "row right");
    };
    sample(frame, 149.97, 365, 520, 621, 463, 1146);
    sample({655, 358, 710, 590}, 231.76, 552, 590, 848, 1231, 1518);
    sample({411, 291, 970, 704}, 355.17, 923, 246, 1049, 1467, 1595);

    // Check the lower bend independently of vertical travel. These rows
    // were recorded about 200 ms into two different window sizes.
    const auto bendSample = [&](QRectF source, double ms, int screenRow, int left, int right) {
        const Genie warp(source, tile, ms);
        const double row = screenRow + 0.5 - source.y() - warp.map(0, 0).y();
        near(source.x() + warp.map(0, row).x(), left, 10, "lower bend left");
        near(source.x() + warp.map(source.width(), row).x(), right, 10, "lower bend right");
    };
    bendSample(frame, 199.97, 956, 1163, 1435);
    bendSample({655, 358, 710, 590}, 198.42, 1044, 1446, 1572);

    // Below the middle of the visible document the contour is already
    // narrowing, even before the last rows have reached the crop line.
    bendSample({655, 358, 710, 590}, 248.42, 1016, 1466, 1582);
    bendSample({655, 358, 710, 590}, 265.09, 1026, 1474, 1585);

    // At the same screen height, a row nearer the top of the document
    // trails the bend of a row nearer the bottom. Check the late contour.
    const Genie late(frame, tile, 333.30);
    const double lateRow = 1028.5 - frame.y() - late.map(0, 0).y();
    near(frame.x() + late.map(0, lateRow).x(), 1428, 3, "late left edge");
    near(frame.x() + late.map(frame.width(), lateRow).x(), 1560, 3, "late right edge");
    const QRectF mirror(2 * frame.center().x() - tile.right(), tile.y(), tile.width(), tile.height());
    const Genie mirrored(frame, mirror, 333.30);
    near(mirrored.map(frame.width(), lateRow).x() + late.map(0, lateRow).x(), frame.width(), 1e-8,
         "left and right Dock targets mirror one another");

    check(Genie(frame, tile, 0).map(-20, -12) == QPointF(-20, -12), "preserve shadow margins");
    const Genie early(frame, tile, 75);
    check(early.map(0, 520).x() > 100 && early.map(0, 520).y() == 520, "bend before descent");
    const QPointF shift(-2200.25, -1040.5);
    const Genie shifted(frame.translated(shift), tile.translated(shift), 310);
    const Genie cropped(frame, tile, 310);
    check(shifted.map(200, 50) == cropped.map(200, 50), "origin independent");
    // The shell receives KWin's minimize signal before it adds the thumbnail.
    // Check the two rectangles and report lag from the 1120 x 740 output.
    const QRectF app(668, 665, 54, 54);
    const QRectF thumbnail(721.46, 673.96, 49.68, 41.04);
    for (const auto kind : {AnimKind::Genie, AnimKind::Scale}) {
        Animation landing{};
        landing.kind = kind;
        landing.path = {kind == AnimKind::Genie ? genieMs : 203., 115};
        landing.iconRect = app;
        const auto pose = landing.transform(frame);
        landing.retarget(thumbnail);
        check(landing.dockRect() == app, "new thumbnail does not jump on arrival");
        check(landing.transform(frame).offset == pose.offset, "no scale discontinuity");
        landing.path.advance(35);
        const QRectF between = landing.dockRect();
        check(between.x() > app.x() && between.x() < thumbnail.x(), "approach new thumbnail");
        landing.path.backwards = true;
        landing.retarget(app);
        check(landing.dockRect() == between, "restore ignores the disappearing thumbnail");
        landing.path.backwards = false;
        landing.path.advance(70);
        check(landing.dockRect() == thumbnail, "land at the actual thumbnail");
        Animation closingDuringLanding{};
        closingDuringLanding.kind = AnimKind::Close;
        landing.path.positionMs = 150;
        closingDuringLanding.retainPose(landing, frame);
        if (kind == AnimKind::Genie) {
            check(closingDuringLanding.dockRect() == between, "freeze displayed destination on close");
        }
    }
    const double boundary = cropped.clipY(-24, 544);
    check(boundary > 0 && boundary < 520, "partial crop");
    check(cropped.map(0, boundary) + frame.topLeft() == tile.bottomLeft(), "left destination");
    check(cropped.map(810, boundary) + frame.topLeft() == tile.bottomRight(), "right destination");
    for (int ms = 0; ms < genieMs; ms += 5) {
        const Genie shape(frame, tile, ms);
        const auto lastRow = std::min(frame.height(), shape.clipY(0, frame.height()));
        double previousWidth = frame.width();
        for (int i = 0; i <= 100; ++i) {
            const double row = lastRow * i / 100;
            const double width = shape.map(frame.width(), row).x() - shape.map(0, row).x();
            check(width >= tile.width() - 1e-8, "no pinching through the destination");
            check(width <= previousWidth + 1e-8, "no flare near the clip line");
            previousWidth = width;
        }
    }
    near(cropped.map(100, 100).y() - cropped.map(100, 0).y(), 100, 1e-8, "preserve vertical spacing");
    const Genie above(frame, {100, 40, 60, 60}, 330);
    check(above.movesUp(), "top Dock");
    near(above.map(0, above.clipY(-20, 540)).y() + frame.top(), 40, 1e-8, "upward crop");
    near(Genie(frame, tile, 450).clipY(-20, 540), 0, 1e-8, "no document rows at end");

    Timeline path{genieMs};
    path.advance(310);
    path.backwards = true;
    check(Genie(frame, tile, path.positionMs).map(0, 25) == cropped.map(0, 25), "reverse without jump");
    path.advance(235);
    check(Genie(frame, tile, path.positionMs).map(0, 520) == early.map(0, 520), "retrace");
    path.backwards = false;
    path.advance(500);
    check(path.done() && path.positionMs == 450, "minimized");
    path.backwards = true;
    path.advance(500);
    check(path.done() && path.positionMs == 0, "restored");
    Animation fade{};
    fade.kind = AnimKind::Fade;
    fade.path = {fadeMs, 70};
    const auto partial = fade.transform(frame);
    check(partial.opacity > 0 && partial.opacity < 1 && !fade.redirected(), "opacity only");
    check(partial.sx == 1 && partial.sy == 1 && partial.offset.isNull(), "no reduced motion transform");
    fade.path.backwards = true;
    near(fade.transform(frame).opacity, partial.opacity, 0, "continuous reverse fade");
    fade.path.advance(70);
    near(fade.transform(frame).opacity, 1, 0, "fully visible after reverse fade");

    Animation scale{};
    scale.kind = AnimKind::Scale;
    scale.iconRect = tile;
    scale.path = {203, 203};
    check(scale.redirected() && !scale.warped(), "scale paints the full texture");
    const auto end = scale.transform(frame);
    check(end.offset + frame.topLeft() == tile.topLeft(), "scale uses local offset");
    near(end.sx * frame.width(), tile.width(), 1e-8, "scaled width");
    near(end.opacity, 0, 0, "scale fades out");
    scale.path.positionMs = 118;
    const auto shrinking = scale.transform(frame);
    Animation scaleClose{};
    scaleClose.kind = AnimKind::Close;
    scaleClose.path = {closeMs};
    scaleClose.retainPose(scale, frame);
    check(scaleClose.redirected() && !scaleClose.warped(), "scale retains its texture while closing");
    const auto resumed = scaleClose.transform(frame);
    check(resumed.offset == shrinking.offset && resumed.sx == shrinking.sx && resumed.sy == shrinking.sy,
          "no jump on close during scale");
    near(resumed.opacity, shrinking.opacity, 0, "preserve interrupted scale opacity");
    scaleClose.path.advance(60);
    const auto halfway = scaleClose.transform(frame);
    near(halfway.offset.x() + halfway.sx * 405, shrinking.offset.x() + shrinking.sx * 405, 1e-8, "scale close center x");
    near(halfway.offset.y() + halfway.sy * 260, shrinking.offset.y() + shrinking.sy * 260, 1e-8, "scale close center y");
    check(halfway.opacity < shrinking.opacity && halfway.opacity > 0, "close fades the scaled image");
    scaleClose.path.advance(60);
    near(scaleClose.transform(frame).opacity, 0, 0, "interrupted scale fades out");
    Animation openingWindow{};
    openingWindow.kind = AnimKind::Open;
    openingWindow.path = {openMs};
    scaleClose.retainPose(openingWindow, frame);
    check(!scaleClose.redirected(), "centered open to close needs no scale texture");

    Animation interrupted{};
    interrupted.kind = AnimKind::Genie;
    interrupted.initial = first;
    interrupted.path = {genieMs};
    near(interrupted.transform(frame).sx, first.sx, 0, "interrupted open");
    interrupted.path.advance(42);
    const auto before = interrupted.transform(frame);
    interrupted.interruptedAtMs = 42;
    interrupted.path.backwards = true;
    near(interrupted.transform(frame).sx, before.sx, 0, "interrupted open reversal");
    interrupted.path.advance(42);
    near(interrupted.transform(frame).sx, 1, 0, "full size after reversal");
    Animation close{};
    close.kind = AnimKind::Close;
    close.path = {closeMs};
    interrupted.path.positionMs = 42;
    interrupted.iconRect = tile;
    close.retainPose(interrupted, frame);
    check(close.iconRect == tile && close.frozenGenieMs == 42, "frozen genie destination");
    check(close.redirected() && close.transform(frame).offset == before.offset, "retain interrupted shape");
    close.path.advance(closeMs);
    near(close.transform(frame).opacity, 0, 0, "interrupted close");
    std::puts("Window geometry and timeline checks passed");
}
