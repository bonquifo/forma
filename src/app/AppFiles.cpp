// Files: open / save / import / export, image export, autosave and crash
// recovery, recent files and persisted preferences.
#include "AppController.h"
#include "core/Elements.h"
#include "io/Formats.h"
#include "io/GlbExport.h"
#include "io/ProjectFile.h"
#include "render/PathTracer.h"
#include "render/ViewportItem.h"
#include "science/ChemRDKit.h"
#include "science/Orbital.h"
#include "science/Samples.h"
#include "science/Volume.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <cmath>
#include <map>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace forma {

QString AppController::fileUrlToPath(const QString& url) const {
    if (url.startsWith(QLatin1String("file:"))) return QUrl(url).toLocalFile();
    return url;
}

QString AppController::suggestedFileName(const QString& extension) const {
    QString base = m_doc->title;
    base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    if (base.isEmpty()) base = QStringLiteral("FORMA");
    QString dir = m_doc->filePath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : QFileInfo(m_doc->filePath).absolutePath();
    return QUrl::fromLocalFile(QDir(dir).filePath(base + QLatin1Char('.') + extension)).toString();
}

static bool writeBytes(const QString& path, const QByteArray& data, QString* err) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { *err = f.errorString(); return false; }
    if (f.write(data) != data.size()) { *err = f.errorString(); f.cancelWriting(); return false; }
    if (!f.commit()) { *err = f.errorString(); return false; }
    return true;
}

// ============================================================================ documents
void AppController::newDocument() {
    auto d = std::make_unique<Document>();
    d->title = tr("Untitled");
    d->sceneKind = QStringLiteral("empty");
    auto axes = std::make_shared<SceneObject>();
    axes->id = d->allocateId();
    axes->kind = ObjectKind::Axes;
    axes->name = tr("Axes");
    axes->data = AxesData{6.0, true};
    d->putObject(axes);
    d->homeCamera.distance = 30;
    m_levels.clear();
    m_levelLabel.clear();
    setDocument(std::move(d));
}

void AppController::openSample(const QString& key) {
    guardPending([this, key] {
        QString err;
        auto d = makeSample(key, &err);
        if (!d) { emit notify(tr("Could not open sample: %1").arg(err), QStringLiteral("error")); return; }
        m_levels.clear();
        m_levelLabel.clear();
        setDocument(std::move(d));
        setStatus(QStringLiteral("Ready"), tr("Opened %1").arg(m_doc->title));
    });
}

bool AppController::openFile(const QString& pathOrUrl) {
    const QString path = fileUrlToPath(pathOrUrl);
    if (path.isEmpty()) return false;
    if (!path.endsWith(QLatin1String(".forma"), Qt::CaseInsensitive)) return importFile(path, false);
    ProjectLoadResult r = loadProjectFile(path);
    if (!r.doc) {
        emit notify(tr("Could not open %1: %2").arg(QFileInfo(path).fileName(), r.error), QStringLiteral("error"));
        return false;
    }
    r.doc->filePath = QFileInfo(path).absoluteFilePath();
    m_levels.clear();
    m_levelLabel.clear();
    setDocument(std::move(r.doc));
    addRecent(path);
    if (r.migratedFrom) r.warnings.prepend(tr("Upgraded from project schema %1; saving writes schema %2.").arg(r.migratedFrom).arg(kProjectSchemaVersion));
    if (!r.warnings.isEmpty()) emit notify(r.warnings.join(QLatin1Char('\n')), QStringLiteral("warning"));
    setStatus(QStringLiteral("Ready"), tr("Opened %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool AppController::save() {
    if (inspectorDirty() && !pendingKind()) apply();
    if (m_doc->filePath.isEmpty()) { emit requestDialog(QStringLiteral("saveAs")); return false; }
    // persist UI state that lives outside the history (tree expansion, selection)
    for (auto& [id, o] : m_doc->objects) {
        bool e = m_tree.isExpanded(id);
        if (o->expanded != e) {
            auto c = std::make_shared<SceneObject>(*o);
            c->expanded = e;
            o = c;
        }
    }
    if (m_sel.primary) m_doc->metadata["selection"] = QString::number(m_sel.primary);
    if (ViewportItem* vp = viewport(0)) m_doc->homeCamera = vp->camera();
    QString err;
    if (!saveProjectFile(*m_doc, m_doc->filePath, &err)) {
        emit notify(tr("Could not save: %1").arg(err), QStringLiteral("error"));
        return false;
    }
    m_undo.setClean();
    m_forceDirty = false;
    clearRecoveryFile();
    addRecent(m_doc->filePath);
    emit historyChanged();
    emit documentChanged();
    setStatus(QStringLiteral("Ready"), tr("Saved %1").arg(QFileInfo(m_doc->filePath).fileName()));
    return true;
}

bool AppController::saveAs(const QString& pathOrUrl) {
    QString path = fileUrlToPath(pathOrUrl);
    if (path.isEmpty()) return false;
    if (!path.endsWith(QLatin1String(".forma"), Qt::CaseInsensitive)) path += QStringLiteral(".forma");
    m_doc->filePath = QFileInfo(path).absoluteFilePath();
    if (m_doc->title == tr("Untitled") || m_doc->title.isEmpty()) m_doc->title = QFileInfo(path).completeBaseName();
    return save();
}

bool AppController::importFile(const QString& pathOrUrl, bool intoCurrent) {
    const QString path = fileUrlToPath(pathOrUrl);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { emit notify(tr("Could not read %1: %2").arg(path, f.errorString()), QStringLiteral("error")); return false; }
    if (f.size() > kMaxImportBytes) { emit notify(tr("%1 is larger than the 512 MB import limit.").arg(QFileInfo(path).fileName()), QStringLiteral("error")); return false; }
    const QByteArray bytes = f.readAll();
    const QString name = QFileInfo(path).fileName();
    // Gaussian Cube volumes
    if (name.endsWith(QLatin1String(".cube"), Qt::CaseInsensitive) || name.endsWith(QLatin1String(".cub"), Qt::CaseInsensitive)) {
        CubeReadResult cr = readCube(bytes);
        if (!cr.grid) { emit notify(tr("Could not import %1: %2").arg(name, cr.error), QStringLiteral("error")); return false; }
        auto d = std::make_unique<Document>();
        d->title = QFileInfo(path).completeBaseName();
        d->sceneKind = QStringLiteral("volume");
        d->render.background = BackgroundPreset::Midnight;
        auto vol = std::make_shared<SceneObject>();
        vol->id = d->allocateId();
        vol->kind = ObjectKind::Volume;
        vol->name = name;
        VolumeData vd;
        vd.grid = cr.grid;
        vd.sourceName = name;
        vd.signedData = cr.grid->minValue < 0;
        vd.isovalue = std::max(std::abs(cr.grid->minValue), std::abs(cr.grid->maxValue)) * 0.08;
        vol->data = vd;
        d->putObject(vol);
        if (!cr.grid->atoms.empty()) {
            auto s = std::make_shared<Structure>();
            s->name = tr("Atoms");
            for (const VolumeAtom& va : cr.grid->atoms) {
                Atom a;
                a.z = va.z;
                a.pos = va.pos;
                s->addAtom(a);
            }
            s->finalize();
            auto so = std::make_shared<SceneObject>();
            so->id = d->allocateId();
            so->kind = ObjectKind::Structure;
            so->name = tr("Atoms");
            StructureData sd;
            sd.structure = s;
            so->data = sd;
            d->putObject(so);
        }
        Box3 b = cr.grid->bounds();
        d->homeCamera.fit(b.center(), std::max(1.0, b.radius()), 1.6);
        d->sources.push_back({name, QStringLiteral("cube"), bytes, QDateTime::currentDateTimeUtc()});
        setDocument(std::move(d), false);
        if (!cr.warnings.isEmpty()) emit notify(cr.warnings.join(QLatin1Char('\n')), QStringLiteral("warning"));
        return true;
    }
    ImportResult r = importStructure(name, bytes);
    if (!r.ok()) { emit notify(tr("Could not import %1: %2").arg(name, r.error), QStringLiteral("error")); return false; }
    if (intoCurrent) {
        auto so = std::make_shared<SceneObject>();
        so->id = m_doc->allocateId();
        so->kind = ObjectKind::Structure;
        so->name = r.structure->name.isEmpty() ? QFileInfo(path).completeBaseName() : r.structure->name;
        StructureData sd;
        sd.structure = r.structure;
        if (r.structure->kind == StructureKind::Biomolecule) sd.rep = Representation::Ribbon;
        so->data = sd;
        DocumentEdit e(*m_doc, tr("Import %1").arg(name));
        e.add(so);
        pushCommand(e.finish());
        m_doc->sources.push_back({name, r.format, bytes, QDateTime::currentDateTimeUtc()});
    } else {
        auto d = documentForStructure(r.structure, QFileInfo(path).completeBaseName());
        d->sources.push_back({name, r.format, bytes, QDateTime::currentDateTimeUtc()});
        m_levels.clear();
        m_levelLabel.clear();
        setDocument(std::move(d), false);
    }
    addRecent(path);
    if (!r.warnings.isEmpty()) emit notify(tr("Imported %1 with notes:\n%2").arg(name, r.warnings.join(QLatin1Char('\n'))), QStringLiteral("warning"));
    else setStatus(QStringLiteral("Ready"), tr("Imported %1 (%n atoms)", nullptr, int(r.structure->atoms.size())).arg(name));
    return true;
}

void AppController::importSmiles(const QString& smiles, bool newDocument) {
    const QString text = smiles.trimmed();
    if (text.isEmpty()) return;
    if (!rdkitAvailable()) { emit notify(tr("SMILES import needs the RDKit service, which is not available in this build."), QStringLiteral("error")); return; }
    auto holder = std::make_shared<SmilesBuild>();
    m_jobs.start(tr("Building 3D model from SMILES"), m_doc->revision,
        [text, holder](JobContext& ctx) -> QVariant {
            ctx.progress = 0.2;
            *holder = buildFromSmiles(text, 42, true);
            return QVariant(bool(holder->structure));
        },
        [this, holder, text, newDocument](const JobResult& jr) {
            if (jr.cancelled) return;
            if (!holder->structure) {
                emit notify(tr("Could not build a molecule from \u201C%1\u201D: %2").arg(text, holder->error), QStringLiteral("error"));
                return;
            }
            holder->structure->name = tr("Molecule");
            if (newDocument || m_doc->objectsOfKind(ObjectKind::Structure).empty()) {
                auto d = documentForStructure(holder->structure, holder->canonicalSmiles.isEmpty() ? text : holder->canonicalSmiles);
                d->sources.push_back({QStringLiteral("input.smi"), QStringLiteral("smiles"), text.toUtf8(), QDateTime::currentDateTimeUtc()});
                m_levels.clear();
                m_levelLabel.clear();
                setDocument(std::move(d), false);
            } else {
                auto so = std::make_shared<SceneObject>();
                so->id = m_doc->allocateId();
                so->kind = ObjectKind::Structure;
                so->name = holder->canonicalSmiles.isEmpty() ? text : holder->canonicalSmiles;
                StructureData sd;
                sd.structure = holder->structure;
                so->data = sd;
                DocumentEdit e(*m_doc, tr("Add molecule from SMILES"));
                e.add(so);
                pushCommand(e.finish());
            }
            if (!holder->warnings.isEmpty()) emit notify(holder->warnings.join(QLatin1Char('\n')), QStringLiteral("warning"));
        });
}

bool AppController::exportStructure(const QString& pathOrUrl) {
    const QString path = fileUrlToPath(pathOrUrl);
    ObjectId sid = m_sel.primary && m_doc->structure(m_sel.primary) ? m_sel.primary : kNoObject;
    if (!sid)
        for (auto& [s, set] : m_sel.atoms) { sid = s; break; }
    if (!sid) sid = m_doc->firstOfKind(ObjectKind::Structure);
    const Structure* st = m_doc->structure(sid);
    if (!st) { emit notify(tr("There is no structure to export."), QStringLiteral("warning")); return false; }
    const QString ext = QFileInfo(path).suffix().toLower();
    ExportResult r;
    if (ext == QLatin1String("xyz")) r = writeXyz(*st);
    else if (ext == QLatin1String("sdf")) r = writeMol(*st, true);
    else if (ext == QLatin1String("mol")) r = writeMol(*st, false);
    else if (ext == QLatin1String("pdb")) r = writePdb(*st);
    else if (ext == QLatin1String("cif")) r = writeCif(*st);
    else { emit notify(tr("Unsupported export format \u201C.%1\u201D. Use .xyz, .sdf, .mol, .pdb or .cif.").arg(ext), QStringLiteral("error")); return false; }
    if (!r.ok()) { emit notify(tr("Export failed: %1").arg(r.error), QStringLiteral("error")); return false; }
    QString err;
    if (!writeBytes(path, r.data, &err)) { emit notify(tr("Could not write %1: %2").arg(path, err), QStringLiteral("error")); return false; }
    if (!r.warnings.isEmpty()) emit notify(tr("Exported %1. Not representable in this format:\n%2").arg(QFileInfo(path).fileName(), r.warnings.join(QLatin1Char('\n'))), QStringLiteral("warning"));
    else setStatus(QStringLiteral("Ready"), tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool AppController::exportGlbFile(const QString& pathOrUrl) {
    const QString path = fileUrlToPath(pathOrUrl);
    GlbResult r = exportGlb(*m_doc);
    if (!r.ok()) { emit notify(tr("GLB export failed: %1").arg(r.error), QStringLiteral("error")); return false; }
    QString err;
    if (!writeBytes(path, r.data, &err)) { emit notify(tr("Could not write %1: %2").arg(path, err), QStringLiteral("error")); return false; }
    QString msg = tr("Exported %1 (%n mesh(es), %2 triangles)", nullptr, r.meshes).arg(QFileInfo(path).fileName()).arg(QLocale::system().toString(qulonglong(r.triangles)));
    if (!r.warnings.isEmpty()) emit notify(msg + QLatin1Char('\n') + r.warnings.join(QLatin1Char('\n')), QStringLiteral("warning"));
    else setStatus(QStringLiteral("Ready"), msg);
    return true;
}

bool AppController::exportCube(const QString& pathOrUrl) {
    const QString path = fileUrlToPath(pathOrUrl);
    QByteArray data;
    if (ObjectId vid = m_doc->firstOfKind(ObjectKind::Volume)) {
        auto* vd = m_doc->object(vid)->as<VolumeData>();
        if (vd && vd->grid) data = writeCube(*vd->grid);
    } else if (ObjectId oid = m_inspectTarget && m_doc->object(m_inspectTarget) && m_doc->object(m_inspectTarget)->as<OrbitalData>() ? m_inspectTarget
                                                                                                                                      : m_doc->firstOfKind(ObjectKind::Orbital)) {
        const OrbitalData* od = m_doc->object(oid)->as<OrbitalData>();
        const OrbitalId id{od->n, od->l, od->m};
        const double halfA = enclosingRadius(od->n, od->l, od->zEff, 0.999) * 1.05 * kBohrInAngstrom;
        const int n = std::clamp(od->gridResolution / 2, 40, 120);
        const double z = od->zEff;
        auto g = sampleFunctionGrid({-halfA, -halfA, -halfA}, {halfA, halfA, halfA}, n, n, n,
                                    [id, z](const Vec3& pA) { return psi(id, pA * kAngstromInBohr, z); });
        g->title = QStringLiteral("FORMA hydrogen-like orbital %1 (Z = %2)").arg(orbitalLabel(id)).arg(z, 0, 'f', 3);
        g->comment = QStringLiteral("psi in a0^-3/2, exact one-electron solution sampled on a regular grid");
        g->valueUnit = QStringLiteral("a0^-3/2");
        int elem = m_doc->metadata.value(QStringLiteral("element")).toInt(1);
        g->atoms.push_back({std::max(1, elem), double(std::max(1, elem)), Vec3{0, 0, 0}});
        g->updateRange();
        data = writeCube(*g);
    }
    if (data.isEmpty()) { emit notify(tr("There is no orbital or volume to export."), QStringLiteral("warning")); return false; }
    QString err;
    if (!writeBytes(path, data, &err)) { emit notify(tr("Could not write %1: %2").arg(path, err), QStringLiteral("error")); return false; }
    setStatus(QStringLiteral("Ready"), tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

// ============================================================================ images
void paintOverlayLabels(QImage& img, const SceneSnapshot& snap, const Camera& cam) {
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const double s = std::max(1.0, img.height() / 1000.0);
    QFont f(QStringLiteral("Segoe UI"));
    f.setPixelSize(int(13 * s));
    p.setFont(f);
    const double aspect = double(img.width()) / std::max(1, img.height());
    for (const LabelItem& l : snap.labels) {
        if (l.kind == LabelItem::Axis) continue;
        Vec3 rel = l.world - cam.eye();
        double vx = dot(rel, cam.right()), vy = dot(rel, cam.up()), vz = dot(rel, cam.forward());
        double sx, sy;
        if (cam.orthographic) {
            double h = cam.orthoHalfHeight();
            sx = vx / (h * aspect);
            sy = vy / h;
        } else {
            if (vz <= 1e-6) continue;
            double t = std::tan(cam.fovY * 0.5 * kDeg);
            sx = vx / (vz * t * aspect);
            sy = vy / (vz * t);
        }
        QPointF c((sx * 0.5 + 0.5) * img.width(), (0.5 - sy * 0.5) * img.height());
        const QString text = l.text;
        QRectF tr = p.fontMetrics().boundingRect(text);
        QRectF box(c.x() + 10 * s, c.y() - 30 * s, tr.width() + 16 * s, tr.height() + 10 * s);
        p.setPen(QPen(QColor(240, 242, 245, 200), 1.2 * s));
        p.drawLine(c, QPointF(box.left(), box.bottom()));
        QPainterPath path;
        path.addRoundedRect(box, 4 * s, 4 * s);
        p.fillPath(path, QColor(25, 28, 33, 225));
        p.setPen(QPen(QColor(57, 62, 71), 1 * s));
        p.drawPath(path);
        p.setPen(QColor(240, 242, 245));
        p.drawText(box, Qt::AlignCenter, text);
    }
}

void AppController::exportImage(const QString& pathOrUrl, const QString& mode, int width, int height, bool transparent, bool overlays,
                                const QString& renderer, int samples) {
    QString path = fileUrlToPath(pathOrUrl);
    if (path.isEmpty()) return;
    if (!path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) path += QStringLiteral(".png");
    ViewportItem* active = viewport(m_activePane);
    ViewportItem* cap = viewport(0) ? viewport(0) : active;
    auto noViewport = [this, &path] {
        const QString msg = tr("No viewport is available for rendering.");
        emit imageExported(path, false, msg);
        emit notify(msg, QStringLiteral("error"));
    };
    QSize size;
    static const std::map<QString, QSize> presets = {{QStringLiteral("1080p"), {1920, 1080}}, {QStringLiteral("1440p"), {2560, 1440}},
                                                     {QStringLiteral("4k"), {3840, 2160}}, {QStringLiteral("5k"), {5120, 2880}},
                                                     {QStringLiteral("8k"), {7680, 4320}}};
    if (auto it = presets.find(mode); it != presets.end()) size = it->second;
    else if (mode == QLatin1String("custom")) size = QSize(std::max(16, width), std::max(16, height));
    else {
        if (!active) { noViewport(); return; }
        const double dpr = active->window() ? active->window()->effectiveDevicePixelRatio() : 1.0;
        size = QSize(int(active->width() * dpr), int(active->height() * dpr));
    }
    // hardware limits: texture size and video memory (raster), device or system memory (path traced)
    const bool pathTraced = renderer == QLatin1String("pathtraced");
    const QSize maxSide = maxExportSize(pathTraced);
    const qint64 maxPixels = maxExportPixels(pathTraced);
    if (size.width() > maxSide.width() || size.height() > maxSide.height() || qint64(size.width()) * size.height() > maxPixels) {
        const QString msg = tr("%1×%2 is larger than this computer can render %3 (at most %4 pixels per side and %5 megapixels). Choose a smaller size.")
                                .arg(size.width()).arg(size.height())
                                .arg(pathTraced ? tr("path traced") : tr("with the GPU"))
                                .arg(maxSide.width()).arg(std::floor(double(maxPixels) / 1e6), 0, 'f', 0);
        emit imageExported(path, false, msg);
        emit notify(msg, QStringLiteral("error"));
        return;
    }
    if (!active || !cap) { noViewport(); return; }
    const Camera cam = active->camera();
    // stills use the high-quality snapshot (finer orbital grids and more probability grain, per GPU tier)
    SnapshotPtr snap = buildSnapshotNow(m_activePane == 1 && m_compareSnap ? m_compareRevision : 0, nullptr, 2);
    if (!snap) snap = (m_activePane == 1 && m_compareSnap) ? m_compareSnap : m_snap;
    if (pathTraced) {
        PathTraceSettings s = pathTraceSettings(m_doc->render);
        s.samples = std::clamp(samples, 1, 65536);
        s.transparent = transparent;
        auto out = std::make_shared<QImage>();
        auto device = std::make_shared<QString>();
        m_jobs.start(tr("Path tracing %1\u00D7%2").arg(size.width()).arg(size.height()), m_doc->revision,
            [snap, cam, size, s, out, device](JobContext& ctx) -> QVariant {
                *out = renderPathTracedStill(snap, cam, size, s, &ctx.cancel, [&ctx](double p) { ctx.progress = p; }, device.get());
                return QVariant(!out->isNull());
            },
            [this, out, path, overlays, snap, cam, s, device](const JobResult& jr) {
                if (jr.cancelled || out->isNull()) { setStatus(QStringLiteral("Ready"), tr("Path-traced export cancelled.")); return; }
                QImage img = *out;
                if (overlays && snap) paintOverlayLabels(img, *snap, cam);
                img.setText(QStringLiteral("Renderer"), QStringLiteral("FORMA path tracer (%1), %2 samples per pixel, %3 bounces")
                                                            .arg(*device).arg(s.samples).arg(s.maxBounces));
                bool ok = savePngImage(img, path);
                emit imageExported(path, ok, ok ? tr("Saved %1 (path traced, %2 spp)").arg(path).arg(s.samples) : tr("Could not write %1").arg(path));
                emit notify(ok ? tr("Path-traced image exported: %1").arg(path) : tr("Image export failed: %1").arg(path), ok ? QStringLiteral("info") : QStringLiteral("error"));
            });
        return;
    }
    int id = cap->requestCapture(cam, size, std::clamp(samples, 1, 256), transparent, snap);
    m_exportRequests[id] = {path, overlays};
    setStatus(QStringLiteral("Working"), tr("Rendering %1\u00D7%2\u2026").arg(size.width()).arg(size.height()));
}

// ============================================================================ recent files / settings
void AppController::addRecent(const QString& path) {
    const QString p = QFileInfo(path).absoluteFilePath();
    m_recent.removeAll(p);
    m_recent.prepend(p);
    while (m_recent.size() > 10) m_recent.removeLast();
    saveSettings();
    emit recentChanged();
}

static bool systemReducedMotion() {
#ifdef Q_OS_WIN
    BOOL anim = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0)) return !anim;
#endif
    return false;
}

static bool systemHighContrast() {
#ifdef Q_OS_WIN
    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)) return (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
#endif
    return false;
}

void AppController::loadSettings() {
    QSettings s;
    m_recent = s.value(QStringLiteral("recentFiles")).toStringList();
    m_reducedMotion = s.value(QStringLiteral("reducedMotion"), systemReducedMotion()).toBool();
    m_highContrast = s.value(QStringLiteral("highContrast"), systemHighContrast()).toBool();
}

void AppController::saveSettings() {
    QSettings s;
    s.setValue(QStringLiteral("recentFiles"), m_recent);
    s.setValue(QStringLiteral("reducedMotion"), m_reducedMotion);
    s.setValue(QStringLiteral("highContrast"), m_highContrast);
}

void AppController::restoreDefaultLayout() {
    setLayout(QStringLiteral("single"));
    setDocksVisible(true);
    emit defaultLayoutRequested();
}

// ============================================================================ autosave & recovery
static QString recoveryDir() {
    QString d = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/recovery");
    QDir().mkpath(d);
    return d;
}

void AppController::autosave() {
    if (!m_recoveryEnabled || !dirty()) return;
    QString err;
    QByteArray bytes = saveProjectBytes(*m_doc, &err);
    if (bytes.isEmpty()) return;
    const QString base = recoveryDir() + QLatin1Char('/') + m_doc->uuid;
    QString werr;
    if (!writeBytes(base + QStringLiteral(".forma"), bytes, &werr)) return;
    QJsonObject meta{{"title", m_doc->title}, {"filePath", m_doc->filePath}, {"saved", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                     {"pid", qint64(QCoreApplication::applicationPid())}};
    writeBytes(base + QStringLiteral(".json"), QJsonDocument(meta).toJson(), &werr);
}

void AppController::clearRecoveryFile() {
    if (!m_doc) return;
    const QString base = recoveryDir() + QLatin1Char('/') + m_doc->uuid;
    QFile::remove(base + QStringLiteral(".forma"));
    QFile::remove(base + QStringLiteral(".json"));
}

void AppController::scanRecovery() {
    m_recoveryItems.clear();
    if (!m_recoveryEnabled) { emit recoveryChanged(); return; }
    QDir dir(recoveryDir());
    for (const QFileInfo& fi : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time)) {
        const QString project = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral(".forma");
        if (!QFile::exists(project) || fi.completeBaseName() == m_doc->uuid) continue;
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonObject meta = QJsonDocument::fromJson(f.readAll()).object();
        if (meta.value(QStringLiteral("pid")).toInteger() == QCoreApplication::applicationPid()) continue;
        QDateTime t = QDateTime::fromString(meta.value(QStringLiteral("saved")).toString(), Qt::ISODate);
        m_recoveryItems.append(QVariantMap{{"path", project}, {"meta", fi.absoluteFilePath()}, {"title", meta.value(QStringLiteral("title")).toString()},
                                           {"filePath", meta.value(QStringLiteral("filePath")).toString()},
                                           {"saved", QLocale::system().toString(t.toLocalTime(), QLocale::ShortFormat)}});
    }
    emit recoveryChanged();
}

void AppController::startSession(bool recovery) {
    m_recoveryEnabled = recovery;
    scanRecovery();
}

void AppController::recover(int index) {
    if (index < 0 || index >= m_recoveryItems.size()) return;
    QVariantMap item = m_recoveryItems[index].toMap();
    ProjectLoadResult r = loadProjectFile(item.value(QStringLiteral("path")).toString());
    if (!r.doc) { emit notify(tr("Could not recover: %1").arg(r.error), QStringLiteral("error")); return; }
    r.doc->filePath = item.value(QStringLiteral("filePath")).toString();
    QFile::remove(item.value(QStringLiteral("path")).toString());
    QFile::remove(item.value(QStringLiteral("meta")).toString());
    m_recoveryItems.removeAt(index);
    m_levels.clear();
    m_levelLabel.clear();
    setDocument(std::move(r.doc), false);
    autosave();
    emit recoveryChanged();
    setStatus(QStringLiteral("Ready"), tr("Recovered unsaved work. Save to keep it."));
}

void AppController::discardRecovery() {
    for (const QVariant& v : m_recoveryItems) {
        QVariantMap item = v.toMap();
        QFile::remove(item.value(QStringLiteral("path")).toString());
        QFile::remove(item.value(QStringLiteral("meta")).toString());
    }
    m_recoveryItems.clear();
    emit recoveryChanged();
}

} // namespace forma
