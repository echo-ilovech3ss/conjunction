#include "motion_effect.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <core/renderviewport.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QSettings>
#include <QStandardPaths>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Conjunction
{

namespace
{

QRectF frameRect(KWin::EffectWindow *window)
{
    const auto frame = window->frameGeometry();
    return {frame.x(), frame.y(), frame.width(), frame.height()};
}

} // namespace

MotionEffect::MotionEffect()
{
    m_frameTimer.start();
    setVertexSnappingMode(KWin::RenderGeometry::VertexSnappingMode::None);

    // SPEC §5.3 Default hot corner assignment: Bottom-Right = 14 (Quick Note)
    m_cornerActions[KWin::ElectricBottomRight] = 14;

    reconfigure(ReconfigureAll);

    connect(KWin::effects, &KWin::EffectsHandler::windowAdded, this, &MotionEffect::slotWindowAdded);
    connect(KWin::effects, &KWin::EffectsHandler::windowClosed, this, &MotionEffect::slotWindowClosed);
    connect(KWin::effects, &KWin::EffectsHandler::windowDeleted, this, &MotionEffect::slotWindowDeleted);

    for (KWin::EffectWindow *w : KWin::effects->stackingOrder()) {
        connect(w, &KWin::EffectWindow::minimizedChanged, this, &MotionEffect::slotWindowMinimizedChanged);
    }

    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(
        QStringLiteral("/org/conjunction/KWin/Motion"),
        this,
        QDBusConnection::ExportScriptableSlots);
    bus.connect(
        QStringLiteral("org.conjunction.Settings"),
        QStringLiteral("/org/conjunction/Settings"),
        QStringLiteral("org.conjunction.Settings"),
        QStringLiteral("SettingChanged"),
        this,
        SLOT(onSettingChanged(QString, QDBusVariant)));
}

MotionEffect::~MotionEffect()
{
    while (!m_anims.isEmpty()) {
        finishAnim(m_anims.constBegin().key());
    }
    QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/org/conjunction/KWin/Motion"));
    for (int i = 0; i < KWin::ELECTRIC_COUNT; ++i) {
        if (m_cornerActions[i] > 1) {
            KWin::effects->unreserveElectricBorder(static_cast<KWin::ElectricBorder>(i), this);
        }
    }
}

void MotionEffect::SetWindowDockRect(const QString &internalId, double x, double y, double w, double h)
{
    if (internalId.isEmpty() || !std::isfinite(x) || !std::isfinite(y)
        || !std::isfinite(w) || !std::isfinite(h) || w <= 2.0 || h <= 2.0) {
        m_dockRects.remove(internalId);
        return;
    }
    const QRectF target(x, y, w, h);
    m_dockRects.insert(internalId, target);
    for (auto it = m_anims.begin(); it != m_anims.end(); ++it) {
        if (it->role == KWin::WindowMinimizedGrabRole && it.key()->internalId().toString() == internalId) {
            it->retarget(target);
            break;
        }
    }
}

bool MotionEffect::supported()
{
    return KWin::OffscreenEffect::supported();
}

void MotionEffect::reconfigure(ReconfigureFlags flags)
{
    Q_UNUSED(flags)
    const QString iniPath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                            + QStringLiteral("/conjunction/settings.ini");
    QSettings qs(iniPath, QSettings::IniFormat);
    bool reducedMotion = qs.value(QStringLiteral("Accessibility/reducedMotion"), false).toBool();
    const QString minEffect = qs.value(QStringLiteral("Dock/minimizeEffect"), QStringLiteral("genie")).toString();
    m_useGenie = (minEffect.toLower() != QStringLiteral("scale"));

    m_cornerActions[KWin::ElectricTopLeft] = qs.value(QStringLiteral("HotCorners/topLeft"), 0).toInt();
    m_cornerActions[KWin::ElectricTopRight] = qs.value(QStringLiteral("HotCorners/topRight"), 0).toInt();
    m_cornerActions[KWin::ElectricBottomLeft] = qs.value(QStringLiteral("HotCorners/bottomLeft"), 0).toInt();
    m_cornerActions[KWin::ElectricBottomRight] = qs.value(QStringLiteral("HotCorners/bottomRight"), 14).toInt();

    QDBusInterface iface(QStringLiteral("org.conjunction.Settings"),
                         QStringLiteral("/org/conjunction/Settings"),
                         QStringLiteral("org.conjunction.Settings"),
                         QDBusConnection::sessionBus());
    if (iface.isValid()) {
        QDBusReply<QDBusVariant> rm = iface.call(QStringLiteral("GetSetting"), QStringLiteral("accessibility.reducedMotion"));
        if (rm.isValid()) {
            reducedMotion = rm.value().variant().toBool();
        }
        QDBusReply<QDBusVariant> me = iface.call(QStringLiteral("GetSetting"), QStringLiteral("dock.minimizeEffect"));
        if (me.isValid() && !me.value().variant().toString().isEmpty()) {
            m_useGenie = (me.value().variant().toString().toLower() != QStringLiteral("scale"));
        }
    }

    setReducedMotion(reducedMotion);
    updateHotCorners();
}

void MotionEffect::updateHotCorners()
{
    for (int i = 0; i < KWin::ELECTRIC_COUNT; ++i) {
        const auto border = static_cast<KWin::ElectricBorder>(i);
        KWin::effects->unreserveElectricBorder(border, this);
        if (m_cornerActions[i] > 1) {
            KWin::effects->reserveElectricBorder(border, this);
        }
    }
}

void MotionEffect::onSettingChanged(const QString &key, const QDBusVariant &dbusValue)
{
    const QVariant value = dbusValue.variant();
    if (key == QStringLiteral("accessibility.reducedMotion") || key == QStringLiteral("Accessibility/reducedMotion")) {
        setReducedMotion(value.toBool());
    } else if (key == QStringLiteral("dock.minimizeEffect") || key == QStringLiteral("Dock/minimizeEffect")) {
        m_useGenie = (value.toString().toLower() != QStringLiteral("scale"));
    } else if (key.startsWith(QStringLiteral("hotCorners.")) || key.startsWith(QStringLiteral("HotCorners/"))) {
        reconfigure(ReconfigureAll);
    }
}

bool MotionEffect::borderActivated(KWin::ElectricBorder border)
{
    if (border >= KWin::ELECTRIC_COUNT) {
        return false;
    }
    const int actionCode = m_cornerActions[border];
    if (actionCode <= 1) {
        return false;
    }

    // Map SPEC §5.3 Corner Action codes to Conjunction Settings/Shell D-Bus actions
    QString method;
    switch (actionCode) {
    case 2: method = QStringLiteral("toggleOverview"); break;
    case 4: method = QStringLiteral("requestSystemAction"); break;
    case 11: method = QStringLiteral("toggleAppLauncher"); break;
    case 12: method = QStringLiteral("toggleNotificationCenter"); break;
    case 13: method = QStringLiteral("lockScreen"); break;
    case 14: method = QStringLiteral("triggerQuickNote"); break;
    default: method = QStringLiteral("triggerQuickNote"); break;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.conjunction.Settings"),
        QStringLiteral("/org/conjunction/Settings"),
        QStringLiteral("org.conjunction.Settings"),
        method);
    if (method == QStringLiteral("requestSystemAction")) {
        msg << QStringLiteral("show_desktop");
    }
    QDBusConnection::sessionBus().send(msg);
    return true;
}

bool MotionEffect::shouldAnimateWindow(KWin::EffectWindow *w) const
{
    if (!w) {
        return false;
    }
    if (w->isDesktop() || w->isDock() || w->isMenu() || w->isPopupMenu() || w->isSpecialWindow()) {
        return false;
    }
    const QString cls = w->windowClass().toLower();
    if (cls.contains(QStringLiteral("conj-shelld"))) {
        return false;
    }
    return w->isNormalWindow() || w->isDialog();
}

QRectF MotionEffect::resolveTargetIconRect(KWin::EffectWindow *w) const
{
    const auto target = m_dockRects.constFind(w->internalId().toString());
    if (target != m_dockRects.constEnd()) {
        return *target;
    }
    const KWin::RectF iconG = w->iconGeometry();
    if (iconG.isValid() && iconG.width() > 2.0 && iconG.height() > 2.0) {
        return QRectF(iconG.x(), iconG.y(), iconG.width(), iconG.height());
    }
    // Fallback target: bottom-center Dock slot on the window's output
    const KWin::RectF area = KWin::effects->clientArea(KWin::ScreenArea, w);
    return QRectF(area.x() + area.width() * 0.5 - 32.0, area.y() + area.height() - 72.0, 64.0, 64.0);
}

void MotionEffect::setReducedMotion(bool enabled)
{
    m_reducedMotion = enabled;
    if (enabled && !m_anims.isEmpty()) {
        // Stop motion immediately, including any retained offscreen textures.
        for (auto *w : m_anims.keys()) {
            const auto anim = m_anims.constFind(w);
            if (anim != m_anims.constEnd() && anim->kind != AnimKind::Fade) {
                finishAnim(w);
            }
        }
        KWin::effects->addRepaintFull();
    }
}

void MotionEffect::finishAnim(KWin::EffectWindow *w)
{
    if (!m_anims.contains(w)) {
        return;
    }
    // Keep both references alive until after unredirect and grab release.
    // The last deleted reference can synchronously emit windowDeleted.
    const WindowAnim anim = m_anims.take(w);
    if (anim.redirected()) {
        unredirect(w);
    }
    if (w->data(anim.role).value<void *>() == this) {
        w->setData(anim.role, QVariant());
    }
}

void MotionEffect::startAnim(KWin::EffectWindow *w, int role)
{
    using namespace KWin;
    const bool opening = role == WindowAddedGrabRole;
    const bool closing = role == WindowClosedGrabRole;
    const bool restoring = role == WindowUnminimizedGrabRole;
    auto previous = m_anims.find(w);
    if (previous != m_anims.end() && (previous->role == role || previous->role == WindowClosedGrabRole)) {
        return;
    }
    const bool minimizing = previous != m_anims.end() && previous->role == WindowMinimizedGrabRole;
    if (w->data(role).isValid() || effects->activeFullScreenEffect()
        || (closing && ((w->isMinimized() && !minimizing) || w->skipsCloseAnimation() || w->isHiddenByShowDesktop()))) {
        finishAnim(w);
        return;
    }

    const auto grab = QVariant::fromValue(static_cast<void *>(this));
    if (previous != m_anims.end() && !closing && !opening
        && (previous->role == WindowMinimizedGrabRole || previous->role == WindowUnminimizedGrabRole)) {
        // Reverse from the frame that was actually displayed. Keep the same
        // target even if the Dock has rearranged its icons since then.
        const int oldRole = previous->role;
        previous->role = role;
        previous->path.backwards = restoring;
        if (restoring && previous->initial.sx != 1 && previous->interruptedAtMs == 0) {
            // Resume the interrupted opening as the window returns.
            previous->interruptedAtMs = previous->path.positionMs;
        }
        previous->lastNs = m_frameTimer.nsecsElapsed();
        if (w->data(oldRole) == grab) {
            w->setData(oldRole, QVariant());
        }
        w->setData(role, grab);
        effects->addRepaintFull();
        return;
    }

    WindowAnim anim{};
    anim.role = role;
    anim.startedRestoring = restoring || opening;
    if (m_reducedMotion) {
        anim.kind = AnimKind::Fade;
        anim.path = {Motion::fadeMs};
    } else if (opening || closing) {
        anim.kind = opening ? AnimKind::Open : AnimKind::Close;
        anim.path = {opening ? Motion::openMs : Motion::closeMs};
    } else {
        anim.kind = m_useGenie ? AnimKind::Genie : AnimKind::Scale;
        anim.path = {m_useGenie ? Motion::genieMs : (restoring ? 200.0 : 203.0)};
        anim.iconRect = resolveTargetIconRect(w);
    }
    if (restoring || (opening && m_reducedMotion)) {
        anim.path.backwards = true;
        anim.path.positionMs = anim.path.durationMs;
    }
    if (closing) {
        anim.deletedRef = EffectWindowDeletedRef(w);
        const int reasons = EffectWindow::PAINT_DISABLED | (minimizing ? EffectWindow::PAINT_DISABLED_BY_MINIMIZE : 0);
        anim.visibleRef = EffectWindowVisibleRef(w, reasons);
    } else if (!opening) {
        anim.visibleRef = EffectWindowVisibleRef(w, EffectWindow::PAINT_DISABLED_BY_MINIMIZE);
    }

    if (previous != m_anims.end()) {
        // A fade can reverse an interrupted opening without changing opacity.
        if (previous->kind == AnimKind::Fade && anim.kind == AnimKind::Fade) {
            anim.path = previous->path;
            anim.path.backwards = restoring;
            anim.startedRestoring = previous->startedRestoring;
        } else {
            anim.retainPose(*previous, frameRect(w));
        }
        const int oldRole = previous->role;
        if (w->data(oldRole) == grab) {
            w->setData(oldRole, QVariant());
        }
    }
    if (anim.redirected()) {
        redirect(w);
    } else if (previous != m_anims.end() && previous->redirected()) {
        unredirect(w);
    }
    anim.lastNs = m_frameTimer.nsecsElapsed();
    m_anims.insert(w, anim);
    w->setData(role, grab);
    effects->addRepaintFull();
}

void MotionEffect::slotWindowAdded(KWin::EffectWindow *w)
{
    if (!w) {
        return;
    }
    connect(w, &KWin::EffectWindow::minimizedChanged, this, &MotionEffect::slotWindowMinimizedChanged);
    if (shouldAnimateWindow(w) && w->isVisible()) {
        startAnim(w, KWin::WindowAddedGrabRole);
    }
}

void MotionEffect::slotWindowClosed(KWin::EffectWindow *w)
{
    if (shouldAnimateWindow(w)) {
        startAnim(w, KWin::WindowClosedGrabRole);
    } else {
        finishAnim(w);
    }
}

void MotionEffect::slotWindowDeleted(KWin::EffectWindow *w)
{
    m_dockRects.remove(w->internalId().toString());
    m_anims.remove(w); // OffscreenEffect also unredirects deleted windows.
}

void MotionEffect::slotWindowMinimizedChanged(KWin::EffectWindow *w)
{
    if (shouldAnimateWindow(w) && !w->isDeleted()) {
        startAnim(w, w->isMinimized() ? KWin::WindowMinimizedGrabRole : KWin::WindowUnminimizedGrabRole);
    }
}

void MotionEffect::prePaintScreen(KWin::ScreenPrePaintData &data)
{
    const qint64 now = m_frameTimer.nsecsElapsed();
    if (!m_anims.isEmpty()) {
        data.mask |= PAINT_SCREEN_WITH_TRANSFORMED_WINDOWS;
        for (auto &anim : m_anims) {
            anim.path.advance((now - anim.lastNs) / 1e6);
            anim.lastNs = now;
        }
    }
    KWin::effects->prePaintScreen(data);
}

void MotionEffect::postPaintScreen()
{
    // KWin builds the stacking order before prePaintScreen. Releasing the
    // visibility reference there can expose one untransformed final frame.
    if (!m_anims.isEmpty()) {
        QList<KWin::EffectWindow *> finished;
        for (auto it = m_anims.constBegin(); it != m_anims.constEnd(); ++it) {
            if (it->path.done()) {
                finished.append(it.key());
            }
        }
        for (auto *w : finished) {
            finishAnim(w);
        }
        KWin::effects->addRepaintFull();
    }
    KWin::effects->postPaintScreen();
}

void MotionEffect::prePaintWindow(KWin::RenderView *view, KWin::EffectWindow *w, KWin::WindowPrePaintData &data)
{
    if (m_anims.contains(w)) {
        data.setTransformed();
        data.setTranslucent();
    }
    KWin::OffscreenEffect::prePaintWindow(view, w, data);
}

void MotionEffect::apply(KWin::EffectWindow *window, int, KWin::WindowPaintData &, KWin::WindowQuadList &quads)
{
    const auto anim = m_anims.constFind(window);
    if (anim == m_anims.constEnd() || !anim->warped()) {
        return;
    }
    const double ms = anim->kind == AnimKind::Genie ? anim->path.positionMs : anim->frozenGenieMs;
    const Motion::Genie warp(frameRect(window), anim->dockRect(), ms);
    KWin::WindowQuadList visible;
    for (const auto &quad : std::as_const(quads)) {
        const double limit = warp.clipY(quad.top(), quad.bottom());
        const double top = warp.movesUp() ? std::max(quad.top(), limit) : quad.top();
        const double bottom = warp.movesUp() ? quad.bottom() : std::min(quad.bottom(), limit);
        if (top >= bottom || quad.left() >= quad.right()) {
            continue;
        }
        visible.append(quad.makeSubQuad(quad.left(), top, quad.right(), bottom));
    }
    quads = visible.makeRegularGrid(12, 64);
    for (auto &quad : quads) {
        for (int i = 0; i < 4; ++i) {
            auto &vertex = quad[i];
            const auto point = warp.map(vertex.x(), vertex.y());
            vertex.setX(point.x());
            vertex.setY(point.y());
        }
    }
}

bool MotionEffect::paintWindow(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport, KWin::EffectWindow *w, int mask, const KWin::Region &deviceRegion, KWin::WindowPaintData &data)
{
    const auto anim = m_anims.constFind(w);
    if (anim != m_anims.constEnd()) {
        const auto pose = anim->transform(frameRect(w));
        if (pose.opacity <= 0 || anim->frozenGenieMs >= Motion::genieMs
            || (anim->kind == AnimKind::Genie && anim->path.progress() >= 1)) {
            return true;
        }
        data *= QVector2D(pose.sx, pose.sy);
        data += pose.offset;
        data.multiplyOpacity(pose.opacity);
    }
    return KWin::OffscreenEffect::paintWindow(renderTarget, viewport, w, mask, deviceRegion, data);
}

bool MotionEffect::isActive() const
{
    return !m_anims.isEmpty();
}

} // namespace Conjunction

KWIN_EFFECT_FACTORY_SUPPORTED_ENABLED(Conjunction::MotionEffect,
                                      "metadata.json",
                                      return Conjunction::MotionEffect::supported();,
                                      return Conjunction::MotionEffect::enabledByDefault();)

#include "motion_effect.moc"
