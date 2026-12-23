#pragma once

#include "liquidglass_effect.h"
#include <wayland/surface.h>
#include <wayland-server-core.h>
#include <optional>
#include <utility>

namespace Conjunction
{

// A commit without a reset must preserve the previous list, including when
// KWin merges several pending commits before painting a single frame.
struct GlassState : KWin::RawSurfaceAttachedState {
    std::optional<QList<GlassRegionSpec>> regions;

    bool consume(QList<GlassRegionSpec> &current)
    {
        if (!regions) return false;
        // KWin can reuse this state on the next commit. Moving just the list
        // would leave an engaged, empty optional and erase the last frame.
        current = std::move(*regions);
        regions.reset();
        return true;
    }

    void mergeInto(KWin::RawSurfaceAttachedState *target) override
    {
        if (regions) {
            static_cast<GlassState *>(target)->regions = std::exchange(regions, {});
        }
    }
};

struct GlassSurface : QObject, KWin::SurfaceExtension<GlassSurface, GlassState> {
    using SurfaceExtension::SurfaceExtension;
    QList<GlassRegionSpec> regions;
    void apply(GlassState *state);
};

class GlassProtocol : public QObject
{
public:
    explicit GlassProtocol(wl_display *display);
    ~GlassProtocol() override;
    const QList<GlassRegionSpec> *regions(KWin::SurfaceInterface *surface) const;

private:
    static void bind(wl_client *client, void *data, uint32_t version, uint32_t id);
    static void reset(wl_client *, wl_resource *resource, wl_resource *surface);
    static void add(wl_client *, wl_resource *resource, wl_resource *surface,
                    wl_fixed_t x, wl_fixed_t y, wl_fixed_t width, wl_fixed_t height,
                    wl_fixed_t radius, wl_fixed_t opacity, uint32_t clear, uint32_t corners, uint32_t tint);

    wl_global *m_global;
    QSet<wl_resource *> m_bindings;
    QHash<KWin::SurfaceInterface *, GlassSurface *> m_surfaces;
};

} // namespace Conjunction
