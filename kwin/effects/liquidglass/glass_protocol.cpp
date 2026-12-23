#include "glass_protocol.h"
#include "conjunction-glass-v1.h"
#include <effect/effecthandler.h>
#include <wayland/display.h>
#include <QTimer>

namespace Conjunction
{

void GlassSurface::apply(GlassState *state)
{
    if (state->consume(regions)) {
        KWin::effects->addRepaintFull();
    }
}

GlassProtocol::GlassProtocol(wl_display *display)
    : m_global(wl_global_create(display, &conjunction_glass_v1_interface, 1, this, bind))
{
}

GlassProtocol::~GlassProtocol()
{
    // The shell can still have a frame in flight when the effect unloads.
    // Withdraw the global, but leave bound resources inert until their client
    // receives global_remove and sends destroy. Allow a late bind in transit.
    if (m_global) {
        wl_global_set_user_data(m_global, nullptr);
        wl_global_remove(m_global);
        QTimer::singleShot(5000, KWin::effects->waylandDisplay(), [global = m_global] {
            wl_global_destroy(global);
        });
    }
    for (auto *binding : std::as_const(m_bindings)) wl_resource_set_user_data(binding, nullptr);
    qDeleteAll(m_surfaces);
}

void GlassProtocol::bind(wl_client *client, void *data, uint32_t version, uint32_t id)
{
    auto *resource = wl_resource_create(client, &conjunction_glass_v1_interface, version, id);
    if (!resource) {
        wl_client_post_no_memory(client);
        return;
    }
    static const struct conjunction_glass_v1_interface requests = {
        [](wl_client *, wl_resource *binding) { wl_resource_destroy(binding); }, reset, add,
    };
    if (data) static_cast<GlassProtocol *>(data)->m_bindings.insert(resource);
    wl_resource_set_implementation(resource, &requests, data, [](wl_resource *binding) {
        if (auto *self = static_cast<GlassProtocol *>(wl_resource_get_user_data(binding))) {
            self->m_bindings.remove(binding);
        }
    });
}

void GlassProtocol::reset(wl_client *, wl_resource *resource, wl_resource *surfaceResource)
{
    auto *self = static_cast<GlassProtocol *>(wl_resource_get_user_data(resource));
    if (!self) return;
    auto *surface = KWin::SurfaceInterface::get(surfaceResource);
    if (!surface) return;
    auto *&glass = self->m_surfaces[surface];
    if (!glass) {
        glass = new GlassSurface(surface);
        connect(surface, &KWin::SurfaceInterface::unmapped, glass, [glass] { glass->regions.clear(); });
        connect(surface, &KWin::SurfaceInterface::aboutToBeDestroyed, self, [self, surface] {
            delete self->m_surfaces.take(surface);
        });
    }
    glass->pending->regions.emplace();
}

void GlassProtocol::add(wl_client *, wl_resource *resource, wl_resource *surfaceResource,
                        wl_fixed_t x, wl_fixed_t y, wl_fixed_t width, wl_fixed_t height,
                        wl_fixed_t radius, wl_fixed_t opacity, uint32_t clear, uint32_t corners, uint32_t tint)
{
    auto *self = static_cast<GlassProtocol *>(wl_resource_get_user_data(resource));
    if (!self) return;
    const auto *glass = self->m_surfaces.value(KWin::SurfaceInterface::get(surfaceResource));
    if (!glass || !glass->pending->regions || glass->pending->regions->size() >= 64) return;
    GlassRegionSpec spec;
    spec.localRect = QRectF(wl_fixed_to_double(x), wl_fixed_to_double(y),
                            wl_fixed_to_double(width), wl_fixed_to_double(height));
    if (spec.localRect.width() < 2 || spec.localRect.height() < 2 || opacity <= 0) return;
    spec.cornerRadius = qMax(0., wl_fixed_to_double(radius));
    spec.opacity = qMin(1., wl_fixed_to_double(opacity));
    spec.isClear = clear != 0;
    spec.cornerMode = corners <= 2 ? int(corners) : 0;
    spec.tint = QColor::fromRgba(tint);
    glass->pending->regions->append(spec);
}

const QList<GlassRegionSpec> *GlassProtocol::regions(KWin::SurfaceInterface *surface) const
{
    const auto *glass = m_surfaces.value(surface);
    return glass ? &glass->regions : nullptr;
}

} // namespace Conjunction
