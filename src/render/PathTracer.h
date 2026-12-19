// Progressive path tracer for stills and the viewport "Path traced" lighting model,
// running on NVIDIA GPUs through CUDA when available and on all CPU cores otherwise
// (both execute the same kernel, PtKernel.h).  Unidirectional Monte Carlo path tracing with next-event estimation of
// the studio area lights (key / fill / top softboxes as spherical caps), a
// gradient environment dome, GGX + Lambert surfaces, stochastic transparency for
// translucent sheets, a ground shadow catcher, and emission-absorption ray
// marching for orbital volumes.  Lines and probability points are composited
// with a depth test after tracing (they are display overlays, not surfaces).
// Optional à-trous denoising guided by normal / depth / albedo, and adaptive
// sampling that stops converged pixels.
#pragma once
#include "SceneSnapshot.h"
#include "core/Camera.h"
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QQuickImageProvider>
#include <QSize>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>

namespace forma {

struct PathTraceSettings {
    int samples = 256;          // target samples per pixel
    bool denoise = true;
    bool adaptive = true;
    double intensity = 1.0;     // light intensity multiplier
    double softness = 0.35;     // softbox angular size (0 hard … 1 very soft)
    double exposure = 1.0;
    bool transparent = false;   // transparent background (premultiplied alpha)
    int maxBounces = 3;
    bool useGpu = true;         // trace with CUDA when an NVIDIA GPU is available (CPU otherwise)
};

class PathTracer {
public:
    PathTracer(SnapshotPtr snap, const Camera& cam, QSize size, const PathTraceSettings& s);
    ~PathTracer();
    /// One progressive pass: one more sample for every pixel that is still active.
    /// Returns false when every pixel has converged or the target is reached.
    bool pass(const std::atomic<bool>* cancel = nullptr);
    int samples() const;
    int activePixels() const;
    QImage image(bool final = false) const;
    QString device() const;     // "CUDA · <GPU>" or "CPU · N threads"
    bool onGpu() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

/// Blocking high-quality still (used by image export).
QImage renderPathTracedStill(SnapshotPtr snap, const Camera& cam, QSize size, const PathTraceSettings& s, const std::atomic<bool>* cancel,
                             const std::function<void(double)>& progress, QString* device = nullptr);

class PathTraceImageProvider : public QQuickImageProvider {
public:
    PathTraceImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    static PathTraceImageProvider* instance();
    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;
    void put(const QImage& img);

private:
    QMutex m_mutex;
    QImage m_image;
};

/// Background progressive driver for the viewport preview. Publishes frames through
/// PathTraceImageProvider ("image://pathtrace/<n>").
class PathTraceRunner : public QObject {
    Q_OBJECT
public:
    PathTraceRunner();
    ~PathTraceRunner() override;
    void start(SnapshotPtr snap, const Camera& cam, QSize size, const PathTraceSettings& s);
    void stop();
    bool running() const { return m_running.load(); }

signals:
    void progress(int samples, int target, const QString& url, const QString& device);

private:
    std::thread m_thread;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_running{false};
    std::atomic<int> m_generation{0};
    int m_frame = 0;
};

} // namespace forma
