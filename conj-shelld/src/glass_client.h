#pragma once

#include "conjunction-glass-v1.h"
#include "shell_state.h"
#include <KWayland/Client/surface.h>
#include <QColor>
#include <QPointer>
#include <QQuickWindow>
#include <QWaylandClientExtension>

// One client per layer window. Qt can replace the wl_surface on remap, so
// resolve it on the GUI thread and use it only during scene synchronization.
class GlassClient final : public QWaylandClientExtension
{
public:
    explicit GlassClient(QQuickWindow *window)
        : QWaylandClientExtension(1, window)
    {
        connect(this, &QWaylandClientExtension::activeChanged, window, [this] {
            if (!isActive() && m_binding) {
                conjunction_glass_v1_destroy(m_binding);
                m_binding = nullptr;
            }
        });
        connect(window, &QQuickWindow::afterAnimating, this, [this, window] {
            if (isActive()) m_surface = KWayland::Client::Surface::fromWindow(window);
        });
    }
    ~GlassClient() override
    {
        if (m_binding) conjunction_glass_v1_destroy(m_binding);
    }

    const wl_interface *extensionInterface() const override { return &conjunction_glass_v1_interface; }
    void bind(wl_registry *registry, int id, int) override
    {
        m_binding = static_cast<conjunction_glass_v1 *>(wl_registry_bind(registry, id, extensionInterface(), 1));
    }

    bool submit(const QMap<QString, ShellGlassRect> &regions)
    {
        if (!m_binding || !m_surface || !m_surface->isValid()) return false;
        wl_surface *surface = *m_surface;
        conjunction_glass_v1_reset(m_binding, surface);
        for (const auto &r : regions) {
            conjunction_glass_v1_add(m_binding, surface, wl_fixed_from_double(r.x), wl_fixed_from_double(r.y),
                                     wl_fixed_from_double(r.w), wl_fixed_from_double(r.h),
                                     wl_fixed_from_double(r.radius), wl_fixed_from_double(r.opacity),
                                     r.isClear, r.cornerMode, r.tint.isEmpty() ? 0 : QColor(r.tint).rgba());
        }
        return true;
    }

private:
    conjunction_glass_v1 *m_binding = nullptr;
    QPointer<KWayland::Client::Surface> m_surface;
};
