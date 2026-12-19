// QRhi renderer (Vulkan / D3D / Metal / OpenGL via Qt RHI).
// Frame: shadow map → prepass (normals, linear depth, selection mask) → SSAO + blur →
// 4× MSAA main pass (studio background, ground, impostor atoms, bond tubes, meshes,
// lines, transparent planes / shells, ghosts, orbital ray-march, probability points) →
// temporal accumulation (jittered progressive refinement of the raster image) →
// post (ACES tone map, selection outline, sRGB, dither).
#pragma once
#include "GpuInfo.h"
#include "SceneSnapshot.h"
#include "core/Camera.h"
#include <QImage>
#include <QSize>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <unordered_set>
#include <rhi/qrhi.h>

namespace forma {

struct FrameParams {
    SnapshotPtr snap;
    Camera camera;
    QSize pixelSize;
    double dpr = 1.0;
    bool transparentBackground = false;
    int accumFrame = 0;            // 0 = fresh frame (history reset)
    int quality = 1;               // 0 draft (interaction), 1 interactive, 2 high
    int hoverAtomPick = -1;        // SphereInstance::pick of the hovered atom
    int hoverBondPick = -1;        // TubeInstance::pick of the hovered bond
    int firstSample = 0;           // offscreen captures: number of the first accumulated sample in this call
    bool resolve = true;           // offscreen captures: write the final image (only after the last samples)
};

struct CaptureRequest {
    int id = 0;
    SnapshotPtr snap;
    Camera camera;
    QSize size;
    int samples = 16;              // accumulated jittered frames
    bool transparent = false;
    double dpr = 1.0;
    int quality = 2;               // 0 draft, 1 interactive, 2 high (stills)
};

class Renderer {
public:
    Renderer();
    ~Renderer();
    /// `reportDevice` false for auxiliary renderers (GPU calibration) that must not change what
    /// the application believes it renders on.
    void setRhi(QRhi* rhi, bool reportDevice = true);
    QRhi* rhi() const { return m_rhi; }
    /// Use this profile instead of the process-wide active profile (GPU calibration).
    void setFixedProfile(const RenderProfile& p);

    /// Render the viewport frame into `target` (Qt Quick item target, RGBA8).
    void renderFrame(QRhiCommandBuffer* cb, QRhiRenderTarget* target, const FrameParams& fp);
    /// Render a capture offscreen, at most `maxSamples` accumulated samples per call: a capture
    /// continues over several calls (frames) so that no single GPU submission runs long enough to
    /// trip the Windows GPU timeout on slow (integrated) GPUs. Returns true once the last samples
    /// are rendered and the readback is queued; `done` is then invoked (render thread) with the
    /// image, or with a null image when the GPU could not deliver it.
    bool renderCapture(QRhiCommandBuffer* cb, const CaptureRequest& req, std::function<void(int, QImage)> done, int maxSamples = 1 << 20);
    /// Most samples one capture accumulates.
    static int maxCaptureSamples();
    /// Readbacks queued and not yet delivered: they complete only as later frames are rendered.
    bool readbacksPending() const { return m_pendingReadbacks > 0; }

    QString backendName() const;
    /// True when a pipeline failed to compile on this driver (its draws are being skipped).
    bool hasFailedPipelines() const { return !m_failedPipelines.empty(); }
    double lastGpuMs() const { return m_lastGpuMs; }

private:
    struct Targets;
    struct GpuScene;
    struct GpuMesh { std::weak_ptr<const Mesh> src; std::unique_ptr<QRhiBuffer> vbuf, ibuf; quint32 count = 0; };

    void createStatic(QRhiResourceUpdateBatch* u);
    void ensurePipelines(Targets& t, QRhiRenderPassDescriptor* finalRp);
    std::unique_ptr<Targets> createTargets(QSize size, bool offscreen, int msaa);
    void applyProfile();
    int supportedSamples(int wanted) const;
    GpuScene* gpuScene(const SnapshotPtr& snap, QRhiResourceUpdateBatch* u);
    GpuMesh* gpuMesh(const std::shared_ptr<const Mesh>& m, QRhiResourceUpdateBatch* u);
    QRhiTexture* volumeTexture(const std::shared_ptr<const OrbitalVolume>& v, QRhiResourceUpdateBatch* u);
    void runFrame(QRhiCommandBuffer* cb, Targets& t, QRhiRenderTarget* finalTarget, QRhiRenderPassDescriptor* finalRp,
                  const FrameParams& fp, int iterations, int slotBase, QRhiResourceUpdateBatch* u, bool offscreen);
    QRhiGraphicsPipeline* makePipeline(const QString& vs, const QString& fs, QRhiRenderPassDescriptor* rp, QRhiShaderResourceBindings* layout,
                                       const QRhiVertexInputLayout& il, std::function<void(QRhiGraphicsPipeline*)> cfg, int samples);

    QRhi* m_rhi = nullptr;
    int m_msaa = 1;
    QRhiTexture::Format m_hdrFormat = QRhiTexture::RGBA16F;
    QRhiTexture::Format m_volFormat = QRhiTexture::R16F;
    std::vector<std::unique_ptr<QRhiResource>> m_owned;   // static resources
    QRhiBuffer *m_frameUbo = nullptr, *m_drawUbo = nullptr;
    int m_frameStride = 0, m_drawStride = 0, m_frameSlots = 0, m_drawSlots = 0;
    QRhiBuffer *m_quadVb = nullptr, *m_lineVb = nullptr, *m_tubeVb = nullptr, *m_tubeIb = nullptr, *m_cubeVb = nullptr;
    quint32 m_tubeIndexCount = 0;
    QRhiSampler *m_linear = nullptr, *m_nearest = nullptr, *m_linear3d = nullptr;
    QRhiTexture *m_dummy3d = nullptr, *m_white = nullptr;
    std::unique_ptr<Targets> m_view, m_viewAlt, m_capture;
    RenderProfile m_profile;
    int m_profileGen = -1;
    std::optional<RenderProfile> m_fixedProfile;
    int m_captureId = -1;          // capture in progress (renderCapture over several calls)
    int m_captureDone = 0;         // its samples accumulated so far; 0 = start afresh
    // pipelines whose create() failed (driver shader-compiler errors): never bound, their draws are
    // skipped, because binding an incomplete pipeline state loses the device on Direct3D 12
    std::unordered_set<const QRhiGraphicsPipeline*> m_failedPipelines;
    std::map<uint64_t, std::unique_ptr<GpuScene>> m_scenes;
    std::map<const Mesh*, GpuMesh> m_meshes;
    // Orbital volume textures: two, so that the viewport and a capture in progress (stills use
    // finer grids) do not evict each other's texture every frame.
    struct VolumeEntry {
        const OrbitalVolume* key = nullptr;
        std::weak_ptr<const OrbitalVolume> src;
        std::unique_ptr<QRhiTexture> tex;
        uint64_t lastUse = 0;
    };
    VolumeEntry m_volumes[2];
    uint64_t m_volumeUses = 0;
    int m_pendingReadbacks = 0;
    bool m_staticReady = false;
    double m_lastGpuMs = 0;
    std::vector<std::unique_ptr<QRhiReadbackResult>> m_readbacks;
};

} // namespace forma
