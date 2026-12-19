// 3D viewport: a QQuickRhiItem hosting the FORMA renderer, camera navigation,
// picking, box selection, handle drags and overlay projection for QML.
#pragma once
#include "Picking.h"
#include "Renderer.h"
#include <QImage>
#include <QPointer>
#include <QQuickRhiItem>
#include <QVariantAnimation>
#include <QVector3D>
#include <QtQml/qqmlregistration.h>
#include <deque>
#include <mutex>

namespace forma {

class ViewportItem : public QQuickRhiItem {
    Q_OBJECT

    Q_PROPERTY(QString navMode READ navMode WRITE setNavMode NOTIFY navModeChanged)
    Q_PROPERTY(bool orthographic READ orthographic WRITE setOrthographic NOTIFY cameraChanged)
    Q_PROPERTY(double yaw READ yaw NOTIFY cameraChanged)
    Q_PROPERTY(double pitch READ pitch NOTIFY cameraChanged)
    Q_PROPERTY(QVariantList overlay READ overlay NOTIFY overlayChanged)
    Q_PROPERTY(QPointF planeHandle READ planeHandle NOTIFY overlayChanged)
    Q_PROPERTY(bool planeHandleVisible READ planeHandleVisible NOTIFY overlayChanged)
    Q_PROPERTY(QVariantList gizmo READ gizmo NOTIFY cameraChanged)
    Q_PROPERTY(QRectF boxRect READ boxRect NOTIFY boxRectChanged)
    Q_PROPERTY(bool refining READ refining NOTIFY refineChanged)
    Q_PROPERTY(int refineFrame READ refineFrame NOTIFY refineChanged)
    Q_PROPERTY(int refineTarget READ refineTarget NOTIFY refineChanged)
    Q_PROPERTY(QVector3D hoverPoint READ hoverPoint NOTIFY hoverChanged)
    Q_PROPERTY(bool hoverValid READ hoverValid NOTIFY hoverChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(bool interacting READ interacting NOTIFY interactingChanged)
    Q_PROPERTY(QString backend READ backend NOTIFY backendChanged)
    Q_PROPERTY(int viewIndex READ viewIndex WRITE setViewIndex NOTIFY viewIndexChanged)
    Q_PROPERTY(double frameMs READ frameMs NOTIFY statsChanged)
    Q_PROPERTY(double gpuMs READ gpuMs NOTIFY statsChanged)
    Q_PROPERTY(QSize renderPixels READ renderPixels NOTIFY statsChanged)
    Q_PROPERTY(double renderScale READ renderScale NOTIFY renderScaleChanged)
    Q_PROPERTY(bool dynamicResolution READ dynamicResolution WRITE setDynamicResolution NOTIFY dynamicResolutionChanged)

public:
    explicit ViewportItem(QQuickItem* parent = nullptr);
    ~ViewportItem() override;

    void setSnapshot(SnapshotPtr s);
    SnapshotPtr snapshot() const { return m_snap; }
    const Camera& camera() const { return m_camera; }
    void setCamera(const Camera& c, bool animate = false);
    void setHomeCamera(const Camera& c) { m_home = c; }
    std::shared_ptr<const Picker> picker() const;

    QString navMode() const { return m_navMode; }
    void setNavMode(const QString& m);
    bool orthographic() const { return m_camera.orthographic; }
    void setOrthographic(bool o);
    double yaw() const { return m_camera.yaw; }
    double pitch() const { return m_camera.pitch; }
    QVariantList overlay() const { return m_overlay; }
    QPointF planeHandle() const { return m_planeHandlePx; }
    bool planeHandleVisible() const { return m_planeHandleVisible; }
    QVariantList gizmo() const;
    QRectF boxRect() const { return m_boxRect; }
    bool refining() const { return m_refineFrame < m_refineTarget; }
    int refineFrame() const { return m_refineFrame; }
    int refineTarget() const { return m_refineTarget; }
    QVector3D hoverPoint() const { return m_hoverPoint; }
    bool hoverValid() const { return m_hoverValid; }
    bool reducedMotion() const { return m_reducedMotion; }
    void setReducedMotion(bool r);
    bool interacting() const { return m_dragKind != DragNone || m_anim.state() == QAbstractAnimation::Running || m_navigating; }
    /// Benchmark hook: treat programmatic camera motion as user navigation (draft quality, dynamic resolution).
    void setNavigating(bool on) { m_navigating = on; update(); }
    QString backend() const { return m_backend; }
    int viewIndex() const { return m_viewIndex; }
    void setViewIndex(int i);
    double frameMs() const { return m_frameMs; }
    double gpuMs() const { return m_gpuMs; }
    QSize renderPixels() const { return m_renderPixels; }
    double renderScale() const { return m_renderScale; }
    bool dynamicResolution() const { return m_dynamicResolution; }
    void setDynamicResolution(bool on);

    Q_INVOKABLE void fitAll();
    Q_INVOKABLE void fitBox(double x0, double y0, double z0, double x1, double y1, double z1);
    Q_INVOKABLE void home();
    Q_INVOKABLE void snapAxis(const QString& axis);   // "+x", "-x", "+y", "-y", "+z", "-z", "iso"
    Q_INVOKABLE void zoomStep(double steps);
    Q_INVOKABLE void orbitStep(double dYaw, double dPitch);
    Q_INVOKABLE void panStep(double dxPx, double dyPx);
    Q_INVOKABLE QPointF project(double x, double y, double z) const;
    Q_INVOKABLE QVariantMap pickAt(qreal x, qreal y) const;
    Q_INVOKABLE void setAxisLock(const QString& axis) { m_axisLock = axis; }
    /// Offscreen render; result delivered through captureReady(id, image). `snap` defaults to the current snapshot.
    int requestCapture(const Camera& cam, QSize pixels, int samples, bool transparent, SnapshotPtr snap = {});
    Q_INVOKABLE int captureCurrent(int width, int height, int samples, bool transparent);

    // render-thread → GUI-thread feedback
    void reportFrame(int accumFrame, int accumTarget, const QString& backend, double frameMs, double gpuMs, QSize pixels);

signals:
    void navModeChanged();
    void cameraChanged();
    void cameraSettled();
    void overlayChanged();
    void boxRectChanged();
    void refineChanged();
    void hoverChanged();
    void reducedMotionChanged();
    void interactingChanged();
    void backendChanged();
    void viewIndexChanged();
    void statsChanged();
    void renderScaleChanged();
    void dynamicResolutionChanged();
    void picked(int kind, quint64 object, quint32 atom, quint32 bond, int modifiers, bool doubleClick);
    void boxSelected(const QVariantList& atoms, int modifiers);
    void planeDrag(quint64 plane, double offset, int phase);        // phase: 0 begin, 1 move, 2 commit, 3 cancel
    void torsionDrag(quint64 measurement, double angleDeg, int phase);
    void moveDrag(quint64 object, quint32 atom, double dx, double dy, double dz, int phase);  // transform tool
    void contextMenuRequested(qreal x, qreal y);
    void captureReady(int id, const QImage& image);
    void activated();

protected:
    QQuickRhiItemRenderer* createRenderer() override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void hoverMoveEvent(QHoverEvent* e) override;
    void hoverLeaveEvent(QHoverEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void geometryChange(const QRectF& n, const QRectF& o) override;

private:
    friend class ViewportRenderer;
    enum DragKind { DragNone, DragOrbit, DragPan, DragZoom, DragBox, DragPlane, DragTorsion, DragMove, DragPending };
    Ray rayAt(QPointF p) const;
    double aspect() const { return height() > 0 ? width() / height() : 1.0; }
    void scheduleOverlay();
    void rebuildOverlay();
    void cameraTouched();
    void updateHover(QPointF p);
    bool hitPlaneHandle(QPointF p) const;
    bool hitTorsionRing(QPointF p) const;
    double torsionAngleAt(QPointF p, bool* ok) const;
    double planeOffsetAt(QPointF p) const;
    Vec3 moveDeltaAt(QPointF p, bool snap) const;

    SnapshotPtr m_snap;
    mutable std::shared_ptr<const Picker> m_picker;
    Camera m_camera, m_home, m_animFrom, m_animTo;
    QVariantAnimation m_anim;
    QString m_navMode = QStringLiteral("select");
    QVariantList m_overlay;
    QPointF m_planeHandlePx;
    bool m_planeHandleVisible = false;
    QRectF m_boxRect;
    bool m_overlayPending = false;
    int m_refineFrame = 0, m_refineTarget = 0;
    QVector3D m_hoverPoint;
    bool m_hoverValid = false;
    int m_hoverAtomPick = -1, m_hoverBondPick = -1;
    bool m_reducedMotion = false;
    QString m_backend;
    int m_viewIndex = 0;
    double m_frameMs = 0, m_gpuMs = 0;
    QSize m_renderPixels;
    // dynamic resolution
    void updateRenderScale(double gpuMs);
    void applyScaleStep(int step);
    bool m_dynamicResolution = true, m_wasMoving = false, m_scaleLocked = false, m_navigating = false;
    double m_renderScale = 1.0, m_scaleAcc = 0, m_scaleBaseMs = 0;
    int m_scaleStep = 0, m_scaleMemory = 0, m_scaleSettle = 0, m_scaleSamples = 0;

    DragKind m_dragKind = DragNone;
    Qt::MouseButton m_dragButton = Qt::NoButton;
    QPointF m_pressPos, m_lastPos;
    Qt::KeyboardModifiers m_pressMods;
    Camera m_dragStartCamera;
    double m_dragStartValue = 0, m_dragStartAngle = 0;
    ObjectId m_dragObject = kNoObject;
    Vec3 m_dragAnchor, m_dragNormal;
    AtomId m_dragAtom = kNoAtom;
    QString m_axisLock;

    std::mutex m_captureMutex;
    std::deque<CaptureRequest> m_pendingCaptures;
    int m_nextCapture = 1;
};

} // namespace forma
