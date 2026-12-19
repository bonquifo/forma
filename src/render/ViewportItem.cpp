#include "ViewportItem.h"
#include "GpuInfo.h"
#include <QCursor>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace forma {

// =============================================================================== render thread
class ViewportRenderer : public QQuickRhiItemRenderer {
public:
    explicit ViewportRenderer(ViewportItem* item) : m_item(item) {}

protected:
    void initialize(QRhiCommandBuffer*) override { m_r.setRhi(rhi()); }

    void synchronize(QQuickRhiItem* qitem) override {
        auto* v = static_cast<ViewportItem*>(qitem);
        m_fp.snap = v->m_snap;
        m_fp.camera = v->m_camera;
        m_fp.dpr = v->window() ? v->window()->effectiveDevicePixelRatio() : 1.0;
        m_fp.hoverAtomPick = v->m_hoverAtomPick;
        m_fp.hoverBondPick = v->m_hoverBondPick;
        m_interacting = v->interacting();
        std::lock_guard<std::mutex> lock(v->m_captureMutex);
        while (!v->m_pendingCaptures.empty()) {
            m_captures.push_back(v->m_pendingCaptures.front());
            v->m_pendingCaptures.pop_front();
        }
    }

    void render(QRhiCommandBuffer* cb) override {
        QElapsedTimer timer;
        timer.start();
        const double sinceLastFrame = m_frameClock.isValid() ? m_frameClock.nsecsElapsed() / 1e6 : 0.0;
        m_frameClock.start();
        m_fp.pixelSize = renderTarget()->pixelSize();
        const bool same = m_fp.snap && m_lastStamp == m_fp.snap->stamp && m_lastCamera == m_fp.camera && m_lastSize == m_fp.pixelSize &&
                          m_lastHoverA == m_fp.hoverAtomPick && m_lastHoverB == m_fp.hoverBondPick;
        if (m_profileGen != activeRenderProfileGeneration()) {
            m_profileGen = activeRenderProfileGeneration();
            m_maxAccum = std::max(1, activeRenderProfile().accumFrames);
            m_accum = 0;
        }
        m_accum = same ? std::min(m_accum + 1, m_maxAccum) : 0;
        m_lastStamp = m_fp.snap ? m_fp.snap->stamp : 0;
        m_lastCamera = m_fp.camera;
        m_lastSize = m_fp.pixelSize;
        m_lastHoverA = m_fp.hoverAtomPick;
        m_lastHoverB = m_fp.hoverBondPick;
        m_fp.accumFrame = m_accum;
        m_fp.quality = m_interacting ? 0 : 1;
        m_r.renderFrame(cb, renderTarget(), m_fp);
        // one offscreen capture at a time: captures share the per-frame uniform slots and targets
        if (!m_captures.empty()) {
            const CaptureRequest& req = m_captures.front();
            const int chunk = captureChunk(sinceLastFrame);
            QPointer<ViewportItem> item = m_item;
            const bool finished = m_r.renderCapture(cb, req, [item](int id, QImage img) {
                if (!item) return;
                QMetaObject::invokeMethod(item.data(), [item, id, img]() { if (item) emit item->captureReady(id, img); }, Qt::QueuedConnection);
            }, chunk);
            m_recentChunks[2] = m_recentChunks[1];
            m_recentChunks[1] = m_recentChunks[0];
            m_recentChunks[0] = chunk;
            if (finished) {
                m_captures.pop_front();
                m_recentChunks[0] = m_recentChunks[1] = m_recentChunks[2] = 0;
            }
        } else {
            m_recentChunks[0] = m_recentChunks[1] = m_recentChunks[2] = 0;
        }
        // readbacks complete only as later frames render: keep frames coming until they arrive
        if ((m_accum < m_maxAccum && m_fp.snap) || !m_captures.empty() || m_r.readbacksPending()) update();
        const double ms = timer.nsecsElapsed() / 1e6;
        // GPU time of the window's last completed frame (0 when timestamps are unavailable)
        const double gpuMs = cb->lastCompletedGpuTime() * 1000.0;
        QPointer<ViewportItem> item = m_item;
        const int accum = m_accum, target = m_maxAccum;
        const QString backend = m_r.backendName();
        const QSize px = m_fp.pixelSize;
        QMetaObject::invokeMethod(item.data(), [item, accum, target, backend, ms, gpuMs, px]() {
            if (item) item->reportFrame(accum, target, backend, ms, gpuMs, px);
        }, Qt::QueuedConnection);
    }

private:
    // Samples of the capture in progress to render this frame. A whole capture in one GPU
    // submission can run for seconds on integrated GPUs (64 samples at 4K), and Windows resets
    // a GPU that stays busy for about 2 s, losing the device. While a capture renders, the GPU
    // bounds the frame rate, so the time between frames, divided by the fewest samples among the
    // last frames (the swap chain reports a frame or two late), bounds the cost of a sample;
    // chunks grow at most twofold per frame up to about kCaptureBudgetMs of GPU work.
    int captureChunk(double sinceLastFrameMs) const {
        static constexpr double kCaptureBudgetMs = 150.0;
        if (m_recentChunks[0] <= 0) return 1;   // first frame of a capture: one sample
        int fewest = m_recentChunks[0];
        for (int c : m_recentChunks) if (c > 0) fewest = std::min(fewest, c);
        const double perSample = std::max(0.05, sinceLastFrameMs / fewest);
        const int fits = int(kCaptureBudgetMs / perSample);
        return std::clamp(fits, 1, std::min(2 * m_recentChunks[0], Renderer::maxCaptureSamples()));
    }

    QElapsedTimer m_frameClock;
    int m_recentChunks[3] = {0, 0, 0};   // samples rendered in the last frames (newest first), 0 = none
    int m_maxAccum = 48;
    int m_profileGen = -1;
    QPointer<ViewportItem> m_item;
    Renderer m_r;
    FrameParams m_fp;
    std::deque<CaptureRequest> m_captures;
    uint64_t m_lastStamp = 0;
    Camera m_lastCamera;
    QSize m_lastSize;
    int m_lastHoverA = -2, m_lastHoverB = -2;
    int m_accum = 0;
    bool m_interacting = false;
};

// =============================================================================== GUI thread
ViewportItem::ViewportItem(QQuickItem* parent) : QQuickRhiItem(parent) {
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setFlag(ItemIsFocusScope, true);
    setActiveFocusOnTab(true);
    setSampleCount(1);
    m_anim.setDuration(240);
    m_anim.setEasingCurve(QEasingCurve::OutCubic);
    m_anim.setStartValue(0.0);
    m_anim.setEndValue(1.0);
    connect(&m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_camera = lerpCamera(m_animFrom, m_animTo, v.toDouble());
        cameraTouched();
    });
    connect(&m_anim, &QVariantAnimation::finished, this, [this] {
        m_camera = m_animTo;
        cameraTouched();
        emit interactingChanged();
        emit cameraSettled();
    });
}

ViewportItem::~ViewportItem() = default;

QQuickRhiItemRenderer* ViewportItem::createRenderer() { return new ViewportRenderer(this); }

void ViewportItem::setSnapshot(SnapshotPtr s) {
    if (s == m_snap) return;
    m_snap = std::move(s);
    m_picker.reset();
    scheduleOverlay();
    update();
}

std::shared_ptr<const Picker> ViewportItem::picker() const {
    if (!m_snap) return nullptr;
    if (!m_picker || &m_picker->snapshot() != m_snap.get()) m_picker = std::make_shared<Picker>(m_snap);
    return m_picker;
}

void ViewportItem::setCamera(const Camera& c, bool animate) {
    if (animate && !m_reducedMotion && isVisible()) {
        m_anim.stop();
        m_animFrom = m_camera;
        m_animTo = c;
        m_anim.start();
        emit interactingChanged();
        return;
    }
    m_anim.stop();
    m_camera = c;
    cameraTouched();
    emit cameraSettled();
}

void ViewportItem::cameraTouched() {
    emit cameraChanged();
    scheduleOverlay();
    update();
}

void ViewportItem::setNavMode(const QString& m) {
    if (m == m_navMode) return;
    m_navMode = m;
    emit navModeChanged();
}

void ViewportItem::setOrthographic(bool o) {
    if (o == m_camera.orthographic) return;
    Camera c = m_camera;
    c.orthographic = o;
    setCamera(c, false);
}

void ViewportItem::setReducedMotion(bool r) {
    if (r == m_reducedMotion) return;
    m_reducedMotion = r;
    emit reducedMotionChanged();
}

void ViewportItem::setViewIndex(int i) {
    if (i == m_viewIndex) return;
    m_viewIndex = i;
    emit viewIndexChanged();
}

void ViewportItem::reportFrame(int accumFrame, int accumTarget, const QString& backend, double ms, double gpuMs, QSize pixels) {
    bool refineChange = accumFrame != m_refineFrame || accumTarget != m_refineTarget;
    m_refineFrame = accumFrame;
    m_refineTarget = accumTarget;
    if (refineChange) emit refineChanged();
    if (backend != m_backend) { m_backend = backend; emit backendChanged(); }
    m_frameMs = m_frameMs * 0.9 + ms * 0.1;
    if (gpuMs > 0) m_gpuMs = m_gpuMs > 0 ? m_gpuMs * 0.8 + gpuMs * 0.2 : gpuMs;
    m_renderPixels = pixels;
    updateRenderScale(gpuMs);
    emit statsChanged();
}

// ------------------------------------------------------------------------------- dynamic resolution
// While the camera moves, the viewport may render below native resolution when the GPU cannot hold
// the target frame rate; at rest it always refines at full resolution. Decisions use GPU timestamps
// only, and a step down that does not make the frame cheaper (vertex- or CPU-bound scenes) is undone.
namespace {
constexpr double kScaleSteps[] = {1.0, 0.85, 0.72, 0.6, 0.5, 0.42, 0.35};   // below 0.5 only where the profile allows (Minimal)
constexpr int kScaleStepCount = int(sizeof(kScaleSteps) / sizeof(kScaleSteps[0]));
}

void ViewportItem::setDynamicResolution(bool on) {
    if (on == m_dynamicResolution) return;
    m_dynamicResolution = on;
    if (!on) applyScaleStep(0);
    emit dynamicResolutionChanged();
}

void ViewportItem::applyScaleStep(int step) {
    step = std::clamp(step, 0, kScaleStepCount - 1);
    const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const double s = kScaleSteps[step];
    m_scaleStep = step;
    m_scaleSettle = 3;   // timestamps lag a frame or two behind a resize
    m_scaleSamples = 0;
    m_scaleAcc = 0;
    if (step == 0) {
        setFixedColorBufferWidth(0);
        setFixedColorBufferHeight(0);
    } else {
        setFixedColorBufferWidth(std::max(16, int(std::lround(width() * dpr * s))));
        setFixedColorBufferHeight(std::max(16, int(std::lround(height() * dpr * s))));
    }
    if (std::abs(m_renderScale - s) > 1e-9) {
        m_renderScale = s;
        emit renderScaleChanged();
    }
}

void ViewportItem::updateRenderScale(double gpuMs) {
    const bool moving = interacting();
    if (!m_dynamicResolution || gpuMs <= 0) {
        if (m_scaleStep != 0) applyScaleStep(0);
        return;
    }
    if (!moving) {
        if (m_wasMoving) { m_scaleMemory = m_scaleStep; m_scaleLocked = false; }
        m_wasMoving = false;
        if (m_scaleStep != 0) applyScaleStep(0);
        return;
    }
    if (!m_wasMoving) {
        m_wasMoving = true;
        m_scaleBaseMs = 0;
        if (m_scaleMemory != m_scaleStep) { applyScaleStep(m_scaleMemory); return; }
    }
    if (m_scaleSettle > 0) { --m_scaleSettle; return; }
    m_scaleAcc += gpuMs;
    if (++m_scaleSamples < 4) return;
    const double avg = m_scaleAcc / m_scaleSamples;
    m_scaleAcc = 0;
    m_scaleSamples = 0;
    const RenderProfile prof = activeRenderProfile();
    const double refresh = window() && window()->screen() ? window()->screen()->refreshRate() : 60.0;
    // entry-level tiers aim for 60 fps even on high-refresh displays (smoother on weak and integrated GPUs, and cooler)
    const double budget = 1000.0 / std::clamp(refresh, 60.0, std::max(60.0, double(prof.maxTargetHz)));
    const double minScale = std::clamp(prof.minRenderScale, 0.35, 1.0);
    if (m_scaleBaseMs > 0) {
        // judge the last step down: keep it only if it made the frame at least 10 % cheaper
        if (avg > m_scaleBaseMs * 0.9) { m_scaleLocked = true; m_scaleBaseMs = 0; applyScaleStep(m_scaleStep - 1); return; }
        m_scaleBaseMs = 0;
    }
    if (avg > budget * 1.05 && !m_scaleLocked && m_scaleStep + 1 < kScaleStepCount && kScaleSteps[m_scaleStep + 1] >= minScale - 1e-9) {
        m_scaleBaseMs = avg;
        applyScaleStep(m_scaleStep + 1);
    } else if (avg < budget * 0.5 && m_scaleStep > 0) {
        applyScaleStep(m_scaleStep - 1);
    }
}

// ------------------------------------------------------------------------------- camera helpers
void ViewportItem::fitAll() {
    if (!m_snap) return;
    Camera c = m_camera;
    c.fit(m_snap->bounds.center(), m_snap->bounds.radius(), aspect());
    setCamera(c, true);
}

void ViewportItem::fitBox(double x0, double y0, double z0, double x1, double y1, double z1) {
    Box3 b;
    b.add({x0, y0, z0});
    b.add({x1, y1, z1});
    Camera c = m_camera;
    c.fit(b.center(), std::max(0.8, b.radius()), aspect());
    setCamera(c, true);
}

void ViewportItem::home() { setCamera(m_home, true); }

void ViewportItem::snapAxis(const QString& axis) {
    Camera c = m_camera;
    if (axis == QLatin1String("iso")) { c.yaw = -45; c.pitch = 35.264; setCamera(c, true); return; }
    // dir is eye → target; viewing "from +x" means looking towards -x
    Vec3 d;
    if (axis == QLatin1String("+x")) d = {-1, 0, 0};
    else if (axis == QLatin1String("-x")) d = {1, 0, 0};
    else if (axis == QLatin1String("+y")) d = {0, -1, 0};
    else if (axis == QLatin1String("-y")) d = {0, 1, 0};
    else if (axis == QLatin1String("+z")) d = {0, 0, -1};
    else if (axis == QLatin1String("-z")) d = {0, 0, 1};
    else return;
    c.lookAlong(d);
    setCamera(c, true);
}

void ViewportItem::zoomStep(double steps) {
    Camera c = m_camera;
    c.dolly(std::pow(0.85, steps));
    setCamera(c, false);
}

void ViewportItem::orbitStep(double dYaw, double dPitch) {
    Camera c = m_camera;
    c.orbit(dYaw, dPitch);
    setCamera(c, false);
}

void ViewportItem::panStep(double dxPx, double dyPx) {
    Camera c = m_camera;
    double h = c.orthographic ? c.orthoHalfHeight() : c.distance * std::tan(c.fovY * 0.5 * kDeg);
    double perPx = 2.0 * h / std::max(1.0, height());
    c.pan(-dxPx * perPx, dyPx * perPx);
    setCamera(c, false);
}

Ray ViewportItem::rayAt(QPointF p) const {
    double nx = p.x() / std::max(1.0, width()) * 2.0 - 1.0;
    double ny = 1.0 - p.y() / std::max(1.0, height()) * 2.0;
    Ray r;
    m_camera.ray(nx, ny, aspect(), r.origin, r.dir);
    return r;
}

QPointF ViewportItem::project(double x, double y, double z) const {
    Vec3 w{x, y, z};
    Vec3 rel = w - m_camera.eye();
    double vx = dot(rel, m_camera.right()), vy = dot(rel, m_camera.up()), vz = dot(rel, m_camera.forward());
    double sx, sy;
    if (m_camera.orthographic) {
        double h = m_camera.orthoHalfHeight();
        sx = vx / (h * aspect());
        sy = vy / h;
    } else {
        if (vz <= 1e-6) return QPointF(-1e6, -1e6);
        double t = std::tan(m_camera.fovY * 0.5 * kDeg);
        sx = vx / (vz * t * aspect());
        sy = vy / (vz * t);
    }
    return QPointF((sx * 0.5 + 0.5) * width(), (0.5 - sy * 0.5) * height());
}

QVariantMap ViewportItem::pickAt(qreal x, qreal y) const {
    QVariantMap m;
    auto pk = picker();
    if (!pk) return m;
    PickHit h = pk->pick(rayAt({x, y}));
    m["kind"] = int(h.kind);
    m["object"] = QVariant::fromValue<quint64>(h.object);
    m["atom"] = h.atom;
    m["bond"] = h.bond;
    m["x"] = h.world.x;
    m["y"] = h.world.y;
    m["z"] = h.world.z;
    return m;
}

QVariantList ViewportItem::gizmo() const {
    // screen-space directions of the world axes for the orientation gizmo
    QVariantList out;
    const char* names[3] = {"X", "Y", "Z"};
    for (int i = 0; i < 3; ++i) {
        Vec3 a{i == 0 ? 1.0 : 0.0, i == 1 ? 1.0 : 0.0, i == 2 ? 1.0 : 0.0};
        double x = dot(a, m_camera.right()), y = dot(a, m_camera.up()), z = dot(a, -m_camera.forward());
        out.append(QVariantMap{{"name", names[i]}, {"x", x}, {"y", -y}, {"z", z}});
    }
    return out;
}

int ViewportItem::requestCapture(const Camera& cam, QSize pixels, int samples, bool transparent, SnapshotPtr snap) {
    CaptureRequest r;
    r.id = m_nextCapture++;
    r.snap = snap ? snap : m_snap;
    r.camera = cam;
    r.size = pixels;
    r.samples = samples;
    r.transparent = transparent;
    r.dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    {
        std::lock_guard<std::mutex> lock(m_captureMutex);
        m_pendingCaptures.push_back(r);
    }
    update();
    return r.id;
}

int ViewportItem::captureCurrent(int w, int h, int samples, bool transparent) {
    return requestCapture(m_camera, QSize(w, h), samples, transparent);
}

// ------------------------------------------------------------------------------- overlay
void ViewportItem::scheduleOverlay() {
    if (m_overlayPending) return;
    m_overlayPending = true;
    QTimer::singleShot(0, this, [this] { m_overlayPending = false; rebuildOverlay(); });
}

void ViewportItem::rebuildOverlay() {
    QVariantList list;
    if (m_snap) {
        for (const LabelItem& l : m_snap->labels) {
            QPointF p = project(l.world.x, l.world.y, l.world.z);
            bool vis = p.x() > -50 && p.y() > -50 && p.x() < width() + 50 && p.y() < height() + 50;
            if (!vis) continue;
            if (m_snap->clipEnabled && l.kind == LabelItem::Measurement && dot(m_snap->clipNormal, l.world) > m_snap->clipD) continue;
            list.append(QVariantMap{{"x", p.x()}, {"y", p.y()}, {"text", l.text}, {"kind", int(l.kind)}, {"selected", l.selected},
                                    {"object", QVariant::fromValue<quint64>(l.object)}});
        }
        if (m_snap->planeHandle) {
            const Vec3& w = m_snap->planeHandle->world;
            m_planeHandlePx = project(w.x, w.y, w.z);
            m_planeHandleVisible = m_planeHandlePx.x() > -20;
        } else {
            m_planeHandleVisible = false;
        }
    }
    m_overlay = list;
    emit overlayChanged();
}

void ViewportItem::geometryChange(const QRectF& n, const QRectF& o) {
    QQuickRhiItem::geometryChange(n, o);
    if (m_scaleStep != 0 && n.size() != o.size()) applyScaleStep(m_scaleStep);
    scheduleOverlay();
}

// ------------------------------------------------------------------------------- handles
bool ViewportItem::hitPlaneHandle(QPointF p) const {
    if (!m_planeHandleVisible || !m_snap || !m_snap->planeHandle) return false;
    return QLineF(p, m_planeHandlePx).length() <= 10.0;
}

bool ViewportItem::hitTorsionRing(QPointF p) const {
    if (!m_snap || !m_snap->torsion) return false;
    const TorsionGizmo& g = *m_snap->torsion;
    QPointF prev;
    for (int i = 0; i <= 72; ++i) {
        double t = 2 * kPi * i / 72;
        Vec3 w = g.center + (g.u * std::cos(t) + g.v * std::sin(t)) * g.radius;
        QPointF s = project(w.x, w.y, w.z);
        if (i > 0) {
            QLineF seg(prev, s);
            double len2 = seg.dx() * seg.dx() + seg.dy() * seg.dy();
            double u = len2 > 0 ? ((p.x() - prev.x()) * seg.dx() + (p.y() - prev.y()) * seg.dy()) / len2 : 0;
            u = std::clamp(u, 0.0, 1.0);
            QPointF q = prev + QPointF(seg.dx() * u, seg.dy() * u);
            if (QLineF(p, q).length() <= 9.0) return true;
        }
        prev = s;
    }
    // inside the (translucent) disc also grabs the handle
    bool ok = false;
    torsionAngleAt(p, &ok);
    if (!ok) return false;
    Ray r = rayAt(p);
    double den = dot(g.axis, r.dir);
    if (std::abs(den) < 1e-6) return false;
    double t = dot(g.axis, g.center - r.origin) / den;
    return length(r.origin + r.dir * t - g.center) <= g.radius;
}

double ViewportItem::torsionAngleAt(QPointF p, bool* ok) const {
    *ok = false;
    if (!m_snap || !m_snap->torsion) return 0;
    const TorsionGizmo& g = *m_snap->torsion;
    Ray r = rayAt(p);
    double den = dot(g.axis, r.dir);
    Vec3 q;
    if (std::abs(den) < 0.08) {
        // edge-on ring: use the closest point on the ring plane projected from the screen
        q = r.origin + r.dir * dot(g.center - r.origin, r.dir);
    } else {
        double t = dot(g.axis, g.center - r.origin) / den;
        q = r.origin + r.dir * t;
    }
    Vec3 d = q - g.center;
    d = d - g.axis * dot(d, g.axis);
    if (length2(d) < 1e-12) return 0;
    *ok = true;
    return std::atan2(dot(d, g.v), dot(d, g.u)) / kDeg;
}

double ViewportItem::planeOffsetAt(QPointF p) const {
    // closest point between the mouse ray and the line through the drag anchor along the plane normal
    Ray r = rayAt(p);
    Vec3 w0 = m_dragAnchor - r.origin;
    double a = dot(m_dragNormal, m_dragNormal), b = dot(m_dragNormal, r.dir), c = dot(r.dir, r.dir);
    double d = dot(m_dragNormal, w0), e = dot(r.dir, w0);
    double den = a * c - b * b;
    if (std::abs(den) < 1e-9) return m_dragStartValue;
    double s = (b * e - c * d) / den;  // parameter along the normal line
    return m_dragStartValue + s;
}

Vec3 ViewportItem::moveDeltaAt(QPointF p, bool snap) const {
    Ray r = rayAt(p);
    Vec3 d;
    if (!m_axisLock.isEmpty()) {
        // closest point between the ray and the axis line through the anchor
        Vec3 ax{m_axisLock == QLatin1String("x") ? 1.0 : 0.0, m_axisLock == QLatin1String("y") ? 1.0 : 0.0, m_axisLock == QLatin1String("z") ? 1.0 : 0.0};
        Vec3 w0 = m_dragAnchor - r.origin;
        double b = dot(ax, r.dir), dd = dot(ax, w0), e = dot(r.dir, w0);
        double den = 1.0 - b * b;
        if (std::abs(den) > 1e-9) d = ax * ((b * e - dd) / den);
    } else {
        double den = dot(m_dragNormal, r.dir);
        if (std::abs(den) > 1e-9) {
            double t = dot(m_dragNormal, m_dragAnchor - r.origin) / den;
            d = r.origin + r.dir * t - m_dragAnchor;
        }
    }
    if (snap) {
        d.x = std::round(d.x * 10.0) / 10.0;
        d.y = std::round(d.y * 10.0) / 10.0;
        d.z = std::round(d.z * 10.0) / 10.0;
    }
    return d;
}

// ------------------------------------------------------------------------------- input
void ViewportItem::mousePressEvent(QMouseEvent* e) {
    forceActiveFocus(Qt::MouseFocusReason);
    emit activated();
    m_pressPos = m_lastPos = e->position();
    m_pressMods = e->modifiers();
    m_dragButton = e->button();
    m_dragStartCamera = m_camera;
    m_anim.stop();
    if (e->button() == Qt::MiddleButton) {
        m_dragKind = (e->modifiers() & Qt::ShiftModifier) ? DragPan : (e->modifiers() & Qt::ControlModifier) ? DragZoom : DragOrbit;
    } else if (e->button() == Qt::RightButton) {
        m_dragKind = DragPending;
    } else if (e->button() == Qt::LeftButton) {
        if (e->modifiers() & Qt::AltModifier) m_dragKind = DragOrbit;
        else if (m_navMode == QLatin1String("orbit")) m_dragKind = DragOrbit;
        else if (m_navMode == QLatin1String("pan")) m_dragKind = DragPan;
        else if (m_navMode == QLatin1String("zoom")) m_dragKind = DragZoom;
        else if (m_navMode == QLatin1String("transform") && picker()) {
            PickHit h = picker()->pick(rayAt(e->position()));
            if (h.kind == PickHit::Atom) {
                m_dragKind = DragMove;
                m_dragObject = h.object;
                m_dragAtom = h.atom;
                m_dragAnchor = h.world;
                m_dragNormal = m_camera.forward();
                emit moveDrag(h.object, h.atom, 0, 0, 0, 0);
            } else {
                m_dragKind = DragPending;
            }
        } else if (hitPlaneHandle(e->position())) {
            m_dragKind = DragPlane;
            const PlaneHandle& h = *m_snap->planeHandle;
            m_dragObject = h.plane;
            m_dragAnchor = h.world;
            m_dragNormal = h.normal;
            m_dragStartValue = 0;
            emit planeDrag(m_dragObject, 0.0, 0);
        } else if (hitTorsionRing(e->position())) {
            bool ok = false;
            m_dragKind = DragTorsion;
            m_dragObject = m_snap->torsion->measurement;
            m_dragStartAngle = torsionAngleAt(e->position(), &ok);
            m_dragStartValue = m_snap->torsion->current;
            emit torsionDrag(m_dragObject, m_dragStartValue, 0);
        } else {
            m_dragKind = DragPending;
        }
    }
    emit interactingChanged();
    e->accept();
}

void ViewportItem::mouseMoveEvent(QMouseEvent* e) {
    QPointF p = e->position();
    QPointF d = p - m_lastPos;
    m_lastPos = p;
    switch (m_dragKind) {
    case DragPending:
        if (QLineF(p, m_pressPos).length() > 4.0) {
            if (m_dragButton == Qt::RightButton) m_dragKind = DragOrbit;
            else m_dragKind = DragBox;
        }
        break;
    case DragOrbit: {
        Camera c = m_camera;
        c.orbit(-d.x() * 0.35, d.y() * 0.35);
        m_camera = c;
        cameraTouched();
        break;
    }
    case DragPan:
        panStep(d.x(), d.y());
        break;
    case DragZoom: {
        Camera c = m_camera;
        c.dolly(std::exp(d.y() * 0.008));
        m_camera = c;
        cameraTouched();
        break;
    }
    case DragBox:
        m_boxRect = QRectF(m_pressPos, p).normalized();
        emit boxRectChanged();
        break;
    case DragPlane: {
        double off = planeOffsetAt(p);
        emit planeDrag(m_dragObject, off, 1);
        break;
    }
    case DragMove: {
        Vec3 d = moveDeltaAt(p, e->modifiers() & Qt::ControlModifier);
        emit moveDrag(m_dragObject, m_dragAtom, d.x, d.y, d.z, 1);
        break;
    }
    case DragTorsion: {
        bool ok = false;
        double a = torsionAngleAt(p, &ok);
        if (ok) {
            double v = wrapDegrees(m_dragStartValue + wrapDegrees(a - m_dragStartAngle));
            if (e->modifiers() & Qt::ShiftModifier) v = std::round(v / 5.0) * 5.0;
            emit torsionDrag(m_dragObject, v, 1);
        }
        break;
    }
    default:
        break;
    }
    if (m_dragKind == DragNone) updateHover(p);
    e->accept();
}

void ViewportItem::mouseReleaseEvent(QMouseEvent* e) {
    QPointF p = e->position();
    DragKind k = m_dragKind;
    m_dragKind = DragNone;
    int mods = int(m_pressMods);
    switch (k) {
    case DragPending:
        if (m_dragButton == Qt::RightButton) {
            emit contextMenuRequested(p.x(), p.y());
        } else if (auto pk = picker()) {
            PickHit h = pk->pick(rayAt(p));
            emit picked(int(h.kind), h.object, h.atom, h.bond, mods, false);
        }
        break;
    case DragBox: {
        QVariantList hits;
        if (auto pk = picker()) {
            auto atoms = pk->boxSelect(m_boxRect, [this](const Vec3& w, QPointF& px) {
                px = project(w.x, w.y, w.z);
                return px.x() > -1e5;
            });
            for (auto& [obj, atom] : atoms) hits.append(QVariantList{QVariant::fromValue<quint64>(obj), atom});
        }
        m_boxRect = QRectF();
        emit boxRectChanged();
        emit boxSelected(hits, mods);
        break;
    }
    case DragPlane:
        emit planeDrag(m_dragObject, planeOffsetAt(p), 2);
        break;
    case DragMove: {
        Vec3 d = moveDeltaAt(p, e->modifiers() & Qt::ControlModifier);
        emit moveDrag(m_dragObject, m_dragAtom, d.x, d.y, d.z, 2);
        break;
    }
    case DragTorsion: {
        bool ok = false;
        double a = torsionAngleAt(p, &ok);
        double v = ok ? wrapDegrees(m_dragStartValue + wrapDegrees(a - m_dragStartAngle)) : m_dragStartValue;
        if (e->modifiers() & Qt::ShiftModifier) v = std::round(v / 5.0) * 5.0;
        emit torsionDrag(m_dragObject, v, 2);
        break;
    }
    case DragOrbit:
    case DragPan:
    case DragZoom:
        emit cameraSettled();
        break;
    default:
        break;
    }
    emit interactingChanged();
    update();
    e->accept();
}

void ViewportItem::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    auto pk = picker();
    if (!pk) return;
    PickHit h = pk->pick(rayAt(e->position()));
    if (!h.valid()) { fitAll(); return; }
    emit picked(int(h.kind), h.object, h.atom, h.bond, int(e->modifiers()), true);
    Camera c = m_camera;
    c.target = h.world;
    c.distance = std::max(4.0, c.distance * 0.6);
    setCamera(c, true);
}

void ViewportItem::updateHover(QPointF p) {
    auto pk = picker();
    if (!pk) return;
    PickHit h = pk->pick(rayAt(p));
    int a = -1, b = -1;
    const SceneSnapshot& S = pk->snapshot();
    if (h.kind == PickHit::Atom)
        for (size_t i = 0; i < S.pickAtoms.size(); ++i)
            if (S.pickAtoms[i].first == h.object && S.pickAtoms[i].second == h.atom) { a = int(i); break; }
    if (h.kind == PickHit::Bond)
        for (size_t i = 0; i < S.pickBonds.size(); ++i)
            if (S.pickBonds[i].first == h.object && S.pickBonds[i].second == h.bond) { b = int(i); break; }
    bool changed = a != m_hoverAtomPick || b != m_hoverBondPick;
    m_hoverAtomPick = a;
    m_hoverBondPick = b;
    bool valid = h.valid();
    QVector3D hp(float(h.world.x), float(h.world.y), float(h.world.z));
    if (valid != m_hoverValid || hp != m_hoverPoint) {
        m_hoverValid = valid;
        m_hoverPoint = hp;
        emit hoverChanged();
    }
    if (hitPlaneHandle(p) || hitTorsionRing(p)) setCursor(Qt::SizeAllCursor);
    else setCursor(Qt::ArrowCursor);
    if (changed) update();
}

void ViewportItem::hoverMoveEvent(QHoverEvent* e) { updateHover(e->position()); }

void ViewportItem::hoverLeaveEvent(QHoverEvent*) {
    if (m_hoverAtomPick >= 0 || m_hoverBondPick >= 0) { m_hoverAtomPick = m_hoverBondPick = -1; update(); }
    if (m_hoverValid) { m_hoverValid = false; emit hoverChanged(); }
}

void ViewportItem::wheelEvent(QWheelEvent* e) {
    double steps = e->angleDelta().y() / 120.0;
    if (steps == 0) return;
    double f = std::pow(0.86, steps);
    Camera c = m_camera;
    // zoom towards the point under the cursor
    Vec3 anchor = c.target;
    if (auto pk = picker()) {
        Ray r = rayAt(e->position());
        PickHit h = pk->pick(r);
        if (h.valid()) anchor = h.world;
        else {
            double den = dot(c.forward(), r.dir);
            if (std::abs(den) > 1e-6) anchor = r.origin + r.dir * (dot(c.target - r.origin, c.forward()) / den);
        }
    }
    double newDist = std::clamp(c.distance * f, 0.05, 1e6);
    double realF = newDist / c.distance;
    c.target = anchor + (c.target - anchor) * realF;
    c.distance = newDist;
    m_anim.stop();
    m_camera = c;
    cameraTouched();
    e->accept();
}

void ViewportItem::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && m_dragKind != DragNone) {
        if (m_dragKind == DragPlane) emit planeDrag(m_dragObject, 0.0, 3);
        if (m_dragKind == DragTorsion) emit torsionDrag(m_dragObject, m_dragStartValue, 3);
        if (m_dragKind == DragMove) emit moveDrag(m_dragObject, m_dragAtom, 0, 0, 0, 3);
        if (m_dragKind == DragOrbit || m_dragKind == DragPan || m_dragKind == DragZoom) setCamera(m_dragStartCamera, false);
        m_dragKind = DragNone;
        m_boxRect = QRectF();
        emit boxRectChanged();
        emit interactingChanged();
        e->accept();
        return;
    }
    QQuickRhiItem::keyPressEvent(e);
}

} // namespace forma
