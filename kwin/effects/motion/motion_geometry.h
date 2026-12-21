#pragma once

#include <QRectF>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace Conjunction::Motion
{
inline constexpr double openMs = 110;
inline constexpr double closeMs = 120;
inline constexpr double genieMs = 450;
inline constexpr double fadeMs = 180;

// The position is the elapsed time on the original path. Changing direction
// keeps the last painted frame, including the bend and the source crop.
struct Timeline {
    double durationMs;
    double positionMs = 0;
    bool backwards = false;

    void advance(double deltaMs)
    {
        positionMs = std::clamp(positionMs + (backwards ? -deltaMs : deltaMs), 0.0, durationMs);
    }
    bool done() const { return backwards ? positionMs <= 0 : positionMs >= durationMs; }
    double progress() const { return positionMs / durationMs; }
};

struct Transform {
    double sx = 1;
    double sy = 1;
    QPointF offset;
    double opacity = 1;
};

// WindowPaintData operates after KWin has translated to the frame origin.
inline Transform centered(const QSizeF &size, double scale, double opacity = 1)
{
    const double inset = 0.5 * (1 - scale);
    return {scale, scale, {size.width() * inset, size.height() * inset}, opacity};
}

inline Transform opening(const QSizeF &size, double t)
{
    // The first visible document frame was opaque and 98.56% of full width.
    return centered(size, 1 - 0.015 * std::pow(1 - t, 2.4));
}

inline Transform closing(const QSizeF &size, double t)
{
    return centered(size, 1 - 0.046 * t * t, std::pow(1 - t, 2.24));
}

inline double cosine(double t)
{
    return 0.5 - 0.5 * std::cos(std::numbers::pi * std::clamp(t, 0.0, 1.0));
}

// Solve cubic-bezier(x1, y1, x2, y2) for y at parametric input x in [0, 1]
inline double evalCubicBezier(double x, double x1, double y1, double x2, double y2)
{
    x = std::clamp(x, 0.0, 1.0);
    auto sampleX = [&](double t) {
        const double u = 1.0 - t;
        return 3.0 * u * u * t * x1 + 3.0 * u * t * t * x2 + t * t * t;
    };
    auto sampleY = [&](double t) {
        const double u = 1.0 - t;
        return 3.0 * u * u * t * y1 + 3.0 * u * t * t * y2 + t * t * t;
    };
    double lo = 0.0;
    double hi = 1.0;
    double t = x;
    for (int i = 0; i < 12; ++i) {
        const double xEst = sampleX(t);
        if (std::abs(xEst - x) < 1e-4) {
            break;
        }
        if (xEst < x) {
            lo = t;
        } else {
            hi = t;
        }
        t = 0.5 * (lo + hi);
    }
    return sampleY(t);
}

enum class AnimKind { Open, Close, Genie, Scale, Fade };

struct Animation {
    AnimKind kind;
    Timeline path;
    QRectF iconRect;
    Transform initial;
    bool startedRestoring = false;
    bool closingScale = false;
    double frozenGenieMs = -1;
    double interruptedAtMs = 0;
    QRectF previousIconRect;
    double retargetMs = 0;

    // The app tile exists before the shell can lay out the minimized thumbnail.
    // Blend late geometry over the next few frames. Keep this on the same time
    // axis as the warp so reversing it retraces the visible path.
    QRectF dockRect() const
    {
        if (previousIconRect.isEmpty()) return iconRect;
        const double duration = std::min(90.0, path.durationMs - retargetMs);
        const double t = cosine((path.positionMs - retargetMs) / duration);
        return {previousIconRect.topLeft() * (1 - t) + iconRect.topLeft() * t,
                previousIconRect.size() * (1 - t) + iconRect.size() * t};
    }

    void retarget(const QRectF &rect)
    {
        if ((kind != AnimKind::Genie && kind != AnimKind::Scale) || path.backwards
            || path.durationMs - path.positionMs < 40 || rect == iconRect) {
            return;
        }
        previousIconRect = dockRect();
        retargetMs = path.positionMs;
        iconRect = rect;
    }

    bool warped() const { return kind == AnimKind::Genie || frozenGenieMs >= 0; }
    // Paint Scale from the complete texture too. Direct scene transforms can
    // clip parts of the source window as its origin travels towards the Dock.
    bool redirected() const { return warped() || kind == AnimKind::Scale || closingScale; }
    void retainPose(const Animation &previous, const QRectF &frame)
    {
        initial = previous.transform(frame);
        if (kind == AnimKind::Close) {
            closingScale = previous.kind == AnimKind::Scale;
            if (previous.kind == AnimKind::Genie) {
                frozenGenieMs = previous.path.positionMs;
                iconRect = previous.dockRect();
            }
        }
    }
    Transform transform(const QRectF &frame) const;
};

inline Transform Animation::transform(const QRectF &frame) const
{
    const double t = path.progress();
    const double resume = interruptedAtMs > 0 ? cosine(1 - path.positionMs / interruptedAtMs) : 0;
    switch (kind) {
    case AnimKind::Open:
        return opening(frame.size(), t);
    case AnimKind::Close: {
        auto pose = closing(frame.size(), t);
        pose.sx *= initial.sx;
        pose.sy *= initial.sy;
        // Close around the visible frame, even partway through a scale animation.
        pose.offset = initial.offset + QPointF(pose.offset.x() * initial.sx, pose.offset.y() * initial.sy);
        pose.opacity *= initial.opacity;
        return pose;
    }
    case AnimKind::Scale: {
        const auto target = dockRect();
        const double e = startedRestoring ? 1 - evalCubicBezier(1 - t, 0.16, 1.0, 0.3, 1.0)
                                          : evalCubicBezier(t, 0.25, 0.1, 0.25, 1.0);
        const double fade = std::min(1.0, (path.durationMs - path.positionMs) / 30.0);
        return {std::lerp(std::lerp(initial.sx, 1.0, resume), target.width() / std::max(1.0, frame.width()), e),
                std::lerp(std::lerp(initial.sy, 1.0, resume), target.height() / std::max(1.0, frame.height()), e),
                initial.offset * ((1 - e) * (1 - resume)) + (target.topLeft() - frame.topLeft()) * e,
                startedRestoring ? 1 - 0.6 * e : initial.opacity * (1 - 0.4 * e) * fade};
    }
    case AnimKind::Fade:
        return {1, 1, {}, initial.opacity * (startedRestoring ? evalCubicBezier(1 - t, 0.25, 0.1, 0.25, 1.0)
                                                            : 1 - evalCubicBezier(t, 0.25, 0.1, 0.25, 1.0))};
    case AnimKind::Genie:
        return centered(frame.size(), std::lerp(initial.sx, 1.0, std::max(resume, cosine(t * 4))));
    }
    return {};
}

// OffscreenEffect supplies local positions, including negative shadow margins.
// Measure each row from the edge opposite the Dock. The frame moves as a
// whole while the width depends on the row's *destination* on the screen.
class Genie
{
public:
    Genie(const QRectF &frame, const QRectF &icon, double ms)
        : width(std::max(1.0, frame.width()))
        , height(std::max(1.0, frame.height()))
        , tile(icon.translated(-frame.topLeft()))
        , upwards(tile.center().y() < height / 2)
        , distance(std::max(1.0, upwards ? height - tile.top() : tile.bottom()))
    {
        // Fits to the three measured document sizes, in both directions.
        const double ratio = std::clamp(height / distance, 0.60, 0.81);
        const double delay = 170 * ratio - 16;
        // The first changed frame already has a slight horizontal velocity.
        // Start seven milliseconds into the fitted curve and renormalize it
        // so the unminimized endpoint is still the original window.
        const double bendMs = std::max(240.0, 445 - 270 * ratio);
        const double start = cosine(7 / bendMs);
        bend = (cosine((ms + 7) / bendMs) - start) / (1 - start);
        // The edge crosses the clip line before the cosine would come to rest.
        travel = cosine((ms - delay) / (495 - delay)) / cosine((genieMs - delay) / (495 - delay));
        // The bend narrows and shifts toward the outside of the target,
        // then widens again as the rest of the document passes through.
        const double shift = tile.center().x() - width / 2;
        const double reach = std::abs(shift) / distance;
        const double direction = std::clamp(2 * shift / width, -1.0, 1.0);
        const double extent = tile.width() * (1 - travel);
        sideways = 0.26 * extent * direction * std::clamp(1 - 1.4 * (reach - 0.8), 0.0, 1.4);
        narrowing = 0.70 * extent;
    }

    // Crop the original quad before subdivision so the surviving rows retain
    // their texture coordinates. Let an overlapping window start fully intact.
    double clipY(double top, double bottom) const
    {
        const double extent = upwards ? height - top : bottom;
        const double end = distance * (1 - travel) + std::max(0.0, extent - distance) * (1 - bend);
        return upwards ? height - end : end;
    }

    QPointF map(double x, double y) const
    {
        const double row = upwards ? height - y : y;
        // As the last document row disappears, its leading shadow goes too.
        const double dest = row + (distance - std::min(0.0, row)) * travel;
        const double u = std::clamp(dest / distance, 0.0, 1.0);
        // The fitted half cosine extends about 3% past the visible clip.
        // Normalize it to end at the tile even when the Dock is on screen.
        const double blend = bend * (cosine(u / 1.03) / cosine(1 / 1.03));
        const double remaining = 1 - blend;
        const double pinch = taper(narrowing * blend, (width - tile.width()) * remaining);
        const double shift = taper(std::abs(sideways) * blend, std::abs(tile.center().x() - width / 2) * remaining);
        const double column = x / width;
        const double iconX = tile.left() + column * tile.width();
        const double offset = (0.5 - column) * pinch + std::copysign(shift, sideways);
        return {std::lerp(x, iconX, blend) + offset, upwards ? height - dest : dest};
    }

    bool movesUp() const { return upwards; }

private:
    // Approach the limit with zero slope. The center must not overshoot the
    // Dock and neither side may fold through the other at the crop line.
    static double taper(double amount, double limit)
    {
        if (limit <= 0) return 0;
        const double t = std::min(1.0, amount / (2 * limit));
        return limit * t * (2 - t);
    }

    double width;
    double height;
    QRectF tile;
    bool upwards;
    double distance;
    double sideways;
    double narrowing;
    double bend;
    double travel;
};
} // namespace Conjunction::Motion
