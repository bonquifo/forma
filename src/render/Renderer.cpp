#include "Renderer.h"
#include "GpuInfo.h"
#include <QFile>
#include <QMatrix4x4>
#include <QtCore/qfloat16.h>
#include <algorithm>
#include <cstring>

namespace forma {

namespace {

struct FrameUbo {
    float view[16], proj[16], invView[16], invProj[16], lightViewProj[16];
    float viewport[4], camPos[4], camFwd[4], lightDir[4], clipPlane[4], hlPlane[4], hlColor[4], flags[4];
    float bgTop[4], bgBottom[4], ground[4], params[4], jitter[4], selColor[4], originW[4], flags2[4], hover[4];
};
static_assert(sizeof(FrameUbo) == 5 * 64 + 17 * 16, "std140 layout");

struct DrawUbo {
    float color[4], material[4], xform[4], volA[4], volPos[4], volNeg[4], slice[4], volB[4];
};
static_assert(sizeof(DrawUbo) == 128, "std140 layout");

constexpr int kShadowRef = 2048;   // penumbra width is defined relative to a 2048² map at every tier
constexpr int kFrameSlots = 80;
constexpr int kDrawSlots = 1024;

QShader loadShader(const QString& name) {
    QFile f(QStringLiteral(":/shaders/") + name + QStringLiteral(".qsb"));
    if (!f.open(QIODevice::ReadOnly)) qFatal("FORMA: missing shader %s", qPrintable(name));
    return QShader::fromSerialized(f.readAll());
}

void toFloats(const QMatrix4x4& m, float* out) { std::memcpy(out, m.constData(), 64); }
QMatrix4x4 fromMat4f(const Mat4f& m) {
    QMatrix4x4 q;
    float* d = q.data();
    for (int i = 0; i < 16; ++i) d[i] = m.m[i];
    return q;
}
void lin(uint32_t rgb, float* out, float a = 1.0f) {
    auto c = [](uint32_t v) {
        float s = v / 255.0f;
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    out[0] = c((rgb >> 16) & 255);
    out[1] = c((rgb >> 8) & 255);
    out[2] = c(rgb & 255);
    out[3] = a;
}
double niceStep(double x) {
    double p = std::pow(10.0, std::floor(std::log10(std::max(x, 1e-6))));
    double f = x / p;
    return (f < 1.5 ? 1 : f < 3.5 ? 2.5 : f < 7.5 ? 5 : 10) * p;
}
float halton(int i, int b) {
    float f = 1, r = 0;
    while (i > 0) { f /= b; r += f * (i % b); i /= b; }
    return r;
}

struct LightRig { Vec3 dir; QMatrix4x4 view, proj; };
LightRig lightRig(const Camera& cam, double R) {
    Vec3 f = cam.forward(), r = cam.right();
    Vec3 rh = normalize(Vec3{r.x, r.y, 0});
    Vec3 bh = normalize(Vec3{-f.x, -f.y, 0});
    if (length2(rh) < 1e-9) rh = {1, 0, 0};
    if (length2(bh) < 1e-9) bh = {0, -1, 0};
    LightRig L;
    L.dir = normalize(rh * -0.55 + bh * 0.32 + Vec3{0, 0, 1.0});
    Vec3 eye = L.dir * (R * 3.0);
    QMatrix4x4 v;
    Vec3 up = std::abs(L.dir.z) > 0.95 ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
    v.lookAt(QVector3D(eye.x, eye.y, eye.z), QVector3D(0, 0, 0), QVector3D(up.x, up.y, up.z));
    L.view = v;
    float h = float(R * 1.75);
    L.proj.ortho(-h, h, -h, h, float(R * 0.2), float(R * 6.5));
    return L;
}

} // namespace

// ---------------------------------------------------------------------------------------------
struct Renderer::Targets {
    int msaa = 1;
    int shadowSize = kShadowRef;
    QSize size;
    bool offscreen = false;
    std::unique_ptr<QRhiTexture> shadowTex, normalDepth, mask, aoRaw, aoBlur, colorMs, colorResolved, accum[2], finalTex;
    std::unique_ptr<QRhiRenderBuffer> shadowDepth, preDepth, depthMs, finalDepth;
    std::unique_ptr<QRhiTextureRenderTarget> shadowRt, preRt, aoRawRt, aoBlurRt, mainRt, accumRt[2], finalRt;
    std::unique_ptr<QRhiRenderPassDescriptor> shadowRp, preRp, aoRp, mainRp, accumRp, finalRp;
    std::unique_ptr<QRhiShaderResourceBindings> srbBasic, srbMain, srbSsao, srbBlur, srbAccum[2], srbPost[2];
    std::unique_ptr<QRhiGraphicsPipeline> pSphereShadow, pTubeShadow, pMeshShadow, pSpherePre, pTubePre, pMeshPre, pSsao, pBlur, pBg,
        pGround, pSphere, pTube, pMesh, pMeshT, pSphereGhost, pTubeGhost, pLineDepth, pLineHidden, pPoints, pVolume, pAccum, pPost;
    QRhiRenderPassDescriptor* pipelinesFor = nullptr;
    QRhiTexture* boundVolume = nullptr;
    int accumIndex = 0;
    // Per-pipeline copies of srbBasic / srbMain (identical bindings); see srbFor in runFrame.
    struct SrbCopy {
        const QRhiShaderResourceBindings* shared;
        const QRhiGraphicsPipeline* pipeline;
        std::unique_ptr<QRhiShaderResourceBindings> srb;
    };
    std::vector<SrbCopy> srbCopies;
};

// Cached GPU resources can be evicted while the frame being recorded still uses them (the
// viewport drew with them before a capture evicted them). Qt's backends record the native
// command buffer and resource barriers when the frame ends, so these are released with
// deleteLater(), which waits until the frame is done, never with delete.
template <typename T> static void releaseLater(std::unique_ptr<T>& r) {
    if (r) r.release()->deleteLater();
}

struct Renderer::GpuScene {
    uint64_t stamp = 0;
    std::weak_ptr<const SceneSnapshot> snap;
    std::unique_ptr<QRhiBuffer> spheres, tubes, ghostSpheres, ghostTubes, lines, points;
    quint32 nSpheres = 0, nTubes = 0, nGhostSpheres = 0, nGhostTubes = 0, nLinesDepth = 0, nLinesHidden = 0, nPoints = 0;
    ~GpuScene() {
        for (auto* b : {&spheres, &tubes, &ghostSpheres, &ghostTubes, &lines, &points}) releaseLater(*b);
    }
};

Renderer::Renderer() = default;
Renderer::~Renderer() {
    m_view.reset();
    m_viewAlt.reset();
    m_capture.reset();
    m_scenes.clear();
    m_meshes.clear();
    for (VolumeEntry& e : m_volumes) releaseLater(e.tex);
    m_owned.clear();
}

void Renderer::setRhi(QRhi* rhi, bool reportDevice) {
    if (m_rhi == rhi) return;
    m_rhi = rhi;
    m_staticReady = false;
    m_failedPipelines.clear();
    m_hdrFormat = rhi->isTextureFormatSupported(QRhiTexture::RGBA16F) ? QRhiTexture::RGBA16F : QRhiTexture::RGBA8;
    m_volFormat = rhi->isTextureFormatSupported(QRhiTexture::R16F) ? QRhiTexture::R16F : QRhiTexture::R32F;
    m_profileGen = -1;
    applyProfile();
    if (!reportDevice) return;
    // tell the application which device actually renders (drives the automatic quality tier)
    const QRhiDriverInfo di = rhi->driverInfo();
    RenderDevice d;
    d.valid = true;
    d.backend = QString::fromLatin1(rhi->backendName());
    d.name = QString::fromUtf8(di.deviceName);
    d.vendorId = uint32_t(di.vendorId);
    d.deviceId = uint32_t(di.deviceId);
    // Windows' Basic Render Driver (no GPU driver installed) renders with WARP but is not reported as
    // a CPU device; it is recognized by its IDs, as in GpuInfo
    d.software = di.deviceType == QRhiDriverInfo::CpuDevice || (d.vendorId == 0x1414 && d.deviceId == 0x8c);
    d.textureSizeMax = rhi->resourceLimit(QRhi::TextureSizeMax);
    for (int c : rhi->supportedSampleCounts()) d.maxSampleCount = std::max(d.maxSampleCount, c);
    d.timestamps = rhi->isFeatureSupported(QRhi::Timestamps);
    reportRenderDevice(d);
}

int Renderer::supportedSamples(int wanted) const {
    int best = 1;
    for (int c : m_rhi->supportedSampleCounts()) if (c <= wanted && c > best) best = c;
    return best;
}

void Renderer::setFixedProfile(const RenderProfile& p) {
    m_fixedProfile = p;
    m_profileGen = -2;   // force applyProfile() to pick it up
}

void Renderer::applyProfile() {
    const int gen = m_fixedProfile ? -3 : activeRenderProfileGeneration();
    if (gen == m_profileGen) return;
    m_profileGen = gen;
    m_profile = m_fixedProfile ? *m_fixedProfile : activeRenderProfile();
    const int msaa = m_rhi ? supportedSamples(m_profile.msaa) : 1;
    if (msaa != m_msaa || (m_view && m_view->shadowSize != m_profile.shadowMapSize) || (m_capture && m_capture->shadowSize != m_profile.shadowMapSize)) {
        m_msaa = msaa;
        m_view.reset();       // recreated (with pipelines) at the new sample count / shadow size
        m_viewAlt.reset();
        m_capture.reset();
        m_captureDone = 0;    // a capture in progress restarts on the new targets
    }
}

QString Renderer::backendName() const { return m_rhi ? QString::fromLatin1(m_rhi->backendName()) : QString(); }

void Renderer::createStatic(QRhiResourceUpdateBatch* u) {
    auto own = [&](auto* r) { m_owned.emplace_back(r); return r; };
    m_frameStride = int(m_rhi->ubufAligned(sizeof(FrameUbo)));
    m_drawStride = int(m_rhi->ubufAligned(sizeof(DrawUbo)));
    m_frameSlots = kFrameSlots;
    m_drawSlots = kDrawSlots;
    m_frameUbo = own(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, quint32(m_frameStride * m_frameSlots)));
    m_frameUbo->create();
    m_drawUbo = own(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, quint32(m_drawStride * m_drawSlots)));
    m_drawUbo->create();
    static const float quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
    m_quadVb = own(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(quad)));
    m_quadVb->create();
    u->uploadStaticBuffer(m_quadVb, quad);
    static const float lineCorners[] = {0, -1, 1, -1, 0, 1, 1, 1};
    m_lineVb = own(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(lineCorners)));
    m_lineVb->create();
    u->uploadStaticBuffer(m_lineVb, lineCorners);
    const int S = 20;
    std::vector<float> ring;
    std::vector<quint16> idx;
    for (int i = 0; i <= S; ++i) {
        float a = float(2 * kPi * i / S);
        ring.insert(ring.end(), {std::cos(a), std::sin(a), 0.f, std::cos(a), std::sin(a), 1.f});
    }
    for (int i = 0; i < S; ++i) {
        quint16 a0 = quint16(2 * i), a1 = quint16(2 * i + 1), b0 = quint16(2 * i + 2), b1 = quint16(2 * i + 3);
        idx.insert(idx.end(), {a0, b0, a1, a1, b0, b1});
    }
    m_tubeIndexCount = quint32(idx.size());
    m_tubeVb = own(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, quint32(ring.size() * 4)));
    m_tubeVb->create();
    u->uploadStaticBuffer(m_tubeVb, ring.data());
    m_tubeIb = own(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, quint32(idx.size() * 2)));
    m_tubeIb->create();
    u->uploadStaticBuffer(m_tubeIb, idx.data());
    static const float cube[] = {-1, -1, -1, 1, -1, -1, 1, 1, -1, -1, -1, -1, 1, 1, -1, -1, 1, -1,   // -z
                                 -1, -1, 1, 1, 1, 1, 1, -1, 1, -1, -1, 1, -1, 1, 1, 1, 1, 1,       // +z
                                 -1, -1, -1, -1, 1, 1, -1, -1, 1, -1, -1, -1, -1, 1, -1, -1, 1, 1, // -x
                                 1, -1, -1, 1, -1, 1, 1, 1, 1, 1, -1, -1, 1, 1, 1, 1, 1, -1,       // +x
                                 -1, -1, -1, -1, -1, 1, 1, -1, 1, -1, -1, -1, 1, -1, 1, 1, -1, -1, // -y
                                 -1, 1, -1, 1, 1, 1, -1, 1, 1, -1, 1, -1, 1, 1, -1, 1, 1, 1};      // +y
    m_cubeVb = own(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(cube)));
    m_cubeVb->create();
    u->uploadStaticBuffer(m_cubeVb, cube);
    m_linear = own(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
    m_linear->create();
    m_nearest = own(m_rhi->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest, QRhiSampler::None, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
    m_nearest->create();
    m_linear3d = own(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge,
                                       QRhiSampler::ClampToEdge));
    m_linear3d->create();
    m_dummy3d = own(m_rhi->newTexture(QRhiTexture::RGBA8, 1, 1, 1, 1, QRhiTexture::ThreeDimensional));
    m_dummy3d->create();
    static const quint8 zero[4] = {0, 0, 0, 0};
    u->uploadTexture(m_dummy3d, QRhiTextureUploadEntry(0, 0, QRhiTextureSubresourceUploadDescription(zero, 4)));
    m_white = own(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1)));
    m_white->create();
    m_staticReady = true;
}

std::unique_ptr<Renderer::Targets> Renderer::createTargets(QSize size, bool offscreen, int msaa) {
    auto t = std::make_unique<Targets>();
    t->size = size;
    t->offscreen = offscreen;
    t->msaa = msaa;
    t->shadowSize = m_profile.shadowMapSize;
    QRhi* r = m_rhi;
    // shadow map
    t->shadowTex.reset(r->newTexture(r->isTextureFormatSupported(QRhiTexture::R32F) ? QRhiTexture::R32F : QRhiTexture::R16F, QSize(t->shadowSize, t->shadowSize), 1,
                                     QRhiTexture::RenderTarget));
    t->shadowTex->create();
    t->shadowDepth.reset(r->newRenderBuffer(QRhiRenderBuffer::DepthStencil, QSize(t->shadowSize, t->shadowSize)));
    t->shadowDepth->create();
    {
        QRhiTextureRenderTargetDescription d{QRhiColorAttachment(t->shadowTex.get())};
        d.setDepthStencilBuffer(t->shadowDepth.get());
        t->shadowRt.reset(r->newTextureRenderTarget(d));
        t->shadowRp.reset(t->shadowRt->newCompatibleRenderPassDescriptor());
        t->shadowRt->setRenderPassDescriptor(t->shadowRp.get());
        t->shadowRt->create();
    }
    // prepass
    t->normalDepth.reset(r->newTexture(m_hdrFormat == QRhiTexture::RGBA16F && r->isTextureFormatSupported(QRhiTexture::RGBA32F) ? QRhiTexture::RGBA32F : m_hdrFormat,
                                       size, 1, QRhiTexture::RenderTarget));
    t->normalDepth->create();
    t->mask.reset(r->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget));
    t->mask->create();
    t->preDepth.reset(r->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size));
    t->preDepth->create();
    {
        QRhiTextureRenderTargetDescription d;
        d.setColorAttachments({QRhiColorAttachment(t->normalDepth.get()), QRhiColorAttachment(t->mask.get())});
        d.setDepthStencilBuffer(t->preDepth.get());
        t->preRt.reset(r->newTextureRenderTarget(d));
        t->preRp.reset(t->preRt->newCompatibleRenderPassDescriptor());
        t->preRt->setRenderPassDescriptor(t->preRp.get());
        t->preRt->create();
    }
    // ambient occlusion
    t->aoRaw.reset(r->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget));
    t->aoRaw->create();
    t->aoBlur.reset(r->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget));
    t->aoBlur->create();
    t->aoRawRt.reset(r->newTextureRenderTarget({QRhiColorAttachment(t->aoRaw.get())}));
    t->aoRp.reset(t->aoRawRt->newCompatibleRenderPassDescriptor());
    t->aoRawRt->setRenderPassDescriptor(t->aoRp.get());
    t->aoRawRt->create();
    t->aoBlurRt.reset(r->newTextureRenderTarget({QRhiColorAttachment(t->aoBlur.get())}));
    t->aoBlurRt->setRenderPassDescriptor(t->aoRp.get());
    t->aoBlurRt->create();
    // main (MSAA) pass resolving into an HDR texture
    t->colorResolved.reset(r->newTexture(m_hdrFormat, size, 1, QRhiTexture::RenderTarget));
    t->colorResolved->create();
    t->depthMs.reset(r->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, msaa));
    t->depthMs->create();
    {
        QRhiTextureRenderTargetDescription d;
        if (msaa > 1) {
            t->colorMs.reset(r->newTexture(m_hdrFormat, size, msaa, QRhiTexture::RenderTarget));
            t->colorMs->create();
            QRhiColorAttachment ca(t->colorMs.get());
            ca.setResolveTexture(t->colorResolved.get());
            d.setColorAttachments({ca});
        } else {
            d.setColorAttachments({QRhiColorAttachment(t->colorResolved.get())});
        }
        d.setDepthStencilBuffer(t->depthMs.get());
        t->mainRt.reset(r->newTextureRenderTarget(d));
        t->mainRp.reset(t->mainRt->newCompatibleRenderPassDescriptor());
        t->mainRt->setRenderPassDescriptor(t->mainRp.get());
        t->mainRt->create();
    }
    // accumulation ping-pong
    for (int i = 0; i < 2; ++i) {
        t->accum[i].reset(r->newTexture(m_hdrFormat, size, 1, QRhiTexture::RenderTarget));
        t->accum[i]->create();
        t->accumRt[i].reset(r->newTextureRenderTarget({QRhiColorAttachment(t->accum[i].get())}));
        if (!t->accumRp) t->accumRp.reset(t->accumRt[i]->newCompatibleRenderPassDescriptor());
        t->accumRt[i]->setRenderPassDescriptor(t->accumRp.get());
        t->accumRt[i]->create();
    }
    if (offscreen) {
        t->finalTex.reset(r->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        t->finalTex->create();
        t->finalRt.reset(r->newTextureRenderTarget({QRhiColorAttachment(t->finalTex.get())}));
        t->finalRp.reset(t->finalRt->newCompatibleRenderPassDescriptor());
        t->finalRt->setRenderPassDescriptor(t->finalRp.get());
        t->finalRt->create();
    }
    // shader resource bindings
    const auto VF = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    const auto F = QRhiShaderResourceBinding::FragmentStage;
    auto frameB = QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, VF, m_frameUbo, sizeof(FrameUbo));
    auto drawB = QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(5, VF, m_drawUbo, sizeof(DrawUbo));
    t->srbBasic.reset(r->newShaderResourceBindings());
    t->srbBasic->setBindings({frameB, drawB});
    t->srbBasic->create();
    t->srbMain.reset(r->newShaderResourceBindings());
    t->boundVolume = m_dummy3d;
    t->srbMain->setBindings({frameB, QRhiShaderResourceBinding::sampledTexture(1, F, t->shadowTex.get(), m_nearest),
                             QRhiShaderResourceBinding::sampledTexture(2, F, t->aoBlur.get(), m_linear),
                             QRhiShaderResourceBinding::sampledTexture(3, F, t->normalDepth.get(), m_nearest),
                             QRhiShaderResourceBinding::sampledTexture(4, F, m_dummy3d, m_linear3d), drawB});
    t->srbMain->create();
    t->srbSsao.reset(r->newShaderResourceBindings());
    t->srbSsao->setBindings({frameB, QRhiShaderResourceBinding::sampledTexture(3, F, t->normalDepth.get(), m_nearest)});
    t->srbSsao->create();
    t->srbBlur.reset(r->newShaderResourceBindings());
    t->srbBlur->setBindings({frameB, QRhiShaderResourceBinding::sampledTexture(2, F, t->aoRaw.get(), m_nearest),
                             QRhiShaderResourceBinding::sampledTexture(3, F, t->normalDepth.get(), m_nearest)});
    t->srbBlur->create();
    for (int i = 0; i < 2; ++i) {
        // accumulate into accum[1-i] reading accum[i]
        t->srbAccum[i].reset(r->newShaderResourceBindings());
        t->srbAccum[i]->setBindings({frameB, QRhiShaderResourceBinding::sampledTexture(1, F, t->colorResolved.get(), m_nearest),
                                     QRhiShaderResourceBinding::sampledTexture(2, F, t->accum[i].get(), m_nearest)});
        t->srbAccum[i]->create();
        t->srbPost[i].reset(r->newShaderResourceBindings());
        t->srbPost[i]->setBindings({frameB, QRhiShaderResourceBinding::sampledTexture(1, F, t->accum[i].get(), m_nearest),
                                    QRhiShaderResourceBinding::sampledTexture(2, F, t->mask.get(), m_nearest)});
        t->srbPost[i]->create();
    }
    return t;
}

QRhiGraphicsPipeline* Renderer::makePipeline(const QString& vs, const QString& fs, QRhiRenderPassDescriptor* rp, QRhiShaderResourceBindings* layout,
                                             const QRhiVertexInputLayout& il, std::function<void(QRhiGraphicsPipeline*)> cfg, int samples) {
    QRhiGraphicsPipeline* p = m_rhi->newGraphicsPipeline();
    p->setShaderStages({{QRhiShaderStage::Vertex, loadShader(vs)}, {QRhiShaderStage::Fragment, loadShader(fs)}});
    p->setVertexInputLayout(il);
    p->setShaderResourceBindings(layout);
    p->setRenderPassDescriptor(rp);
    p->setSampleCount(samples);
    if (cfg) cfg(p);
    if (p->create()) {
        m_failedPipelines.erase(p);
    } else {
        m_failedPipelines.insert(p);
        qWarning("FORMA: pipeline %s/%s failed; its draws are skipped", qPrintable(vs), qPrintable(fs));
    }
    return p;
}

void Renderer::ensurePipelines(Targets& t, QRhiRenderPassDescriptor* finalRp) {
    if (t.pipelinesFor == finalRp && t.pSphere) return;
    const QRhiRenderPassDescriptor* const previousFinal = t.pipelinesFor;
    t.pipelinesFor = finalRp;
    if (t.pSphere && t.pPost && previousFinal && finalRp->isCompatible(t.pPost->renderPassDescriptor())) {
        // The item recreated its colour buffer (resize / dynamic resolution) with a compatible
        // render pass: only the final pipeline refers to it, so keep the others.
        t.pPost->setRenderPassDescriptor(finalRp);
        if (t.pPost->create()) m_failedPipelines.erase(t.pPost.get());
        else m_failedPipelines.insert(t.pPost.get());
        return;
    }
    t.srbCopies.clear();
    using A = QRhiVertexInputAttribute;
    using B = QRhiVertexInputBinding;
    QRhiVertexInputLayout sphereIl, tubeIl, lineIl, pointIl, meshIl, quadIl, cubeIl, noneIl;
    sphereIl.setBindings({B(8), B(32, B::PerInstance)});
    sphereIl.setAttributes({A(0, 0, A::Float2, 0), A(1, 1, A::Float4, 0), A(1, 2, A::UNormByte4, 16), A(1, 3, A::UInt, 20), A(1, 4, A::UInt, 24)});
    tubeIl.setBindings({B(12), B(48, B::PerInstance)});
    tubeIl.setAttributes({A(0, 0, A::Float3, 0), A(1, 1, A::Float4, 0), A(1, 2, A::Float3, 16), A(1, 3, A::UInt, 28), A(1, 4, A::UNormByte4, 32),
                          A(1, 5, A::UNormByte4, 36), A(1, 6, A::UInt, 40)});
    lineIl.setBindings({B(8), B(48, B::PerInstance)});
    lineIl.setAttributes({A(0, 0, A::Float2, 0), A(1, 1, A::Float4, 0), A(1, 2, A::Float4, 16), A(1, 3, A::UNormByte4, 32), A(1, 4, A::Float, 36)});
    pointIl.setBindings({B(8), B(32, B::PerInstance)});
    pointIl.setAttributes({A(0, 0, A::Float2, 0), A(1, 1, A::Float4, 0), A(1, 2, A::UNormByte4, 16)});
    meshIl.setBindings({B(24)});
    meshIl.setAttributes({A(0, 0, A::Float3, 0), A(0, 1, A::Float3, 12)});
    quadIl.setBindings({B(8)});
    quadIl.setAttributes({A(0, 0, A::Float2, 0)});
    cubeIl.setBindings({B(12)});
    cubeIl.setAttributes({A(0, 0, A::Float3, 0)});

    auto strip = [](QRhiGraphicsPipeline* p) { p->setTopology(QRhiGraphicsPipeline::TriangleStrip); };
    auto opaque = [](QRhiGraphicsPipeline* p) { p->setDepthTest(true); p->setDepthWrite(true); p->setDepthOp(QRhiGraphicsPipeline::Less); };
    QRhiGraphicsPipeline::TargetBlend premul;
    premul.enable = true;
    premul.srcColor = QRhiGraphicsPipeline::One;
    premul.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    premul.srcAlpha = QRhiGraphicsPipeline::One;
    premul.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    QRhiGraphicsPipeline::TargetBlend additive = premul;
    additive.dstColor = QRhiGraphicsPipeline::One;
    additive.dstAlpha = QRhiGraphicsPipeline::One;
    auto blendNoWrite = [premul](QRhiGraphicsPipeline* p) {
        p->setTargetBlends({premul});
        p->setDepthTest(true);
        p->setDepthWrite(false);
        p->setDepthOp(QRhiGraphicsPipeline::LessOrEqual);
    };
    // MRT prepass: two colour targets
    auto mrt = [](QRhiGraphicsPipeline* p) { p->setTargetBlends({QRhiGraphicsPipeline::TargetBlend(), QRhiGraphicsPipeline::TargetBlend()}); };

    QRhiShaderResourceBindings* basic = t.srbBasic.get();
    QRhiShaderResourceBindings* main = t.srbMain.get();
    t.pSphereShadow.reset(makePipeline("sphere.vert", "sphere_shadow.frag", t.shadowRp.get(), basic, sphereIl, [&](auto* p) { strip(p); opaque(p); }, 1));
    t.pTubeShadow.reset(makePipeline("tube.vert", "tube_shadow.frag", t.shadowRp.get(), basic, tubeIl, [&](auto* p) { opaque(p); p->setCullMode(QRhiGraphicsPipeline::Back); }, 1));
    t.pMeshShadow.reset(makePipeline("mesh.vert", "mesh_shadow.frag", t.shadowRp.get(), basic, meshIl, opaque, 1));
    t.pSpherePre.reset(makePipeline("sphere.vert", "sphere_pre.frag", t.preRp.get(), basic, sphereIl, [&](auto* p) { strip(p); opaque(p); mrt(p); }, 1));
    t.pTubePre.reset(makePipeline("tube.vert", "tube_pre.frag", t.preRp.get(), basic, tubeIl, [&](auto* p) { opaque(p); mrt(p); p->setCullMode(QRhiGraphicsPipeline::Back); }, 1));
    t.pMeshPre.reset(makePipeline("mesh.vert", "mesh_pre.frag", t.preRp.get(), basic, meshIl, [&](auto* p) { opaque(p); mrt(p); }, 1));
    t.pSsao.reset(makePipeline("quad.vert", "ssao.frag", t.aoRp.get(), t.srbSsao.get(), noneIl, nullptr, 1));
    t.pBlur.reset(makePipeline("quad.vert", "blur.frag", t.aoRp.get(), t.srbBlur.get(), noneIl, nullptr, 1));
    const int S = t.msaa;
    t.pBg.reset(makePipeline("quad.vert", "background.frag", t.mainRp.get(), main, noneIl, nullptr, S));
    t.pGround.reset(makePipeline("ground.vert", "ground.frag", t.mainRp.get(), main, quadIl, [&](auto* p) { strip(p); blendNoWrite(p); }, S));
    t.pSphere.reset(makePipeline("sphere.vert", "sphere_main.frag", t.mainRp.get(), main, sphereIl, [&](auto* p) { strip(p); opaque(p); }, S));
    t.pTube.reset(makePipeline("tube.vert", "tube_main.frag", t.mainRp.get(), main, tubeIl, [&](auto* p) { opaque(p); p->setCullMode(QRhiGraphicsPipeline::Back); }, S));
    t.pMesh.reset(makePipeline("mesh.vert", "mesh_main.frag", t.mainRp.get(), main, meshIl, opaque, S));
    t.pMeshT.reset(makePipeline("mesh.vert", "mesh_main.frag", t.mainRp.get(), main, meshIl, blendNoWrite, S));
    t.pSphereGhost.reset(makePipeline("sphere.vert", "sphere_main.frag", t.mainRp.get(), main, sphereIl,
                                      [&](auto* p) { strip(p); blendNoWrite(p); p->setDepthOp(QRhiGraphicsPipeline::Less); }, S));
    t.pTubeGhost.reset(makePipeline("tube.vert", "tube_main.frag", t.mainRp.get(), main, tubeIl,
                                    [&](auto* p) { blendNoWrite(p); p->setDepthOp(QRhiGraphicsPipeline::Less); p->setCullMode(QRhiGraphicsPipeline::Back); }, S));
    t.pLineDepth.reset(makePipeline("line.vert", "line.frag", t.mainRp.get(), main, lineIl, [&](auto* p) { strip(p); blendNoWrite(p); }, S));
    t.pLineHidden.reset(makePipeline("line.vert", "line.frag", t.mainRp.get(), main, lineIl, [&](auto* p) { strip(p); p->setTargetBlends({premul}); }, S));
    t.pPoints.reset(makePipeline("point.vert", "point.frag", t.mainRp.get(), main, pointIl, [&](auto* p) {
        strip(p);
        p->setTargetBlends({additive});
        p->setDepthTest(true);
        p->setDepthWrite(false);
    }, S));
    t.pVolume.reset(makePipeline("volume.vert", "volume.frag", t.mainRp.get(), main, cubeIl, [&](auto* p) {
        p->setTargetBlends({premul});
        p->setCullMode(QRhiGraphicsPipeline::Front);
    }, S));
    t.pAccum.reset(makePipeline("quad.vert", "accum.frag", t.accumRp.get(), t.srbAccum[0].get(), noneIl, nullptr, 1));
    t.pPost.reset(makePipeline("quad.vert", "post.frag", finalRp, t.srbPost[0].get(), noneIl, nullptr, 1));
}

Renderer::GpuScene* Renderer::gpuScene(const SnapshotPtr& snap, QRhiResourceUpdateBatch* u) {
    auto it = m_scenes.find(snap->stamp);
    if (it != m_scenes.end()) return it->second.get();
    // keep at most a few scenes alive
    for (auto i = m_scenes.begin(); i != m_scenes.end();) i = (i->second->snap.expired() || m_scenes.size() > 3) ? m_scenes.erase(i) : std::next(i);
    auto g = std::make_unique<GpuScene>();
    g->stamp = snap->stamp;
    g->snap = snap;
    auto upload = [&](std::unique_ptr<QRhiBuffer>& buf, const void* data, size_t bytes) {
        if (!bytes) return;
        buf.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, quint32(bytes)));
        buf->create();
        u->uploadStaticBuffer(buf.get(), data);
    };
    const SceneSnapshot& S = *snap;
    upload(g->spheres, S.spheres.data(), S.spheres.size() * sizeof(SphereInstance));
    g->nSpheres = quint32(S.spheres.size());
    upload(g->tubes, S.tubes.data(), S.tubes.size() * sizeof(TubeInstance));
    g->nTubes = quint32(S.tubes.size());
    upload(g->ghostSpheres, S.ghostSpheres.data(), S.ghostSpheres.size() * sizeof(SphereInstance));
    g->nGhostSpheres = quint32(S.ghostSpheres.size());
    upload(g->ghostTubes, S.ghostTubes.data(), S.ghostTubes.size() * sizeof(TubeInstance));
    g->nGhostTubes = quint32(S.ghostTubes.size());
    std::vector<LineInstance> lines;
    lines.reserve(S.lines.size());
    for (const LineInstance& l : S.lines) if (!(l.flags & kLineHiddenPass)) lines.push_back(l);
    g->nLinesDepth = quint32(lines.size());
    for (const LineInstance& l : S.lines) if (l.flags & kLineHiddenPass) lines.push_back(l);
    g->nLinesHidden = quint32(lines.size()) - g->nLinesDepth;
    upload(g->lines, lines.data(), lines.size() * sizeof(LineInstance));
    upload(g->points, S.points.data(), S.points.size() * sizeof(PointInstance));
    g->nPoints = quint32(S.points.size());
    GpuScene* raw = g.get();
    m_scenes[snap->stamp] = std::move(g);
    return raw;
}

Renderer::GpuMesh* Renderer::gpuMesh(const std::shared_ptr<const Mesh>& m, QRhiResourceUpdateBatch* u) {
    for (auto it = m_meshes.begin(); it != m_meshes.end();) it = it->second.src.expired() ? m_meshes.erase(it) : std::next(it);
    auto it = m_meshes.find(m.get());
    if (it != m_meshes.end() && it->second.src.lock() == m) return &it->second;
    if (m->empty()) return nullptr;
    GpuMesh g;
    g.src = m;
    size_t nv = m->positions.size() / 3;
    std::vector<float> v(nv * 6);
    for (size_t i = 0; i < nv; ++i) {
        for (int c = 0; c < 3; ++c) {
            v[i * 6 + c] = m->positions[i * 3 + c];
            v[i * 6 + 3 + c] = i * 3 + c < m->normals.size() ? m->normals[i * 3 + c] : 0.f;
        }
    }
    g.vbuf.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, quint32(v.size() * 4)));
    g.vbuf->create();
    u->uploadStaticBuffer(g.vbuf.get(), v.data());
    g.ibuf.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, quint32(m->indices.size() * 4)));
    g.ibuf->create();
    u->uploadStaticBuffer(g.ibuf.get(), m->indices.data());
    g.count = quint32(m->indices.size());
    auto& slot = m_meshes[m.get()];
    slot = std::move(g);
    return &slot;
}

QRhiTexture* Renderer::volumeTexture(const std::shared_ptr<const OrbitalVolume>& v, QRhiResourceUpdateBatch* u) {
    if (!v) return m_dummy3d;
    for (VolumeEntry& e : m_volumes)
        if (e.key == v.get() && e.tex && e.src.lock() == v) {
            e.lastUse = ++m_volumeUses;
            return e.tex.get();
        }
    // replace a free or expired entry, else the least recently used one
    VolumeEntry* slot = &m_volumes[0];
    for (VolumeEntry& e : m_volumes) {
        if (!e.tex || e.src.expired()) { slot = &e; break; }
        if (e.lastUse < slot->lastUse) slot = &e;
    }
    if (slot->tex) {
        releaseLater(slot->tex);
        // SRBs referencing the evicted texture must be rebuilt (a new texture may reuse its address)
        for (Targets* t : {m_view.get(), m_viewAlt.get(), m_capture.get()}) if (t) t->boundVolume = nullptr;
    }
    const int n = v->grid.n;
    std::unique_ptr<QRhiTexture> tex(m_rhi->newTexture(m_volFormat, n, n, n, 1, QRhiTexture::ThreeDimensional));
    tex->create();
    QList<QRhiTextureUploadEntry> entries;
    const size_t slice = size_t(n) * n;
    std::vector<QByteArray> keep;
    for (int z = 0; z < n; ++z) {
        QByteArray bytes;
        if (m_volFormat == QRhiTexture::R16F) {
            bytes.resize(qsizetype(slice * 2));
            auto* dst = reinterpret_cast<qfloat16*>(bytes.data());
            for (size_t i = 0; i < slice; ++i) dst[i] = qfloat16(v->normalized[z * slice + i]);
        } else {
            bytes = QByteArray(reinterpret_cast<const char*>(v->normalized.data() + z * slice), qsizetype(slice * 4));
        }
        entries.append(QRhiTextureUploadEntry(z, 0, QRhiTextureSubresourceUploadDescription(bytes)));
    }
    QRhiTextureUploadDescription desc;
    desc.setEntries(entries.begin(), entries.end());
    u->uploadTexture(tex.get(), desc);
    slot->key = v.get();
    slot->src = v;
    slot->tex = std::move(tex);
    slot->lastUse = ++m_volumeUses;
    return slot->tex.get();
}

void Renderer::renderFrame(QRhiCommandBuffer* cb, QRhiRenderTarget* target, const FrameParams& fp) {
    if (!fp.snap || fp.pixelSize.isEmpty()) return;
    QRhiResourceUpdateBatch* u = m_rhi->nextResourceUpdateBatch();
    if (!m_staticReady) createStatic(u);
    applyProfile();
    if (!m_view || m_view->size != fp.pixelSize) {
        // keep the previous size around: dynamic resolution alternates between two sizes
        if (m_viewAlt && m_viewAlt->size == fp.pixelSize) std::swap(m_view, m_viewAlt);
        else {
            m_viewAlt = std::move(m_view);
            m_view = createTargets(fp.pixelSize, false, m_msaa);
        }
    }
    ensurePipelines(*m_view, target->renderPassDescriptor());
    runFrame(cb, *m_view, target, target->renderPassDescriptor(), fp, 1, 0, u, false);
}

int Renderer::maxCaptureSamples() { return kFrameSlots - 4; }

bool Renderer::renderCapture(QRhiCommandBuffer* cb, const CaptureRequest& req, std::function<void(int, QImage)> done, int maxSamples) {
    if (!req.snap || req.size.isEmpty()) return true;
    QRhiResourceUpdateBatch* u = m_rhi->nextResourceUpdateBatch();
    if (!m_staticReady) createStatic(u);
    applyProfile();
    // large captures drop MSAA to fit the memory budget; the accumulated jittered frames still anti-alias
    const int capMsaa = supportedSamples(captureSampleCount(m_msaa, qint64(req.size.width()) * req.size.height(), m_profile.videoMemory));
    if (!m_capture || m_capture->size != req.size || m_capture->msaa != capMsaa) {
        m_capture.reset();
        if (qint64(req.size.width()) * req.size.height() > qint64(m_view ? m_view->size.width() * m_view->size.height() : 0)) m_viewAlt.reset();
        m_capture = createTargets(req.size, true, capMsaa);
        m_captureDone = 0;
    }
    if (m_captureId != req.id) m_captureDone = 0;
    m_captureId = req.id;
    ensurePipelines(*m_capture, m_capture->finalRp.get());
    FrameParams fp;
    fp.snap = req.snap;
    fp.camera = req.camera;
    fp.pixelSize = req.size;
    fp.dpr = req.dpr;
    fp.transparentBackground = req.transparent;
    fp.quality = std::clamp(req.quality, 0, 2);
    const int total = std::clamp(req.samples, 1, maxCaptureSamples());
    const int iters = std::clamp(std::min(maxSamples, total - m_captureDone), 1, kFrameSlots - 4);
    fp.firstSample = m_captureDone;
    fp.resolve = m_captureDone + iters >= total;
    runFrame(cb, *m_capture, m_capture->finalRt.get(), m_capture->finalRp.get(), fp, iters, 2, u, true);
    if (!fp.resolve) {
        m_captureDone += iters;
        return false;
    }
    m_captureDone = 0;
    auto rb = std::make_unique<QRhiReadbackResult>();
    QRhiReadbackResult* raw = rb.get();
    const bool flip = m_rhi->isYUpInFramebuffer();
    const bool transparent = req.transparent;
    const int id = req.id;
    const QSize expected = req.size;
    ++m_pendingReadbacks;
    raw->completed = [this, raw, done, flip, transparent, id, expected]() {
        --m_pendingReadbacks;
        // a failed readback (lost device, failed mapping) leaves the data empty: report a null image
        const QSize px = raw->pixelSize;
        if (px != expected || raw->data.size() < qsizetype(px.width()) * px.height() * 4) {
            qWarning("FORMA: the GPU did not return the %dx%d capture", expected.width(), expected.height());
            done(id, QImage());
            return;
        }
        QImage img(reinterpret_cast<const uchar*>(raw->data.constData()), px.width(), px.height(),
                   transparent ? QImage::Format_RGBA8888_Premultiplied : QImage::Format_RGBA8888);
        QImage copy = flip ? img.flipped(Qt::Vertical) : img.copy();
        done(id, copy);
    };
    QRhiResourceUpdateBatch* rbBatch = m_rhi->nextResourceUpdateBatch();
    rbBatch->readBackTexture(QRhiReadbackDescription(m_capture->finalTex.get()), raw);
    cb->resourceUpdate(rbBatch);
    // keep the readback structs alive until completion
    m_readbacks.push_back(std::move(rb));
    if (m_readbacks.size() > 8) m_readbacks.erase(m_readbacks.begin());
    return true;
}

void Renderer::runFrame(QRhiCommandBuffer* cb, Targets& t, QRhiRenderTarget* finalTarget, QRhiRenderPassDescriptor* finalRp, const FrameParams& fp,
                        int iterations, int slotBase, QRhiResourceUpdateBatch* u, bool offscreen) {
    Q_UNUSED(finalRp);
    const SceneSnapshot& S = *fp.snap;
    GpuScene* g = gpuScene(fp.snap, u);
    QRhiTexture* vtex = volumeTexture(S.volume ? S.volume->volume : nullptr, u);
    if (t.boundVolume != vtex) {
        const auto VF = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
        const auto F = QRhiShaderResourceBinding::FragmentStage;
        t.srbMain->setBindings({QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, VF, m_frameUbo, sizeof(FrameUbo)),
                                QRhiShaderResourceBinding::sampledTexture(1, F, t.shadowTex.get(), m_nearest),
                                QRhiShaderResourceBinding::sampledTexture(2, F, t.aoBlur.get(), m_linear),
                                QRhiShaderResourceBinding::sampledTexture(3, F, t.normalDepth.get(), m_nearest),
                                QRhiShaderResourceBinding::sampledTexture(4, F, vtex, m_linear3d),
                                QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(5, VF, m_drawUbo, sizeof(DrawUbo))});
        t.srbMain->create();
        for (auto& c : t.srbCopies) {
            if (c.shared != t.srbMain.get()) continue;
            c.srb->setBindings(t.srbMain->cbeginBindings(), t.srbMain->cendBindings());
            c.srb->create();
        }
        t.boundVolume = vtex;
    }
    const QSize size = t.size;
    const double aspect = double(size.width()) / std::max(1, size.height());
    const double R = S.sceneRadius;
    const Vec3 O = S.origin;
    const Camera& cam = fp.camera;
    const LightRig rig = lightRig(cam, R * 1.15 + std::abs(S.groundZ - O.z) * 0.3);
    const QMatrix4x4 corr = m_rhi->clipSpaceCorrMatrix();

    auto fillCommon = [&](FrameUbo& f) {
        f.viewport[0] = float(size.width()); f.viewport[1] = float(size.height());
        f.viewport[2] = 1.0f / size.width(); f.viewport[3] = 1.0f / size.height();
        f.lightDir[0] = float(rig.dir.x); f.lightDir[1] = float(rig.dir.y); f.lightDir[2] = float(rig.dir.z);
        f.lightDir[3] = float(S.render.lightIntensity);
        const Vec3 cn = S.clipNormal;
        const double cd = S.clipD - dot(S.clipNormal, O);
        f.clipPlane[0] = float(cn.x); f.clipPlane[1] = float(cn.y); f.clipPlane[2] = float(cn.z); f.clipPlane[3] = float(cd);
        const Vec3 hn = S.highlightNormal;
        f.hlPlane[0] = float(hn.x); f.hlPlane[1] = float(hn.y); f.hlPlane[2] = float(hn.z);
        f.hlPlane[3] = float(S.highlightD - dot(hn, O));
        lin(S.highlightColor, f.hlColor, float(S.highlightTol));
        const int preset = S.render.background == BackgroundPreset::Silver ? 1 : S.render.background == BackgroundPreset::Midnight ? 2 : 0;
        f.flags[0] = S.clipEnabled ? 1.f : 0.f;
        f.flags[1] = S.highlightEnabled ? 1.f : 0.f;
        f.flags[2] = m_rhi->isClipDepthZeroToOne() ? 1.f : 0.f;
        f.flags[3] = float(preset);
        static const uint32_t tops[3] = {0x2B2F36, 0xDCDEE2, 0x0E1222}, bottoms[3] = {0x141619, 0xB9BCC2, 0x05070E};
        lin(tops[preset], f.bgTop);
        lin(bottoms[preset], f.bgBottom);
        f.ground[0] = float(S.groundZ - O.z);
        f.ground[1] = S.showGrid ? 1.f : 0.f;
        f.ground[2] = S.shadows ? 1.f : 0.f;
        f.ground[3] = float(R);
        f.params[1] = float(S.render.aoStrength);
        f.params[2] = float(S.render.exposure * (preset == 2 ? 1.1 : 1.0));
        f.params[3] = float(S.render.lightSoftness);
        f.jitter[2] = 1.0f;
        f.jitter[3] = 1.0f / kShadowRef;
        lin(0x9BADFF, f.selColor, 0.18f);
        f.originW[0] = float(O.x); f.originW[1] = float(O.y); f.originW[2] = float(O.z);
        f.originW[3] = float(niceStep(R / 8.0));
        f.flags2[0] = m_rhi->isYUpInNDC() ? 1.f : 0.f;
        f.flags2[1] = m_rhi->isYUpInFramebuffer() ? 1.f : 0.f;
        f.flags2[2] = fp.transparentBackground ? 1.f : 0.f;
        f.hover[0] = float(fp.hoverAtomPick);
        f.hover[1] = float(fp.hoverBondPick);
        f.hover[2] = float(m_profile.ssaoSamples);
        toFloats(corr * rig.proj * rig.view, f.lightViewProj);
    };

    // ---- slot 0 (+base): light camera for the shadow pass
    {
        FrameUbo f{};
        fillCommon(f);
        toFloats(rig.view, f.view);
        toFloats(corr * rig.proj, f.proj);
        toFloats(rig.view.inverted(), f.invView);
        toFloats((corr * rig.proj).inverted(), f.invProj);
        Vec3 fw = -rig.dir;
        f.camPos[3] = 1.f;
        f.camFwd[0] = float(fw.x); f.camFwd[1] = float(fw.y); f.camFwd[2] = float(fw.z);
        u->updateDynamicBuffer(m_frameUbo, quint32(slotBase * m_frameStride), sizeof(FrameUbo), &f);
    }
    // ---- camera slots (one per accumulation iteration)
    double nearZ, farZ;
    const double dist = length(cam.eye() - O);
    if (cam.orthographic) { nearZ = cam.distance - R * 4.0 - std::abs(S.groundZ - O.z); farZ = cam.distance + R * 8.0; }
    else { nearZ = std::max(dist * 0.002, dist - R * 2.2); nearZ = std::min(nearZ, std::max(0.01, dist * 0.25)); farZ = dist + R * 9.0; }
    const QMatrix4x4 view = fromMat4f(cam.viewMatrix(O));
    const QMatrix4x4 projGl = fromMat4f(cam.projMatrix(aspect, nearZ, farZ, true, false));
    const QMatrix4x4 proj = corr * projGl;
    for (int it = 0; it < iterations; ++it) {
        FrameUbo f{};
        fillCommon(f);
        toFloats(view, f.view);
        toFloats(proj, f.proj);
        toFloats(view.inverted(), f.invView);
        toFloats(proj.inverted(), f.invProj);
        Vec3 e = cam.eye() - O, fw = cam.forward();
        f.camPos[0] = float(e.x); f.camPos[1] = float(e.y); f.camPos[2] = float(e.z); f.camPos[3] = cam.orthographic ? 1.f : 0.f;
        f.camFwd[0] = float(fw.x); f.camFwd[1] = float(fw.y); f.camFwd[2] = float(fw.z); f.camFwd[3] = float(nearZ);
        const int n = offscreen ? fp.firstSample + it : fp.accumFrame;
        f.params[0] = float(n % 4096);
        if (n > 0) {
            f.jitter[0] = (halton(n + 1, 2) - 0.5f) * 2.0f / size.width();
            f.jitter[1] = (halton(n + 1, 3) - 0.5f) * 2.0f / size.height();
        }
        f.flags2[3] = float(n);
        u->updateDynamicBuffer(m_frameUbo, quint32((slotBase + 1 + it) * m_frameStride), sizeof(FrameUbo), &f);
    }
    // ---- per-draw parameters
    std::vector<int> opaqueMeshes, transparentMeshes;
    std::vector<GpuMesh*> gms(S.meshes.size(), nullptr);
    const int drawBase = offscreen ? kDrawSlots / 2 : 0;
    const int maxDraws = kDrawSlots / 2 - 2;
    for (int i = 0; i < int(S.meshes.size()) && i < maxDraws; ++i) {
        const MeshDraw& md = S.meshes[i];
        if (!md.mesh) continue;
        gms[i] = gpuMesh(md.mesh, u);
        if (!gms[i]) continue;
        DrawUbo d{};
        lin(md.color, d.color, float(md.opacity));
        float fl = (md.rim ? 1.f : 0.f) + (md.selected ? 2.f : 0.f) + (md.clip ? 4.f : 0.f) + (md.transparent ? 8.f : 0.f);
        d.material[0] = float(md.roughness); d.material[1] = float(md.metallic); d.material[2] = float(md.emissive); d.material[3] = fl;
        Vec3 tr = md.translate - O;
        d.xform[0] = float(tr.x); d.xform[1] = float(tr.y); d.xform[2] = float(tr.z); d.xform[3] = float(md.scale);
        u->updateDynamicBuffer(m_drawUbo, quint32((drawBase + i) * m_drawStride), sizeof(DrawUbo), &d);
        (md.transparent ? transparentMeshes : opaqueMeshes).push_back(i);
    }
    const int volSlot = drawBase + maxDraws;
    if (S.volume) {
        const VolumeDraw& vd = *S.volume;
        DrawUbo d{};
        Vec3 c = Vec3{0, 0, 0} - O;
        d.xform[0] = float(c.x); d.xform[1] = float(c.y); d.xform[2] = float(c.z); d.xform[3] = 1.f;
        const double h = vd.volume->halfAngstrom;
        const double maxAbs = std::max(1e-12, double(vd.volume->grid.maxAbs));
        d.volA[0] = float(vd.iso / maxAbs);
        d.volA[1] = float(vd.opacity);
        d.volA[2] = float(h);
        d.volA[3] = vd.slice ? 1.f : 0.f;
        lin(vd.positive, d.volPos);
        lin(vd.negative, d.volNeg);
        Vec3 sn = vd.sliceNormal;
        d.slice[0] = float(sn.x); d.slice[1] = float(sn.y); d.slice[2] = float(sn.z); d.slice[3] = float(vd.sliceOffset - dot(sn, O));
        d.volB[0] = float(maxAbs);
        d.volB[1] = float(m_profile.volumeSteps[std::clamp(fp.quality, 0, 2)]);
        d.volB[3] = float(5.5 / h);
        u->updateDynamicBuffer(m_drawUbo, quint32(volSlot * m_drawStride), sizeof(DrawUbo), &d);
    }
    // transparent meshes back to front
    const Vec3 eyeRel = cam.eye() - O;
    std::sort(transparentMeshes.begin(), transparentMeshes.end(), [&](int a, int b) {
        auto key = [&](int i) {
            const Mesh& m = *S.meshes[i].mesh;
            Vec3 c{0, 0, 0};
            size_t n = m.positions.size() / 3, step = std::max<size_t>(1, n / 64), cnt = 0;
            for (size_t k = 0; k < n; k += step, ++cnt) c += Vec3{m.positions[k * 3], m.positions[k * 3 + 1], m.positions[k * 3 + 2]};
            c = c / double(std::max<size_t>(1, cnt)) * S.meshes[i].scale + S.meshes[i].translate - O;
            return length2(c - eyeRel);
        };
        return key(a) > key(b);
    });

    // The viewport is (re)applied after every pipeline bind. For pipelines without UsesScissor,
    // Qt's Vulkan and Direct3D 12 backends set the scissor rectangle to the viewport inside
    // setViewport(), but only while a pipeline is bound; a viewport set right after beginPass()
    // leaves a stale scissor in place. That clipped most of the 2048x2048 shadow map, so bonds
    // (and most atoms) cast no shadows on those backends while D3D11 and OpenGL drew them.
    QRhiViewport passViewport;
    QRhiGraphicsPipeline* curPipeline = nullptr;
    auto usePipeline = [&](QRhiGraphicsPipeline* p) {
        if (!p || m_failedPipelines.count(p)) return false;
        cb->setGraphicsPipeline(p);
        cb->setViewport(passViewport);
        curPipeline = p;
        return true;
    };
    // srbBasic and srbMain are shared by pipelines whose shaders place the same bindings in
    // different native registers (sphere_main.frag has aoTex in t0, ground.frag has shadowMap in
    // t0, background.frag samples nothing). With Qt's Direct3D 11 backend, keeping one srb bound
    // across such a pipeline change while only the dynamic offsets differ leaves the new
    // pipeline's texture slots unbound, so its shadow-map and AO lookups read zero and the
    // atoms render nearly black. Each pipeline therefore binds its own copy of the shared set:
    // a pipeline change is then always an srb change, which every backend rebinds in full.
    auto srbFor = [&](QRhiShaderResourceBindings* shared) -> QRhiShaderResourceBindings* {
        for (const auto& c : t.srbCopies)
            if (c.shared == shared && c.pipeline == curPipeline) return c.srb.get();
        std::unique_ptr<QRhiShaderResourceBindings> copy(m_rhi->newShaderResourceBindings());
        copy->setBindings(shared->cbeginBindings(), shared->cendBindings());
        if (!copy->create()) qWarning("FORMA: could not create a per-pipeline resource binding set");
        t.srbCopies.push_back({shared, curPipeline, std::move(copy)});
        return t.srbCopies.back().srb.get();
    };
    auto bindFrame = [&](QRhiShaderResourceBindings* srb, int slot, int drawSlot = -1) {
        QRhiCommandBuffer::DynamicOffset offs[2] = {{0, quint32((slotBase + slot) * m_frameStride)},
                                                    {5, quint32((drawSlot < 0 ? drawBase : drawSlot) * m_drawStride)}};
        const bool shared = srb == t.srbBasic.get() || srb == t.srbMain.get();
        cb->setShaderResources(shared ? srbFor(srb) : srb, shared ? 2 : 1, offs);
    };
    auto drawSpheres = [&](QRhiGraphicsPipeline* p, QRhiShaderResourceBindings* srb, int slot, QRhiBuffer* buf, quint32 n) {
        if (!n || !buf || !usePipeline(p)) return;
        bindFrame(srb, slot);
        const QRhiCommandBuffer::VertexInput in[2] = {{m_quadVb, 0}, {buf, 0}};
        cb->setVertexInput(0, 2, in);
        cb->draw(4, n);
    };
    auto drawTubes = [&](QRhiGraphicsPipeline* p, QRhiShaderResourceBindings* srb, int slot, QRhiBuffer* buf, quint32 n) {
        if (!n || !buf || !usePipeline(p)) return;
        bindFrame(srb, slot);
        const QRhiCommandBuffer::VertexInput in[2] = {{m_tubeVb, 0}, {buf, 0}};
        cb->setVertexInput(0, 2, in, m_tubeIb, 0, QRhiCommandBuffer::IndexUInt16);
        cb->drawIndexed(m_tubeIndexCount, n);
    };
    auto drawMesh = [&](QRhiGraphicsPipeline* p, QRhiShaderResourceBindings* srb, int slot, int i) {
        GpuMesh* gm = gms[i];
        if (!gm || !usePipeline(p)) return;
        bindFrame(srb, slot, drawBase + i);
        const QRhiCommandBuffer::VertexInput in[1] = {{gm->vbuf.get(), 0}};
        cb->setVertexInput(0, 1, in, gm->ibuf.get(), 0, QRhiCommandBuffer::IndexUInt32);
        cb->drawIndexed(gm->count);
    };
    auto fullscreen = [&](QRhiGraphicsPipeline* p, QRhiShaderResourceBindings* srb, int slot, QSize vp) {
        passViewport = QRhiViewport(0, 0, float(vp.width()), float(vp.height()));
        if (!usePipeline(p)) return;
        bindFrame(srb, slot);
        cb->draw(3);
    };

    // ======================= shadow pass
    cb->beginPass(t.shadowRt.get(), QColor::fromRgbF(1, 1, 1, 1), {1.0f, 0}, u);
    u = nullptr;
    passViewport = QRhiViewport(0, 0, float(t.shadowSize), float(t.shadowSize));
    if (S.shadows) {
        drawSpheres(t.pSphereShadow.get(), t.srbBasic.get(), 0, g->spheres.get(), g->nSpheres);
        drawTubes(t.pTubeShadow.get(), t.srbBasic.get(), 0, g->tubes.get(), g->nTubes);
        for (int i : opaqueMeshes) drawMesh(t.pMeshShadow.get(), t.srbBasic.get(), 0, i);
    }
    cb->endPass();

    for (int it = 0; it < iterations; ++it) {
        const int slot = 1 + it;   // relative: bindFrame adds slotBase
        const QRhiViewport vp(0, 0, float(size.width()), float(size.height()));
        // ======================= prepass
        cb->beginPass(t.preRt.get(), QColor::fromRgbF(0, 0, 0, 0), {1.0f, 0});
        passViewport = vp;
        drawSpheres(t.pSpherePre.get(), t.srbBasic.get(), slot, g->spheres.get(), g->nSpheres);
        drawTubes(t.pTubePre.get(), t.srbBasic.get(), slot, g->tubes.get(), g->nTubes);
        for (int i : opaqueMeshes) drawMesh(t.pMeshPre.get(), t.srbBasic.get(), slot, i);
        cb->endPass();
        // ======================= ambient occlusion
        cb->beginPass(t.aoRawRt.get(), QColor::fromRgbF(1, 1, 1, 1), {1.0f, 0});
        fullscreen(t.pSsao.get(), t.srbSsao.get(), slot, size);
        cb->endPass();
        cb->beginPass(t.aoBlurRt.get(), QColor::fromRgbF(1, 1, 1, 1), {1.0f, 0});
        fullscreen(t.pBlur.get(), t.srbBlur.get(), slot, size);
        cb->endPass();
        // ======================= main pass
        cb->beginPass(t.mainRt.get(), QColor::fromRgbF(0, 0, 0, 0), {1.0f, 0});
        passViewport = vp;
        fullscreen(t.pBg.get(), t.srbMain.get(), slot, size);
        if (S.showGround && usePipeline(t.pGround.get())) {
            bindFrame(t.srbMain.get(), slot);
            const QRhiCommandBuffer::VertexInput in[1] = {{m_quadVb, 0}};
            cb->setVertexInput(0, 1, in);
            cb->draw(4);
        }
        drawSpheres(t.pSphere.get(), t.srbMain.get(), slot, g->spheres.get(), g->nSpheres);
        drawTubes(t.pTube.get(), t.srbMain.get(), slot, g->tubes.get(), g->nTubes);
        for (int i : opaqueMeshes) drawMesh(t.pMesh.get(), t.srbMain.get(), slot, i);
        if (g->nLinesDepth && usePipeline(t.pLineDepth.get())) {
            bindFrame(t.srbMain.get(), slot);
            const QRhiCommandBuffer::VertexInput in[2] = {{m_lineVb, 0}, {g->lines.get(), 0}};
            cb->setVertexInput(0, 2, in);
            cb->draw(4, g->nLinesDepth);
        }
        for (int i : transparentMeshes) drawMesh(t.pMeshT.get(), t.srbMain.get(), slot, i);
        drawSpheres(t.pSphereGhost.get(), t.srbMain.get(), slot, g->ghostSpheres.get(), g->nGhostSpheres);
        drawTubes(t.pTubeGhost.get(), t.srbMain.get(), slot, g->ghostTubes.get(), g->nGhostTubes);
        if (S.volume && usePipeline(t.pVolume.get())) {
            bindFrame(t.srbMain.get(), slot, volSlot);
            const QRhiCommandBuffer::VertexInput in[1] = {{m_cubeVb, 0}};
            cb->setVertexInput(0, 1, in);
            cb->draw(36);
        }
        if (g->nPoints && usePipeline(t.pPoints.get())) {
            bindFrame(t.srbMain.get(), slot);
            const QRhiCommandBuffer::VertexInput in[2] = {{m_quadVb, 0}, {g->points.get(), 0}};
            cb->setVertexInput(0, 2, in);
            cb->draw(4, g->nPoints);
        }
        if (g->nLinesHidden && usePipeline(t.pLineHidden.get())) {
            bindFrame(t.srbMain.get(), slot);
            const QRhiCommandBuffer::VertexInput in[2] = {{m_lineVb, 0}, {g->lines.get(), quint32(g->nLinesDepth * sizeof(LineInstance))}};
            cb->setVertexInput(0, 2, in);
            cb->draw(4, g->nLinesHidden);
        }
        cb->endPass();
        // ======================= temporal accumulation
        const int src = t.accumIndex, dst = 1 - t.accumIndex;
        cb->beginPass(t.accumRt[dst].get(), QColor::fromRgbF(0, 0, 0, 0), {1.0f, 0});
        fullscreen(t.pAccum.get(), t.srbAccum[src].get(), slot, size);
        cb->endPass();
        t.accumIndex = dst;
    }
    // ======================= post
    if (!fp.resolve) return;   // a capture continues in the next frame
    QSize finalSize = finalTarget->pixelSize();
    cb->beginPass(finalTarget, QColor::fromRgbF(0, 0, 0, 0), {1.0f, 0});
    fullscreen(t.pPost.get(), t.srbPost[t.accumIndex].get(), iterations, finalSize);
    cb->endPass();
}

} // namespace forma
