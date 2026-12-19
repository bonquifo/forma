#include "AppController.h"
#include "io/Formats.h"
#include "render/PathTracer.h"
#include "render/PtCuda.h"
#include "render/ViewportItem.h"
#include "science/Chemistry.h"
#include "science/ChemRDKit.h"
#include "science/Crystal.h"
#include "science/Orbital.h"
#include "science/Samples.h"
#include <QCoreApplication>
#include <QImageWriter>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QLocale>
#include <cmath>
#include <QUrl>

namespace forma {

static AppController* g_app = nullptr;

bool savePngImage(const QImage& img, const QString& path) {
    QImageWriter w(path, "png");
    // From 8 megapixels (4K and up) zlib's default level spends most of the export time in
    // compression; a lighter level writes about twice as fast for files about 10 % larger.
    if (qint64(img.width()) * img.height() >= 8'000'000) w.setQuality(60);
    return w.write(img);
}

AppController* AppController::instance() { return g_app; }

AppController* AppController::create(QQmlEngine*, QJSEngine*) {
    if (!g_app) g_app = new AppController();
    QQmlEngine::setObjectOwnership(g_app, QQmlEngine::CppOwnership);
    return g_app;
}

AppController::AppController(QObject* parent) : QObject(parent), m_doc(std::make_unique<Document>()), m_tree(this), m_views(this) {
    if (!g_app) g_app = this;
    m_updater = new Updater(this);
    m_pathTracer = std::make_unique<PathTraceRunner>();
    connect(m_pathTracer.get(), &PathTraceRunner::progress, this, [this](int samples, int target, const QString& url, const QString& device) {
        m_ptSamples = samples;
        m_ptTarget = target;
        m_ptUrl = url;
        m_ptDevice = device;
        emit pathTraceChanged();
        refreshStatus();
    });
    connect(&m_jobs, &JobManager::changed, this, [this] { refreshStatus(); });
    connect(&m_jobs, &JobManager::progressChanged, this, [this] { refreshStatus(); });
    m_thumbTimer.setSingleShot(true);
    m_thumbTimer.setInterval(350);
    connect(&m_thumbTimer, &QTimer::timeout, this, [this] { renderThumbnails(); });
    m_autosaveTimer.setInterval(60 * 1000);
    connect(&m_autosaveTimer, &QTimer::timeout, this, [this] { autosave(); });
    m_autosaveTimer.start();
    buildActions();
    loadSettings();
    m_doc = makeSiliconStudy(4);
    setDocument(std::move(m_doc));
}

AppController::~AppController() {
    m_jobs.cancelAll();
    m_jobs.waitForAll(5000);
    if (m_pathTracer) m_pathTracer->stop();
    saveSettings();
    if (!dirty()) clearRecoveryFile();
    if (g_app == this) g_app = nullptr;
}

QString AppController::version() const { return QCoreApplication::applicationVersion(); }
QString AppController::rdkitVersion() const { return rdkitAvailable() ? rdkitVersionString() : QStringLiteral("unavailable"); }
QString AppController::gemmiVersion() const { return gemmiVersionString(); }
QString AppController::qtVersion() const { return QString::fromLatin1(qVersion()); }

// ============================================================================ document lifecycle
void AppController::setDocument(std::unique_ptr<Document> doc, bool clean) {
    m_jobs.cancelAll();
    cancelTransform();
    m_overrides.clear();
    m_pendingRender.reset();
    m_torsionRef.reset();
    m_previewStructure = kNoObject;
    m_previewReference.reset();
    m_measureRefs.clear();
    m_doc = std::move(doc);
    m_undo.clear();
    m_forceDirty = !clean;
    m_sel.clear();
    bool ok = false;
    ObjectId selId = m_doc->metadata.value(QStringLiteral("selection")).toString().toULongLong(&ok);
    if (ok && m_doc->object(selId)) {
        m_sel.objects.insert(selId);
        m_sel.primary = selId;
    }
    m_compareMode = QStringLiteral("off");
    m_compareRevision = 0;
    m_tree.resetExpansion();
    m_tree.rebuild();
    m_views.rebuild();
    m_views.setActive(m_doc->savedViews.empty() ? -1 : 0);
    setupPaneCameras();
    scheduleSnapshot();
    m_thumbTimer.start(50);
    refreshInspector();
    refreshStatus();
    emit compareChanged();
    emit documentChanged();
    emit historyChanged();
    emit selectionChanged();
    emit panesChanged();
    emit actionsChanged();
    emit toolChanged();
}

void AppController::pushCommand(std::unique_ptr<Command> cmd) {
    if (!cmd) return;
    if (auto* p = dynamic_cast<PatchCommand*>(cmd.get()); p && p->empty()) return;
    m_undo.push(std::move(cmd), *m_doc);
    historyTouched();
}

void AppController::historyTouched() {
    // drop selection entries that no longer exist
    Selection s = m_sel;
    for (auto it = s.objects.begin(); it != s.objects.end();) it = m_doc->object(*it) ? std::next(it) : s.objects.erase(it);
    if (s.primary && !m_doc->object(s.primary)) s.primary = s.objects.empty() ? kNoObject : *s.objects.begin();
    for (auto it = s.atoms.begin(); it != s.atoms.end();) {
        const Structure* st = m_doc->structure(it->first);
        if (!st) { it = s.atoms.erase(it); continue; }
        for (auto a = it->second.begin(); a != it->second.end();) a = st->atom(*a) ? std::next(a) : it->second.erase(a);
        it = it->second.empty() ? s.atoms.erase(it) : std::next(it);
    }
    for (auto it = s.bonds.begin(); it != s.bonds.end();) {
        const Structure* st = m_doc->structure(it->first);
        if (!st) { it = s.bonds.erase(it); continue; }
        for (auto b = it->second.begin(); b != it->second.end();) b = st->bondIndexOf(*b) >= 0 ? std::next(b) : it->second.erase(b);
        it = it->second.empty() ? s.bonds.erase(it) : std::next(it);
    }
    const bool selChanged = !(s == m_sel);
    m_sel = s;
    m_tree.rebuild();
    m_views.rebuild();
    scheduleSnapshot();
    m_thumbTimer.start();
    refreshInspector();
    refreshStatus();
    emit historyChanged();
    emit documentChanged();
    emit actionsChanged();
    emit panesChanged();
    if (selChanged) emit selectionChanged();
}

void AppController::undo() {
    if (!m_transformMode.isEmpty()) { cancelTransform(); return; }
    if (inspectorDirty()) { revert(); return; }
    if (!m_undo.canUndo()) return;
    const QString t = m_undo.undoText();
    m_undo.undo(*m_doc);
    historyTouched();
    setStatus(QStringLiteral("Ready"), tr("Undid %1").arg(t));
}

void AppController::redo() {
    if (inspectorDirty()) revert();
    if (!m_undo.canRedo()) return;
    const QString t = m_undo.redoText();
    m_undo.redo(*m_doc);
    historyTouched();
    setStatus(QStringLiteral("Ready"), tr("Redid %1").arg(t));
}

// ============================================================================ viewports & snapshots
ViewportItem* AppController::viewport(int pane) const {
    auto it = m_viewports.find(pane);
    return it == m_viewports.end() ? nullptr : it->second.data();
}

void AppController::registerViewport(QObject* item, int pane) {
    auto* vp = qobject_cast<ViewportItem*>(item);
    if (!vp) return;
    m_viewports[pane] = vp;
    vp->setReducedMotion(m_reducedMotion);
    vp->setViewIndex(pane);
    vp->setDynamicResolution(m_dynamicResolution && !m_automation);
    connect(vp, &ViewportItem::backendChanged, this, &AppController::onRenderDeviceReported);
    connect(vp, &ViewportItem::picked, this, [this, pane](int k, quint64 o, quint32 a, quint32 b, int m, bool dbl) { onPicked(pane, k, o, a, b, m, dbl); });
    connect(vp, &ViewportItem::boxSelected, this, &AppController::onBoxSelected);
    connect(vp, &ViewportItem::planeDrag, this, &AppController::onPlaneDrag);
    connect(vp, &ViewportItem::torsionDrag, this, &AppController::onTorsionDrag);
    connect(vp, &ViewportItem::moveDrag, this, &AppController::onMoveDrag);
    connect(vp, &ViewportItem::captureReady, this, [this, pane](int id, const QImage& img) { onCapture(pane, id, img); });
    connect(vp, &ViewportItem::activated, this, [this, pane] { setActivePane(pane); });
    connect(vp, &ViewportItem::cameraSettled, this, [this, pane] {
        if (pane == m_activePane) restartPathTrace();
    });
    connect(vp, &ViewportItem::cameraChanged, this, [this, pane] {
        if (pane == m_activePane && m_pathTracer->running()) { m_pathTracer->stop(); m_ptSamples = 0; m_ptUrl.clear(); emit pathTraceChanged(); }
    });
    connect(vp, &QQuickItem::widthChanged, this, [this, pane] { if (pane == m_activePane) restartPathTrace(); });
    connect(vp, &QQuickItem::heightChanged, this, [this, pane] { if (pane == m_activePane) restartPathTrace(); });
    // camera for this pane
    Camera c = m_doc->homeCamera;
    if (pane > 0) {
        static const char* axes[] = {"", "+z", "-y", "+x"};
        if (m_compareMode == QLatin1String("side") && pane == 1) {
            c = m_doc->homeCamera;
        } else {
            c.orthographic = true;
            c.lookAlong(pane == 1 ? Vec3{0, 0, -1} : pane == 2 ? Vec3{0, 1, 0} : Vec3{-1, 0, 0});
            Q_UNUSED(axes);
        }
    } else if (auto* other = viewport(0); other && other != vp) {
        c = other->camera();
    }
    vp->setHomeCamera(c);
    vp->setCamera(c, false);
    vp->setSnapshot(pane == 1 && m_compareSnap ? m_compareSnap : m_snap);
    if (m_thumbRequests.empty()) m_thumbTimer.start(50);
    emit panesChanged();
}

void AppController::unregisterViewport(QObject* item) {
    for (auto it = m_viewports.begin(); it != m_viewports.end();) it = (it->second == item || !it->second) ? m_viewports.erase(it) : std::next(it);
}

void AppController::setupPaneCameras() {
    for (auto& [pane, vp] : m_viewports) {
        if (!vp) continue;
        Camera c = m_doc->homeCamera;
        if (pane > 0 && !(m_compareMode == QLatin1String("side") && pane == 1)) {
            c.orthographic = true;
            c.lookAlong(pane == 1 ? Vec3{0, 0, -1} : pane == 2 ? Vec3{0, 1, 0} : Vec3{-1, 0, 0});
        }
        vp->setHomeCamera(c);
        vp->setCamera(c, false);
    }
}

void AppController::scheduleSnapshot() {
    if (m_snapPending) return;
    m_snapPending = true;
    QMetaObject::invokeMethod(this, [this] { m_snapPending = false; rebuildSnapshot(); }, Qt::QueuedConnection);
}

SnapshotPtr AppController::buildSnapshotNow(uint64_t revisionOverride, const std::unordered_map<ObjectId, SceneObjectPtr>* extra, int quality) const {
    SnapshotInput in;
    in.quality = quality;
    in.doc = m_doc.get();
    Selection sel = m_sel;
    for (const AtomRef& r : m_measureRefs) sel.atoms[r.structure].insert(r.atom);
    in.selection = extra ? nullptr : &sel;
    in.overrides = extra ? *extra : m_overrides;
    in.revisionOverride = revisionOverride;
    if (!extra) {
        in.torsionReference = m_torsionRef;
        if (m_compareMode == QLatin1String("ghost")) in.ghostRevision = m_compareRevision;
        if (m_previewStructure && m_previewReference) {
            bool showRef = true;
            if (m_torsionRef) {
                if (auto mo = current(m_torsionRef->measurement))
                    if (auto* md = mo->as<MeasurementData>()) showRef = md->showReference;
            }
            if (showRef) {
                in.referenceObject = m_previewStructure;
                in.referenceStructure = m_previewReference;
            }
        }
    }
    if (m_pendingRender && !extra) {
        // render settings preview: temporarily patch a copy of the document's render block
        Document* d = const_cast<Document*>(m_doc.get());
        RenderSettings saved = d->render;
        d->render = *m_pendingRender;
        SnapshotPtr s = buildSnapshot(in);
        d->render = saved;
        return s;
    }
    return buildSnapshot(in);
}

void AppController::rebuildSnapshot() {
    m_snap = buildSnapshotNow();
    m_compareSnap.reset();
    if (m_compareMode == QLatin1String("side") && m_compareRevision) m_compareSnap = buildSnapshotNow(m_compareRevision);
    for (auto& [pane, vp] : m_viewports)
        if (vp) vp->setSnapshot(pane == 1 && m_compareSnap ? m_compareSnap : m_snap);
    emit snapshotChanged();
    restartPathTrace();
}

bool AppController::settled() const {
    if (m_snapPending || !m_thumbRequests.empty() || m_thumbTimer.isActive() || m_jobs.busy()) return false;
    for (auto& [pane, vp] : m_viewports)
        if (vp && vp->refining()) return false;
    return true;
}

void AppController::setLayout(const QString& l) {
    static const QStringList ok = {QStringLiteral("single"), QStringLiteral("split"), QStringLiteral("triple"), QStringLiteral("quad")};
    if (!ok.contains(l) || l == m_layout) return;
    m_layout = l;
    if (m_layout == QLatin1String("single")) setActivePane(0);
    emit layoutChanged();
    emit panesChanged();
    emit actionsChanged();
}

void AppController::setActivePane(int i) {
    if (i == m_activePane) return;
    m_activePane = i;
    emit layoutChanged();
    emit panesChanged();
    restartPathTrace();
}

QVariantList AppController::panes() const {
    QVariantList out;
    int n = m_layout == QLatin1String("single") ? 1 : m_layout == QLatin1String("split") ? 2 : m_layout == QLatin1String("triple") ? 3 : 4;
    QString title = m_doc->metadata.value(QStringLiteral("viewTitle")).toString();
    if (title.isEmpty()) title = m_doc->title;
    // representation label of the main content
    QString rep;
    for (ObjectId id : m_doc->order) {
        SceneObjectPtr o = current(id);
        if (!o || !m_doc->effectivelyVisible(id)) continue;
        if (auto* sd = o->as<StructureData>()) { rep = representationName(sd->rep); break; }
        if (auto* od = o->as<OrbitalData>()) {
            rep = od->rep == OrbitalRep::Volumetric ? QStringLiteral("Volumetric") : orbitalRepName(od->rep);
            break;
        }
        if (o->as<NucleusData>()) { rep = QStringLiteral("Schematic"); break; }
    }
    static const char* names[] = {"", "Top", "Front", "Right"};
    for (int i = 0; i < n; ++i) {
        QVariantMap m;
        m["index"] = i;
        QString t = title;
        if (i > 0) {
            if (m_compareMode == QLatin1String("side") && i == 1) {
                QString rn;
                for (auto& r : m_doc->revisions)
                    if (r.id == m_compareRevision) rn = r.name;
                t = tr("%1 \u2014 revision \u201C%2\u201D").arg(title, rn);
            } else {
                t = QString::fromLatin1(names[i]);
            }
        } else if (m_compareMode == QLatin1String("ghost")) {
            t = tr("%1 \u2014 comparing").arg(title);
        }
        m["title"] = t;
        m["representation"] = rep;
        QString sub = m_doc->metadata.value(QStringLiteral("viewSubtitle")).toString();
        if (sub.isEmpty()) {
            for (ObjectId id : m_doc->order) {
                SceneObjectPtr o = current(id);
                if (auto* od = o ? o->as<OrbitalData>() : nullptr) { sub = orbitalLabel({od->n, od->l, od->m}); break; }
            }
        }
        m["subtitle"] = sub.isEmpty() ? rep : sub;
        m["active"] = i == m_activePane;
        out.append(m);
    }
    return out;
}

// ============================================================================ selection
QString AppController::selectionText() const {
    if (m_sel.empty()) return tr("None");
    const size_t na = m_sel.atomCount(), nb = m_sel.bondCount();
    if (!m_sel.objects.empty() && na == 0 && nb == 0) {
        if (m_sel.objects.size() == 1) {
            const SceneObject* o = m_doc->object(*m_sel.objects.begin());
            return o ? o->name : QString();
        }
        return tr("%n objects", nullptr, int(m_sel.objects.size()));
    }
    if (na == 1 && nb == 0) {
        auto& [sid, set] = *std::find_if(m_sel.atoms.begin(), m_sel.atoms.end(), [](auto& p) { return !p.second.empty(); });
        if (const Structure* st = m_doc->structure(sid))
            if (const Atom* a = st->atom(*set.begin())) return atomDisplayName(*a);
    }
    QStringList parts;
    if (na) parts << tr("%n atoms", nullptr, int(na));
    if (nb) parts << tr("%n bonds", nullptr, int(nb));
    if (!m_sel.objects.empty()) parts << tr("%n objects", nullptr, int(m_sel.objects.size()));
    return parts.join(QStringLiteral(", "));
}

static QString inspectorTargetKey(const Document& doc, const Selection& s) {
    if (s.atomCount() || s.bondCount()) return QStringLiteral("atoms");
    if (s.primary) return QStringLiteral("obj:%1").arg(s.primary);
    Q_UNUSED(doc);
    return QStringLiteral("scene");
}

bool AppController::guardPending(std::function<void()> continuation) {
    if (!inspectorDirty()) { continuation(); return true; }
    m_pendingContinuation = std::move(continuation);
    emit pendingPrompt(tr("\u201C%1\u201D has changes that are not applied yet.").arg(m_inspectorTitle));
    return false;
}

void AppController::resolvePending(const QString& choice) {
    auto cont = std::move(m_pendingContinuation);
    m_pendingContinuation = nullptr;
    if (choice == QLatin1String("stay")) return;
    if (choice == QLatin1String("apply")) apply();
    else revert();
    if (!inspectorDirty() && cont) cont();
}

void AppController::applySelection(const Selection& s) {
    if (s == m_sel) return;
    const bool targetChanges = inspectorTargetKey(*m_doc, s) != inspectorTargetKey(*m_doc, m_sel);
    auto doApply = [this, s] {
        m_sel = s;
        selectionTouched();
    };
    if (targetChanges) guardPending(doApply);
    else doApply();
}

void AppController::selectionTouched() {
    m_tree.refreshFlags();
    scheduleSnapshot();
    refreshInspector();
    refreshStatus();
    emit selectionChanged();
    emit actionsChanged();
}

void AppController::selectAtom(quint64 structure, quint32 atom, int modifiers) {
    const Structure* st = m_doc->structure(structure);
    if (!st || !st->atom(atom)) return;
    Selection s = m_sel;
    const bool add = modifiers & Qt::ShiftModifier, toggle = modifiers & Qt::ControlModifier;
    if (!add && !toggle) s.clear();
    if (toggle && s.hasAtom(structure, atom)) {
        s.atoms[structure].erase(atom);
        if (s.atoms[structure].empty()) s.atoms.erase(structure);
    } else {
        s.atoms[structure].insert(atom);
    }
    applySelection(s);
}

void AppController::selectObject(quint64 id, int modifiers) {
    if (!m_doc->object(id)) return;
    Selection s = m_sel;
    const bool add = modifiers & Qt::ShiftModifier, toggle = modifiers & Qt::ControlModifier;
    if (!add && !toggle) s.clear();
    if (toggle && s.hasObject(id)) {
        s.objects.erase(id);
        if (s.primary == id) s.primary = s.objects.empty() ? kNoObject : *s.objects.begin();
    } else {
        s.objects.insert(id);
        s.primary = id;
    }
    applySelection(s);
}

void AppController::clearSelection() {
    Selection s;
    applySelection(s);
}

void AppController::selectAll() {
    Selection s;
    for (ObjectId id : m_doc->objectsOfKind(ObjectKind::Structure)) {
        const Structure* st = m_doc->structure(id);
        if (!st || !m_doc->effectivelyVisible(id)) continue;
        for (const Atom& a : st->atoms) s.atoms[id].insert(a.id);
    }
    applySelection(s);
}

void AppController::selectRow(int row, int modifiers) {
    const SceneTreeModel::Row* r = m_tree.row(row);
    if (!r) return;
    if (r->virt == SceneTreeModel::Virtual::None) { selectObject(r->id, modifiers); return; }
    const Structure* st = m_doc->structure(r->id);
    if (!st) return;
    Selection s;
    if (modifiers & (Qt::ShiftModifier | Qt::ControlModifier)) s = m_sel;
    if (r->virt == SceneTreeModel::Virtual::Atoms)
        for (const Atom& a : st->atoms) s.atoms[r->id].insert(a.id);
    else
        for (const Bond& b : st->bonds) s.bonds[r->id].insert(b.id);
    applySelection(s);
}

void AppController::toggleExpanded(int row) { m_tree.toggleExpanded(row); }

void AppController::toggleVisible(int row) {
    const SceneTreeModel::Row* r = m_tree.row(row);
    if (!r) return;
    SceneObjectPtr o = m_doc->objectPtr(r->id);
    if (!o) return;
    auto copy = std::make_shared<SceneObject>(*o);
    QString text;
    if (r->virt == SceneTreeModel::Virtual::None) {
        copy->visible = !o->visible;
        text = (copy->visible ? tr("Show %1") : tr("Hide %1")).arg(o->name);
    } else if (auto* sd = copy->asMut<StructureData>()) {
        if (r->virt == SceneTreeModel::Virtual::Atoms) { sd->showAtoms = !sd->showAtoms; text = sd->showAtoms ? tr("Show atoms") : tr("Hide atoms"); }
        else { sd->showBonds = !sd->showBonds; text = sd->showBonds ? tr("Show bonds") : tr("Hide bonds"); }
    }
    DocumentEdit e(*m_doc, text);
    e.replace(copy);
    pushCommand(e.finish());
}

void AppController::renameRow(int row, const QString& name) {
    const SceneTreeModel::Row* r = m_tree.row(row);
    const QString n = name.trimmed();
    if (!r || r->virt != SceneTreeModel::Virtual::None || n.isEmpty()) return;
    SceneObjectPtr o = m_doc->objectPtr(r->id);
    if (!o || o->name == n) return;
    auto copy = std::make_shared<SceneObject>(*o);
    copy->name = n;
    DocumentEdit e(*m_doc, tr("Rename %1 to %2").arg(o->name, n));
    e.replace(copy);
    pushCommand(e.finish());
}

void AppController::setTreeFilter(const QString& text) { m_tree.setFilter(text.trimmed()); }

// ============================================================================ viewport events
void AppController::onPicked(int pane, int kind, quint64 object, quint32 atom, quint32 bond, int modifiers, bool doubleClick) {
    setActivePane(pane);
    const auto k = PickHit::Kind(kind);
    if (m_tool == QLatin1String("measure")) {
        if (k != PickHit::Atom) return;
        AtomRef r;
        r.structure = object;
        r.atom = atom;
        if (!m_measureRefs.empty() && m_measureRefs.back() == r) m_measureRefs.pop_back();
        else if (m_measureRefs.size() < 4) m_measureRefs.push_back(r);
        const int need = m_measureType == QLatin1String("distance") ? 2 : m_measureType == QLatin1String("angle") ? 3 : m_measureType == QLatin1String("dihedral") ? 4 : 4;
        if (int(m_measureRefs.size()) >= need) finishMeasurePick();
        scheduleSnapshot();
        emit toolChanged();
        return;
    }
    if (m_tool == QLatin1String("section") && k == PickHit::Atom) {
        // move the focused (or first) section plane so it passes through the clicked atom
        ObjectId plane = (m_sel.primary && m_doc->object(m_sel.primary) && m_doc->object(m_sel.primary)->kind == ObjectKind::Plane) ? m_sel.primary
                                                                                                                             : m_doc->firstOfKind(ObjectKind::Plane);
        const Structure* st = m_doc->structure(object);
        const Atom* a = st ? st->atom(atom) : nullptr;
        SceneObjectPtr po = plane ? current(plane) : nullptr;
        auto* p = po ? po->as<PlaneData>() : nullptr;
        if (a && p) {
            const double off = dot(p->normal, a->pos) - dot(p->normal, p->anchor);
            auto c = std::make_shared<SceneObject>(*m_doc->objectPtr(plane));
            c->asMut<PlaneData>()->offset = off;
            DocumentEdit e(*m_doc, tr("Move %1 through %2").arg(po->name, atomDisplayName(*a)));
            e.replace(c);
            if (inspectorDirty()) clearPending();
            pushCommand(e.finish());
            Selection s;
            s.objects.insert(plane);
            s.primary = plane;
            m_sel = s;
            selectionTouched();
        }
        return;
    }
    if (m_tool == QLatin1String("annotate") && !doubleClick) {
        auto ann = std::make_shared<SceneObject>();
        ann->id = m_doc->allocateId();
        ann->kind = ObjectKind::Annotation;
        AnnotationData ad;
        ad.text = tr("Note");
        if (k == PickHit::Atom) {
            ad.anchoredToAtom = true;
            ad.atom.structure = object;
            ad.atom.atom = atom;
            if (const Structure* st = m_doc->structure(object))
                if (const Atom* a = st->atom(atom)) ad.text = atomDisplayName(*a);
        } else if (auto* vp = viewport(pane); vp && vp->hoverValid()) {
            QVector3D h = vp->hoverPoint();
            ad.point = {h.x(), h.y(), h.z()};
        } else if (auto* vp2 = viewport(pane)) {
            ad.point = vp2->camera().target;
        }
        ann->data = ad;
        int n = int(m_doc->objectsOfKind(ObjectKind::Annotation).size()) + 1;
        ann->name = tr("Note %1").arg(n, 2, 10, QLatin1Char('0'));
        // file under an "Annotations"/"Measurements"/"Overlays" group when one exists
        for (ObjectId g : m_doc->objectsOfKind(ObjectKind::Group)) {
            auto* gd = m_doc->object(g)->as<GroupData>();
            if (gd && (gd->icon == QLatin1String("measurements") || gd->icon == QLatin1String("overlays"))) { ann->parent = g; break; }
        }
        DocumentEdit e(*m_doc, tr("Add annotation"));
        ObjectId id = ann->id;
        e.add(ann);
        pushCommand(e.finish());
        Selection s;
        s.objects.insert(id);
        s.primary = id;
        applySelection(s);
        return;
    }
    Selection s;
    const bool add = modifiers & Qt::ShiftModifier, toggle = modifiers & Qt::ControlModifier, remove = modifiers & Qt::AltModifier;
    if (add || toggle || remove) s = m_sel;
    switch (k) {
    case PickHit::None:
        if (!add && !toggle && !remove) s.clear();
        break;
    case PickHit::Atom: {
        auto& set = s.atoms[object];
        if (remove || (toggle && set.count(atom))) set.erase(atom);
        else set.insert(atom);
        if (set.empty()) s.atoms.erase(object);
        if (!add && !toggle && !remove) { s.objects.clear(); s.primary = kNoObject; }
        break;
    }
    case PickHit::Bond: {
        auto& set = s.bonds[object];
        if (remove || (toggle && set.count(bond))) set.erase(bond);
        else set.insert(bond);
        if (set.empty()) s.bonds.erase(object);
        break;
    }
    default:
        if (remove || (toggle && s.hasObject(object))) s.objects.erase(object);
        else { s.objects.insert(object); s.primary = object; }
        break;
    }
    applySelection(s);
}

void AppController::onBoxSelected(const QVariantList& atoms, int modifiers) {
    Selection s;
    const bool add = modifiers & Qt::ShiftModifier, toggle = modifiers & Qt::ControlModifier, remove = modifiers & Qt::AltModifier;
    if (add || toggle || remove) s = m_sel;
    for (const QVariant& v : atoms) {
        QVariantList p = v.toList();
        if (p.size() != 2) continue;
        ObjectId sid = p[0].toULongLong();
        AtomId a = p[1].toUInt();
        auto& set = s.atoms[sid];
        if (remove || (toggle && set.count(a))) set.erase(a);
        else set.insert(a);
    }
    for (auto it = s.atoms.begin(); it != s.atoms.end();) it = it->second.empty() ? s.atoms.erase(it) : std::next(it);
    if (!add && !toggle && !remove) { s.objects.clear(); s.primary = kNoObject; }
    applySelection(s);
    if (!atoms.isEmpty()) setStatus(QStringLiteral("Ready"), tr("Box selected %n atoms", nullptr, int(atoms.size())));
}

// ============================================================================ status
void AppController::setStatus(const QString& state, const QString& msg) {
    m_statusState = state;
    m_statusMessage = msg;
    emit statusChanged();
}

void AppController::refreshStatus() {
    const QLocale loc = QLocale::system();
    QVariantList items;
    size_t atoms = 0, bonds = 0;
    const Structure* crystal = nullptr;
    int torsions = 0;
    bool hasOrbital = false, hasNucleus = false;
    const NucleusData* nucleus = nullptr;
    for (ObjectId id : m_doc->order) {
        SceneObjectPtr o = current(id);
        if (!o) continue;
        if (auto* sd = o->as<StructureData>(); sd && sd->structure) {
            atoms += sd->structure->atoms.size();
            bonds += sd->structure->bonds.size();
            if (sd->structure->crystal && !crystal) crystal = sd->structure.get();
        }
        if (auto* md = o->as<MeasurementData>(); md && md->type == MeasureType::Dihedral) ++torsions;
        if (o->as<OrbitalData>()) hasOrbital = true;
        if (auto* nd = o->as<NucleusData>()) { hasNucleus = true; nucleus = nd; }
    }
    if (hasNucleus && nucleus) {
        items << tr("Nucleons: %1").arg(nucleus->a) << tr("Protons: %1").arg(nucleus->z) << tr("Neutrons: %1").arg(nucleus->a - nucleus->z)
              << tr("Model: schematic");
    } else if (hasOrbital && atoms == 0) {
        items << tr("Atoms: %1").arg(1) << (m_doc->render.showGrid ? tr("Grid: On") : tr("Grid: Off")) << tr("Units: a\u2080 (Bohr)");
    } else if (crystal) {
        const CrystalInfo& c = *crystal->crystal;
        items << tr("Atoms: %1").arg(loc.toString(qlonglong(atoms))) << tr("Bonds: %1").arg(loc.toString(qlonglong(bonds)))
              << tr("Cell: %1 \u00D7 %2 \u00D7 %3").arg(c.rep[0]).arg(c.rep[1]).arg(c.rep[2])
              << tr("a = %1 \u00C5").arg(c.cell.params().a, 0, 'f', 4);
        items << (c.symmetryValid ? tr("Space group: %1").arg(spaceGroupLabel(c)) : tr("Space group: P1 (edited)"));
    } else {
        items << tr("Atoms: %1").arg(loc.toString(qlonglong(atoms))) << tr("Bonds: %1").arg(loc.toString(qlonglong(bonds)));
        if (torsions) items << tr("Torsions: %1").arg(torsions);
        items << tr("Selection: %1").arg(selectionText());
    }
    m_statusItems = items;
    if (m_jobs.busy()) {
        m_statusState = QStringLiteral("Working");
        m_statusMessage = tr("%1 \u2014 %2%").arg(m_jobs.activeName()).arg(int(m_jobs.progress() * 100));
    } else if (m_statusState == QLatin1String("Working")) {
        m_statusState = QStringLiteral("Ready");
        m_statusMessage.clear();
    }
    emit statusChanged();
}

// ============================================================================ saved views
void AppController::applyView(int index) {
    if (index < 0 || index >= int(m_doc->savedViews.size())) return;
    const SavedView v = m_doc->savedViews[index];
    if (ViewportItem* vp = viewport(m_activePane)) vp->setCamera(v.camera, true);
    m_views.setActive(index);
    // visibility / clip state captured with the view: one undoable step, only when it differs
    auto restoreState = [this, index] {
        if (index >= int(m_doc->savedViews.size())) return;
        const SavedView& v = m_doc->savedViews[index];
        DocumentEdit e(*m_doc, tr("Apply view \u201C%1\u201D").arg(v.name));
        for (auto& [id, vis] : v.visibility) {
            SceneObjectPtr o = m_doc->objectPtr(id);
            if (!o || o->visible == vis) continue;
            auto c = std::make_shared<SceneObject>(*e.current(id));
            c->visible = vis;
            e.replace(c);
        }
        for (auto& [id, side] : v.clipSides) {
            SceneObjectPtr o = e.current(id);
            auto* p = o ? o->as<PlaneData>() : nullptr;
            if (!p || int(p->clip) == side) continue;
            auto c = std::make_shared<SceneObject>(*o);
            c->asMut<PlaneData>()->clip = ClipSide(side);
            e.replace(c);
        }
        pushCommand(e.finish());
    };
    guardPending(restoreState);
}

static SavedView captureView(const Document& doc, const Camera& cam) {
    SavedView v;
    v.camera = cam;
    for (auto& [id, o] : doc.objects) {
        v.visibility[id] = o->visible;
        if (auto* p = o->as<PlaneData>()) v.clipSides[id] = int(p->clip);
    }
    v.render = doc.render;
    return v;
}

void AppController::addView() {
    ViewportItem* vp = viewport(m_activePane);
    Camera cam = vp ? vp->camera() : m_doc->homeCamera;
    SavedView v = captureView(*m_doc, cam);
    v.id = m_doc->nextViewId;
    int n = int(m_doc->savedViews.size()) + 1;
    v.name = tr("View %1").arg(n);
    v.subtitle = cam.orthographic ? tr("Orthographic") : tr("Perspective");
    auto views = m_doc->savedViews;
    views.push_back(v);
    const_cast<Document*>(m_doc.get())->nextViewId++;
    DocumentEdit e(*m_doc, tr("Add saved view \u201C%1\u201D").arg(v.name));
    e.setViews(views);
    pushCommand(e.finish());
    m_views.setActive(int(views.size()) - 1);
}

void AppController::updateView(int index) {
    if (index < 0 || index >= int(m_doc->savedViews.size())) return;
    ViewportItem* vp = viewport(m_activePane);
    auto views = m_doc->savedViews;
    SavedView nv = captureView(*m_doc, vp ? vp->camera() : m_doc->homeCamera);
    nv.id = views[index].id;
    nv.name = views[index].name;
    nv.subtitle = views[index].subtitle;
    views[index] = nv;
    DocumentEdit e(*m_doc, tr("Update view \u201C%1\u201D").arg(nv.name));
    e.setViews(views);
    pushCommand(e.finish());
}

void AppController::renameView(int index, const QString& name) {
    const QString n = name.trimmed();
    if (index < 0 || index >= int(m_doc->savedViews.size()) || n.isEmpty()) return;
    auto views = m_doc->savedViews;
    if (views[index].name == n) return;
    DocumentEdit e(*m_doc, tr("Rename view to \u201C%1\u201D").arg(n));
    views[index].name = n;
    e.setViews(views);
    pushCommand(e.finish());
}

void AppController::duplicateView(int index) {
    if (index < 0 || index >= int(m_doc->savedViews.size())) return;
    auto views = m_doc->savedViews;
    SavedView v = views[index];
    v.id = m_doc->nextViewId;
    const_cast<Document*>(m_doc.get())->nextViewId++;
    v.name = tr("%1 copy").arg(v.name);
    views.insert(views.begin() + index + 1, v);
    DocumentEdit e(*m_doc, tr("Duplicate view"));
    e.setViews(views);
    pushCommand(e.finish());
}

void AppController::deleteView(int index) {
    if (index < 0 || index >= int(m_doc->savedViews.size())) return;
    auto views = m_doc->savedViews;
    const QString n = views[index].name;
    views.erase(views.begin() + index);
    DocumentEdit e(*m_doc, tr("Delete view \u201C%1\u201D").arg(n));
    e.setViews(views);
    pushCommand(e.finish());
}

void AppController::moveView(int index, int delta) {
    int to = index + delta;
    if (index < 0 || index >= int(m_doc->savedViews.size()) || to < 0 || to >= int(m_doc->savedViews.size())) return;
    auto views = m_doc->savedViews;
    std::swap(views[index], views[to]);
    DocumentEdit e(*m_doc, tr("Reorder views"));
    e.setViews(views);
    pushCommand(e.finish());
    m_views.setActive(to);
}

void AppController::renderThumbnails(int onlyIndex) {
    ViewportItem* vp = viewport(0);
    if (!vp) for (auto& [p, v] : m_viewports) if (v) { vp = v; break; }
    if (!vp) return;
    for (int i = 0; i < int(m_doc->savedViews.size()); ++i) {
        if (onlyIndex >= 0 && i != onlyIndex) continue;
        const SavedView& v = m_doc->savedViews[i];
        std::unordered_map<ObjectId, SceneObjectPtr> ov;
        for (auto& [id, vis] : v.visibility) {
            SceneObjectPtr o = m_doc->objectPtr(id);
            if (!o || o->visible == vis) continue;
            auto c = std::make_shared<SceneObject>(*o);
            c->visible = vis;
            ov[id] = c;
        }
        for (auto& [id, side] : v.clipSides) {
            SceneObjectPtr o = ov.count(id) ? ov[id] : m_doc->objectPtr(id);
            auto* p = o ? o->as<PlaneData>() : nullptr;
            if (!p || int(p->clip) == side) continue;
            auto c = std::make_shared<SceneObject>(*o);
            c->asMut<PlaneData>()->clip = ClipSide(side);
            ov[id] = c;
        }
        SnapshotPtr snap = buildSnapshotNow(v.revisionRef, &ov);
        const double dpr = vp->window() ? vp->window()->effectiveDevicePixelRatio() : 1.0;
        int id = vp->requestCapture(v.camera, QSize(int(76 * dpr * 2), int(50 * dpr * 2)), 12, false, snap);
        m_thumbRequests[id] = v.id;
    }
}

void AppController::onCapture(int pane, int id, const QImage& img) {
    Q_UNUSED(pane);
    if (auto it = m_thumbRequests.find(id); it != m_thumbRequests.end()) {
        uint64_t viewId = it->second;
        m_thumbRequests.erase(it);
        QImage scaled = img.isNull() ? img : img.scaled(img.size() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        ThumbnailProvider::instance()->put(m_views.thumbKey(viewId), scaled);
        m_views.thumbnailUpdated(viewId);
        return;
    }
    if (auto it = m_exportRequests.find(id); it != m_exportRequests.end()) {
        ExportJob job = it->second;
        m_exportRequests.erase(it);
        QImage out = img;
        if (job.overlays && m_snap && !out.isNull()) {
            // labels are drawn by the UI layer on screen; burn them into the export here
            if (ViewportItem* vp = viewport(m_activePane)) paintOverlayLabels(out, *m_snap, vp->camera());
        }
        if (out.isNull()) {
            const QString msg = tr("The GPU could not finish the image for %1. Try a smaller size or the path tracer.").arg(job.path);
            emit imageExported(job.path, false, msg);
            emit notify(msg, QStringLiteral("error"));
            setStatus(QStringLiteral("Ready"), msg);
            return;
        }
        bool ok = savePngImage(out, job.path);
        setStatus(QStringLiteral("Ready"), ok ? tr("Image exported: %1").arg(job.path) : tr("Could not write %1").arg(job.path));
        emit imageExported(job.path, ok, ok ? tr("Saved %1 (%2\u00D7%3)").arg(job.path).arg(out.width()).arg(out.height()) : tr("Could not write %1").arg(job.path));
        emit notify(ok ? tr("Image exported: %1").arg(job.path) : tr("Image export failed: %1").arg(job.path), ok ? QStringLiteral("info") : QStringLiteral("error"));
    }
}

// ============================================================================ path tracing (viewport)
bool AppController::pathTracing() const {
    const RenderSettings& r = m_pendingRender ? *m_pendingRender : m_doc->render;
    return r.lighting == LightingModel::PathTraced;
}

void AppController::restartPathTrace() {
    if (!pathTracing() || !m_snap) {
        if (m_pathTracer->running() || m_ptSamples) {
            m_pathTracer->stop();
            m_ptSamples = 0;
            m_ptUrl.clear();
            emit pathTraceChanged();
        }
        return;
    }
    ViewportItem* vp = viewport(m_activePane);
    if (!vp || vp->width() < 8 || vp->height() < 8) return;
    const RenderSettings& r = m_pendingRender ? *m_pendingRender : m_doc->render;
    const PathTraceSettings s = pathTraceSettings(r);
    // CUDA traces the preview at full device-pixel resolution; the CPU traces at logical
    // resolution to stay interactive (stills always use the full export resolution)
    const double dpr = vp->window() ? vp->window()->effectiveDevicePixelRatio() : 1.0;
    const double scale = (s.useGpu && ptcuda::device().available) ? dpr : 1.0;
    QSize size(int(std::lround(vp->width() * scale)), int(std::lround(vp->height() * scale)));
    m_pathTracer->start(m_activePane == 1 && m_compareSnap ? m_compareSnap : m_snap, vp->camera(), size, s);
    m_ptSamples = 0;
    m_ptTarget = s.samples;
    emit pathTraceChanged();
}

} // namespace forma
