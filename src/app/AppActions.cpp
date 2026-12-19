// Action registry, tools (measure / section / annotate / transform), delete with
// impact preview, structure operations, background relaxation, revisions,
// comparison and scale drill-down.
#include "AppController.h"
#include "core/Elements.h"
#include "render/ViewportItem.h"
#include "science/ChemRDKit.h"
#include "science/Chemistry.h"
#include "science/Crystal.h"
#include "science/Geometry.h"
#include "science/Nucleus.h"
#include "science/Orbital.h"
#include "science/Samples.h"
#include <QGuiApplication>
#include <QLocale>

namespace forma {

// ============================================================================ action registry
void AppController::buildActions() {
    m_actions.clear();
    auto add = [this](QString id, QString text, QString shortcut, QString cat, std::function<void()> run, std::function<bool()> enabled = {},
                      std::function<bool()> checked = {}, QString icon = {}) {
        m_actions.push_back({id, text, shortcut, cat, icon, std::move(run), std::move(enabled), std::move(checked)});
    };
    auto always = [] { return true; };
    auto hasStructure = [this] { return !m_doc->objectsOfKind(ObjectKind::Structure).empty(); };
    auto hasMolecule = [this] {
        for (ObjectId id : m_doc->objectsOfKind(ObjectKind::Structure))
            if (const Structure* s = m_doc->structure(id); s && !s->crystal) return true;
        return false;
    };
    auto hasCrystal = [this] {
        for (ObjectId id : m_doc->objectsOfKind(ObjectKind::Structure))
            if (const Structure* s = m_doc->structure(id); s && s->crystal) return true;
        return false;
    };
    auto hasSelection = [this] { return !m_sel.empty(); };
    auto hasAtoms = [this] { return m_sel.atomCount() > 0; };
    // File
    add("file.new", tr("New"), "Ctrl+N", tr("File"), [this] { emit requestDialog(QStringLiteral("new")); });
    add("file.open", tr("Open\u2026"), "Ctrl+O", tr("File"), [this] { emit requestDialog(QStringLiteral("open")); });
    add("file.save", tr("Save"), "Ctrl+S", tr("File"), [this] { save(); });
    add("file.saveAs", tr("Save As\u2026"), "Ctrl+Shift+S", tr("File"), [this] { emit requestDialog(QStringLiteral("saveAs")); });
    add("file.import", tr("Import structure\u2026"), "Ctrl+I", tr("File"), [this] { emit requestDialog(QStringLiteral("import")); });
    add("file.smiles", tr("New molecule from SMILES\u2026"), "Ctrl+Shift+N", tr("File"), [this] { emit requestDialog(QStringLiteral("smiles")); });
    add("file.exportImage", tr("Export image\u2026"), "Ctrl+E", tr("File"), [this] { emit requestDialog(QStringLiteral("exportImage")); });
    add("file.exportStructure", tr("Export structure\u2026"), "Ctrl+Shift+E", tr("File"), [this] { emit requestDialog(QStringLiteral("exportStructure")); }, hasStructure);
    add("file.exportGlb", tr("Export 3D model (GLB)\u2026"), "", tr("File"), [this] { emit requestDialog(QStringLiteral("exportGlb")); });
    add("file.exportCube", tr("Export orbital grid (Cube)\u2026"), "", tr("File"), [this] { emit requestDialog(QStringLiteral("exportCube")); },
        [this] { return !m_doc->objectsOfKind(ObjectKind::Orbital).empty() || !m_doc->objectsOfKind(ObjectKind::Volume).empty(); });
    add("file.quit", tr("Quit"), "Ctrl+Q", tr("File"), [this] { emit requestDialog(QStringLiteral("quit")); });
    // Edit
    add("edit.undo", tr("Undo"), "Ctrl+Z", tr("Edit"), [this] { undo(); }, [this] { return canUndo() || inspectorDirty() || !m_transformMode.isEmpty(); });
    add("edit.redo", tr("Redo"), "Ctrl+Y", tr("Edit"), [this] { redo(); }, [this] { return canRedo(); });
    add("edit.redo2", tr("Redo"), "Ctrl+Shift+Z", tr("Edit"), [this] { redo(); }, [this] { return canRedo(); });
    add("edit.delete", tr("Delete\u2026"), "Delete", tr("Edit"), [this] { requestDelete(); }, hasSelection);
    add("edit.selectAll", tr("Select all atoms"), "Ctrl+A", tr("Edit"), [this] { selectAll(); }, hasStructure);
    add("edit.deselect", tr("Deselect all"), "Ctrl+Shift+A", tr("Edit"), [this] { clearSelection(); }, hasSelection);
    add("edit.apply", tr("Apply changes"), "Ctrl+Return", tr("Edit"), [this] { apply(); }, [this] { return inspectorDirty(); });
    add("edit.revert", tr("Revert changes"), "", tr("Edit"), [this] { revert(); }, [this] { return inspectorDirty(); });
    add("edit.rename", tr("Rename"), "F2", tr("Edit"), [this] { emit requestDialog(QStringLiteral("rename")); }, [this] { return m_sel.primary != kNoObject; });
    add("edit.palette", tr("Command palette\u2026"), "Ctrl+K", tr("Edit"), [this] { emit requestDialog(QStringLiteral("palette")); });
    add("edit.find", tr("Search scene"), "Ctrl+F", tr("Edit"), [this] { emit requestDialog(QStringLiteral("find")); });
    add("edit.preferences", tr("Preferences\u2026"), "Ctrl+,", tr("Edit"), [this] { emit requestDialog(QStringLiteral("preferences")); });
    // View
    auto vp = [this] { return viewport(m_activePane); };
    add("view.fit", tr("Fit all"), "F", tr("View"), [vp] { if (auto* v = vp()) v->fitAll(); });
    add("view.home", tr("Home view"), "Home", tr("View"), [vp] { if (auto* v = vp()) v->home(); });
    add("view.focus", tr("Frame selection"), "Shift+F", tr("View"), [this] { focusSelection(); }, hasSelection);
    add("view.projection", tr("Toggle perspective / orthographic"), "5", tr("View"), [vp] { if (auto* v = vp()) v->setOrthographic(!v->orthographic()); }, {},
        [vp] { auto* v = vp(); return v && v->orthographic(); });
    add("view.front", tr("Front view"), "1", tr("View"), [vp] { if (auto* v = vp()) v->snapAxis(QStringLiteral("-y")); });
    add("view.right", tr("Right view"), "3", tr("View"), [vp] { if (auto* v = vp()) v->snapAxis(QStringLiteral("+x")); });
    add("view.top", tr("Top view"), "7", tr("View"), [vp] { if (auto* v = vp()) v->snapAxis(QStringLiteral("+z")); });
    add("view.iso", tr("Isometric view"), "0", tr("View"), [vp] { if (auto* v = vp()) v->snapAxis(QStringLiteral("iso")); });
    add("view.single", tr("Single viewport"), "Ctrl+1", tr("View"), [this] { setLayout(QStringLiteral("single")); }, {}, [this] { return m_layout == QLatin1String("single"); });
    add("view.split", tr("Two viewports"), "Ctrl+2", tr("View"), [this] { setLayout(QStringLiteral("split")); }, {}, [this] { return m_layout == QLatin1String("split"); });
    add("view.triple", tr("Three viewports"), "Ctrl+3", tr("View"), [this] { setLayout(QStringLiteral("triple")); }, {}, [this] { return m_layout == QLatin1String("triple"); });
    add("view.quad", tr("Four viewports"), "Ctrl+4", tr("View"), [this] { setLayout(QStringLiteral("quad")); }, {}, [this] { return m_layout == QLatin1String("quad"); });
    add("view.docks", tr("Show side panels"), "Ctrl+Shift+H", tr("View"), [this] { setDocksVisible(!m_docksVisible); }, {}, [this] { return m_docksVisible; });
    add("view.fullscreen", tr("Full screen"), "F11", tr("View"), [this] { emit requestDialog(QStringLiteral("fullscreen")); });
    add("view.grid", tr("Ground grid"), "Shift+G", tr("View"), [this] { setGridVisible(!m_doc->render.showGrid); }, {}, [this] { return m_doc->render.showGrid; });
    add("view.labels", tr("Labels"), "L", tr("View"), [this] {
        DocumentEdit e(*m_doc, m_doc->render.showLabels ? tr("Hide labels") : tr("Show labels"));
        RenderSettings r = m_doc->render;
        r.showLabels = !r.showLabels;
        e.setRender(r);
        pushCommand(e.finish());
    }, {}, [this] { return m_doc->render.showLabels; });
    add("view.bgGraphite", tr("Graphite studio background"), "", tr("View"), [this] { setBackground(QStringLiteral("graphite")); }, {},
        [this] { return m_doc->render.background == BackgroundPreset::Graphite; });
    add("view.bgSilver", tr("Silver studio background"), "", tr("View"), [this] { setBackground(QStringLiteral("silver")); }, {},
        [this] { return m_doc->render.background == BackgroundPreset::Silver; });
    add("view.bgMidnight", tr("Midnight background"), "", tr("View"), [this] { setBackground(QStringLiteral("midnight")); }, {},
        [this] { return m_doc->render.background == BackgroundPreset::Midnight; });
    add("view.pathTraced", tr("Path-traced preview"), "", tr("View"), [this] { setLightingModel(pathTracing() ? QStringLiteral("raster") : QStringLiteral("pathtraced")); }, {},
        [this] { return pathTracing(); });
    add("view.restoreLayout", tr("Restore default layout"), "", tr("View"), [this] { restoreDefaultLayout(); });
    add("view.reducedMotion", tr("Reduce motion"), "", tr("View"), [this] { setReducedMotion(!m_reducedMotion); }, {}, [this] { return m_reducedMotion; });
    add("view.highContrast", tr("High contrast"), "", tr("View"), [this] { setHighContrast(!m_highContrast); }, {}, [this] { return m_highContrast; });
    // Tools
    add("tool.select", tr("Select tool"), "V", tr("Tools"), [this] { setTool(QStringLiteral("select")); }, {}, [this] { return m_tool == QLatin1String("select"); }, "select");
    add("tool.transform", tr("Transform tool"), "", tr("Tools"), [this] { setTool(QStringLiteral("transform")); }, {}, [this] { return m_tool == QLatin1String("transform"); }, "move");
    add("tool.grab", tr("Move selection (typed)"), "G", tr("Tools"), [this] { beginTransform(QStringLiteral("move")); }, hasAtoms);
    add("tool.rotate", tr("Rotate selection (typed)"), "R", tr("Tools"), [this] { beginTransform(QStringLiteral("rotate")); }, hasAtoms);
    add("tool.measure", tr("Measure tool"), "M", tr("Tools"), [this] { setTool(QStringLiteral("measure")); }, {}, [this] { return m_tool == QLatin1String("measure"); }, "ruler");
    add("tool.section", tr("Section tool"), "S", tr("Tools"), [this] { setTool(QStringLiteral("section")); }, hasStructure, [this] { return m_tool == QLatin1String("section"); }, "section");
    add("tool.annotate", tr("Annotate tool"), "T", tr("Tools"), [this] { setTool(QStringLiteral("annotate")); }, {}, [this] { return m_tool == QLatin1String("annotate"); }, "note");
    // Structure
    add("struct.plane111", tr("Add section plane (111)"), "", tr("Structure"), [this] { addSectionPlane(1, 1, 1); }, hasStructure);
    add("struct.plane100", tr("Add section plane (100)"), "", tr("Structure"), [this] { addSectionPlane(1, 0, 0); }, hasStructure);
    add("struct.plane110", tr("Add section plane (110)"), "", tr("Structure"), [this] { addSectionPlane(1, 1, 0); }, hasStructure);
    add("struct.measure", tr("Measure selected atoms"), "Ctrl+M", tr("Structure"), [this] { addMeasurementFromSelection(); },
        [this] { return m_sel.atomCount() >= 2 && m_sel.atomCount() <= 4; });
    add("struct.addH", tr("Add hydrogens"), "", tr("Structure"), [this] { addHydrogens(); }, hasMolecule);
    add("struct.removeH", tr("Remove hydrogens"), "", tr("Structure"), [this] { removeHydrogens(); }, hasMolecule);
    add("struct.relax", tr("Relax geometry (MMFF94)"), "Ctrl+R", tr("Structure"), [this] { relaxSelection(QStringLiteral("MMFF94")); }, hasMolecule);
    add("struct.relaxUff", tr("Relax geometry (UFF)"), "", tr("Structure"), [this] { relaxSelection(QStringLiteral("UFF")); }, hasMolecule);
    add("struct.validate", tr("Validate structure"), "", tr("Structure"), [this] { validateStructure(); }, hasStructure);
    add("struct.crop", tr("Crop crystal to sphere\u2026"), "", tr("Structure"), [this] { emit requestDialog(QStringLiteral("crop")); }, hasCrystal);
    add("struct.surface", tr("Analyze surface sites"), "", tr("Structure"), [this] { analyzeSurface(); }, hasStructure);
    add("struct.revision", tr("Capture model revision"), "", tr("Structure"), [this] { captureRevision(QString()); });
    add("struct.compareGhost", tr("Compare with revision (ghost)"), "", tr("Structure"), [this] {
        if (!m_doc->revisions.empty()) setCompare(QStringLiteral("ghost"), m_doc->revisions.front().id);
    }, [this] { return !m_doc->revisions.empty(); }, [this] { return m_compareMode == QLatin1String("ghost"); });
    add("struct.compareSide", tr("Compare side by side"), "", tr("Structure"), [this] {
        if (!m_doc->revisions.empty()) setCompare(QStringLiteral("side"), m_doc->revisions.front().id);
    }, [this] { return !m_doc->revisions.empty(); }, [this] { return m_compareMode == QLatin1String("side"); });
    add("struct.compareOff", tr("Stop comparing"), "", tr("Structure"), [this] { setCompare(QStringLiteral("off"), 0); },
        [this] { return m_compareMode != QLatin1String("off"); });
    add("nav.down", tr("Drill down to atom / nucleus"), "Ctrl+Down", tr("Navigate"), [this] { drillDown(); }, [this] {
        return m_sel.atomCount() == 1 || (!m_doc->objectsOfKind(ObjectKind::Orbital).empty() && m_doc->objectsOfKind(ObjectKind::Structure).empty());
    });
    add("nav.up", tr("Up one scale level"), "Ctrl+Up", tr("Navigate"), [this] { navigateBreadcrumb(int(m_levels.size()) - 1); }, [this] { return !m_levels.empty(); });
    add("job.cancel", tr("Cancel background job"), "", tr("Jobs"), [this] { cancelJobs(); }, [this] { return m_jobs.busy(); });
    // Help
    add("help.shortcuts", tr("Keyboard shortcuts"), "F1", tr("Help"), [this] { emit requestDialog(QStringLiteral("shortcuts")); });
    add("help.guide", tr("User guide"), "", tr("Help"), [this] { emit requestDialog(QStringLiteral("guide")); });
    add("help.notices", tr("Third-party notices"), "", tr("Help"), [this] { emit requestDialog(QStringLiteral("notices")); });
    add("help.updates", tr("Check for updates\u2026"), "", tr("Help"), [this] { m_updater->check(true); emit requestDialog(QStringLiteral("update")); },
        [this] { return m_updater->configured(); });
    add("help.about", tr("About FORMA"), "", tr("Help"), [this] { emit requestDialog(QStringLiteral("about")); });
    Q_UNUSED(always);
    m_actionIndex.clear();
    for (size_t i = 0; i < m_actions.size(); ++i) m_actionIndex[m_actions[i].id] = i;
}

QVariantList AppController::actions() const {
    QVariantList out;
    for (const ActionDef& a : m_actions) {
        QVariantMap m;
        m["id"] = a.id;
        m["text"] = a.text;
        m["shortcut"] = a.shortcut;
        m["category"] = a.category;
        m["icon"] = a.icon;
        m["enabled"] = !a.enabled || a.enabled();
        m["checkable"] = bool(a.checked);
        m["checked"] = a.checked ? a.checked() : false;
        out.append(m);
    }
    return out;
}

bool AppController::actionEnabled(const QString& id) const {
    auto it = m_actionIndex.find(id);
    if (it == m_actionIndex.end()) return false;
    const ActionDef& a = m_actions[it->second];
    return !a.enabled || a.enabled();
}

void AppController::trigger(const QString& id) {
    auto it = m_actionIndex.find(id);
    if (it == m_actionIndex.end()) return;
    const ActionDef& a = m_actions[it->second];
    if (a.enabled && !a.enabled()) return;
    a.run();
    emit actionsChanged();
}

QVariantList AppController::samples() const {
    QVariantList out;
    for (const SampleInfo& s : sampleCatalog())
        out.append(QVariantMap{{"key", s.key}, {"title", s.title}, {"subtitle", s.subtitle}, {"category", s.category}, {"attribution", s.attribution}});
    return out;
}

// ============================================================================ tools
void AppController::setTool(const QString& t) {
    if (t == m_tool) return;
    cancelTransform();
    m_measureRefs.clear();
    m_tool = t;
    for (auto& [p, vp] : m_viewports)
        if (vp) vp->setNavMode(t == QLatin1String("transform") ? QStringLiteral("transform") : QStringLiteral("select"));
    if (t == QLatin1String("section")) {
        // focus the existing section plane of the scene, or create one
        ObjectId plane = m_doc->firstOfKind(ObjectKind::Plane);
        if (plane) selectObject(plane);
        else addSectionPlane(1, 1, 1);
    }
    scheduleSnapshot();
    emit toolChanged();
    emit actionsChanged();
}

void AppController::setMeasureType(const QString& t) {
    m_measureType = t;
    if (m_tool != QLatin1String("measure")) setTool(QStringLiteral("measure"));
    emit toolChanged();
}

QString AppController::toolHint() const {
    if (!m_transformMode.isEmpty()) return QString();
    if (m_tool == QLatin1String("measure")) {
        const QString what = m_measureType == QLatin1String("distance") ? tr("2 atoms") : m_measureType == QLatin1String("angle") ? tr("3 atoms")
                           : m_measureType == QLatin1String("dihedral") ? tr("4 atoms") : tr("2\u20134 atoms");
        return tr("Measure: pick %1 (%2 picked) \u00B7 Enter adds \u00B7 Esc cancels").arg(what).arg(m_measureRefs.size());
    }
    if (m_tool == QLatin1String("section")) return tr("Section: click an atom to move the plane through it \u00B7 drag the handle \u00B7 Shift snaps to layers");
    if (m_tool == QLatin1String("annotate")) return tr("Annotate: click an atom or a point to add a note");
    if (m_tool == QLatin1String("transform")) return tr("Transform: drag atoms \u00B7 X/Y/Z lock an axis \u00B7 Ctrl snaps 0.1 \u00C5 \u00B7 G / R for typed input");
    return QString();
}

void AppController::finishMeasurePick() {
    if (m_measureRefs.size() < 2) return;
    MeasurementData md;
    md.refs = m_measureRefs;
    md.type = m_measureRefs.size() == 2 ? MeasureType::Distance : m_measureRefs.size() == 3 ? MeasureType::Angle : MeasureType::Dihedral;
    const Structure* st = m_doc->structure(m_measureRefs.front().structure);
    for (const AtomRef& r : m_measureRefs)
        if (r.structure != m_measureRefs.front().structure) { emit notify(tr("Measurements across different structures are not supported."), QStringLiteral("warning")); m_measureRefs.clear(); return; }
    md.minimumImage = st && st->isPeriodic();
    MeasureResult r = evaluateMeasurement(*m_doc, md);
    if (!r.ok) {
        emit notify(tr("Measurement undefined: %1").arg(r.error), QStringLiteral("warning"));
        m_measureRefs.clear();
        scheduleSnapshot();
        emit toolChanged();
        return;
    }
    if (md.type == MeasureType::Dihedral && st) md.torsionEditor = st->findBond(md.refs[1].atom, md.refs[2].atom) != nullptr;
    auto obj = std::make_shared<SceneObject>();
    obj->id = m_doc->allocateId();
    obj->kind = ObjectKind::Measurement;
    const QString base = md.type == MeasureType::Distance ? tr("Distance") : md.type == MeasureType::Angle ? tr("Angle") : tr("Torsion");
    int n = 1;
    for (ObjectId id : m_doc->objectsOfKind(ObjectKind::Measurement))
        if (m_doc->object(id)->name.startsWith(base)) ++n;
    obj->name = QStringLiteral("%1 %2").arg(base).arg(n, 2, 10, QLatin1Char('0'));
    obj->data = md;
    // parent: the "Measurements" group when present, otherwise the structure
    obj->parent = md.refs.front().structure;
    for (ObjectId g : m_doc->objectsOfKind(ObjectKind::Group))
        if (auto* gd = m_doc->object(g)->as<GroupData>(); gd && gd->icon == QLatin1String("measurements")) { obj->parent = g; break; }
    DocumentEdit e(*m_doc, tr("Add %1 (%2)").arg(obj->name, formatMeasurement(md.type, r)));
    const ObjectId id = obj->id;
    e.add(obj);
    m_measureRefs.clear();
    pushCommand(e.finish());
    Selection s;
    s.objects.insert(id);
    s.primary = id;
    m_sel = s;
    selectionTouched();
    emit toolChanged();
}

void AppController::addMeasurementFromSelection() {
    m_measureRefs.clear();
    for (auto& [sid, set] : m_sel.atoms)
        for (AtomId a : set) {
            AtomRef r;
            r.structure = sid;
            r.atom = a;
            m_measureRefs.push_back(r);
        }
    if (m_measureRefs.size() < 2 || m_measureRefs.size() > 4) {
        m_measureRefs.clear();
        emit notify(tr("Select 2, 3 or 4 atoms to measure a distance, angle or dihedral."), QStringLiteral("info"));
        return;
    }
    finishMeasurePick();
}

// ============================================================================ transform (typed + drag)
static std::pair<ObjectId, std::vector<AtomId>> selectedAtomsOfOneStructure(const Selection& sel) {
    for (auto& [sid, set] : sel.atoms)
        if (!set.empty()) return {sid, std::vector<AtomId>(set.begin(), set.end())};
    return {kNoObject, {}};
}

void AppController::beginTransform(const QString& mode) {
    auto [sid, ids] = selectedAtomsOfOneStructure(m_sel);
    if (!sid || ids.empty()) { emit notify(tr("Select atoms first, then press G (move) or R (rotate)."), QStringLiteral("info")); return; }
    if (inspectorDirty()) revert();
    m_transformMode = mode;
    m_transformAxis = mode == QLatin1String("rotate") ? QStringLiteral("z") : QString();
    m_transformText.clear();
    m_transformStructure = sid;
    emit transformChanged();
}

void AppController::transformKey(const QString& key) {
    if (m_transformMode.isEmpty()) return;
    const QString k = key.toLower();
    if (k == QLatin1String("x") || k == QLatin1String("y") || k == QLatin1String("z")) m_transformAxis = (m_transformAxis == k && m_transformMode == QLatin1String("move")) ? QString() : k;
    else if (k == QLatin1String("backspace")) m_transformText.chop(1);
    else if (k == QLatin1String("-")) m_transformText = m_transformText.startsWith(QLatin1Char('-')) ? m_transformText.mid(1) : QStringLiteral("-") + m_transformText;
    else if (k.size() == 1 && (k[0].isDigit() || k == QLatin1String(".")) && m_transformText.size() < 12) m_transformText += k;
    else return;
    updateTransformPreview();
    emit transformChanged();
}

void AppController::updateTransformPreview() {
    const Structure* base = m_doc->structure(m_transformStructure);
    if (!base) return;
    auto [sid, ids] = selectedAtomsOfOneStructure(m_sel);
    if (sid != m_transformStructure) return;
    bool ok = false;
    const double v = m_transformText.toDouble(&ok);
    m_overrides.erase(sid);
    m_previewStructure = kNoObject;
    if (!ok || v == 0) { scheduleSnapshot(); refreshInspector(); return; }
    auto s = std::make_shared<Structure>(*base);
    Vec3 axis{m_transformAxis == QLatin1String("x") ? 1.0 : 0.0, m_transformAxis == QLatin1String("y") ? 1.0 : 0.0, m_transformAxis == QLatin1String("z") ? 1.0 : 0.0};
    if (m_transformMode == QLatin1String("move")) {
        if (m_transformAxis.isEmpty()) {
            // no axis: move along the view direction's screen-right axis of the active viewport
            ViewportItem* vp = viewport(m_activePane);
            axis = vp ? vp->camera().right() : Vec3{1, 0, 0};
        }
        for (AtomId id : ids)
            if (Atom* a = s->atomMut(id)) a->pos = a->pos + axis * v;
        m_pendingText = tr("Move %n atom(s) %1 \u00C5 along %2", nullptr, int(ids.size())).arg(v, 0, 'f', 3).arg(m_transformAxis.isEmpty() ? tr("screen X") : m_transformAxis.toUpper());
    } else {
        Vec3 c;
        int n = 0;
        for (AtomId id : ids)
            if (const Atom* a = base->atom(id)) { c = c + a->pos; ++n; }
        if (n) c = c / double(n);
        const Quat q = Quat::fromAxisAngle(axis, v * kDeg);
        for (AtomId id : ids)
            if (Atom* a = s->atomMut(id)) a->pos = c + q.rotate(a->pos - c);
        m_pendingText = tr("Rotate %n atom(s) %1\u00B0 about %2", nullptr, int(ids.size())).arg(v, 0, 'f', 2).arg(m_transformAxis.toUpper());
    }
    if (s->crystal) {
        s->crystal->symmetryValid = false;
        s->crystal->symmetryNote = tr("Atoms were moved; recorded symmetry no longer verified.");
    }
    s->finalize();
    previewStructureEdit(sid, s);
    scheduleSnapshot();
    refreshInspector();
}

void AppController::commitTransform() {
    if (m_transformMode.isEmpty()) return;
    m_transformMode.clear();
    m_transformText.clear();
    m_transformAxis.clear();
    emit transformChanged();
    if (inspectorDirty()) apply();
}

void AppController::cancelTransform() {
    if (m_transformMode.isEmpty()) return;
    m_transformMode.clear();
    m_transformText.clear();
    m_transformAxis.clear();
    emit transformChanged();
    revert();
}

void AppController::onMoveDrag(quint64 object, quint32 atom, double dx, double dy, double dz, int phase) {
    if (phase == 0) {
        if (!m_sel.hasAtom(object, atom)) {
            Selection s;
            s.atoms[object].insert(atom);
            m_sel = s;
            selectionTouched();
        }
        if (inspectorDirty()) revert();
        return;
    }
    if (phase == 3) { revert(); return; }
    const Structure* base = m_doc->structure(object);
    auto it = m_sel.atoms.find(object);
    if (!base || it == m_sel.atoms.end()) return;
    Vec3 d{dx, dy, dz};
    auto s = std::make_shared<Structure>(*base);
    for (AtomId id : it->second)
        if (Atom* a = s->atomMut(id)) a->pos = a->pos + d;
    if (s->crystal) {
        s->crystal->symmetryValid = false;
        s->crystal->symmetryNote = tr("Atoms were moved; recorded symmetry no longer verified.");
    }
    s->finalize();
    previewStructureEdit(object, s);
    m_pendingText = tr("Move %n atom(s) by %1 \u00C5", nullptr, int(it->second.size())).arg(length(d), 0, 'f', 3);
    scheduleSnapshot();
    refreshInspector();
    if (phase == 2) {
        if (length(d) < 1e-9) revert();
        else apply();
    }
}

bool AppController::handleEscape() {
    if (!m_transformMode.isEmpty()) { cancelTransform(); return true; }
    if (!m_measureRefs.empty()) { m_measureRefs.clear(); scheduleSnapshot(); emit toolChanged(); return true; }
    if (m_jobs.busy()) { cancelJobs(); return true; }
    if (inspectorDirty()) { revert(); return true; }
    if (m_tool != QLatin1String("select")) { setTool(QStringLiteral("select")); return true; }
    if (!m_sel.empty()) { clearSelection(); return true; }
    return false;
}

void AppController::handleEnter() {
    if (!m_transformMode.isEmpty()) { commitTransform(); return; }
    if (m_tool == QLatin1String("measure") && m_measureRefs.size() >= 2) { finishMeasurePick(); return; }
    if (inspectorDirty()) apply();
}

// ============================================================================ delete with impact preview
void AppController::requestDelete() {
    if (m_sel.empty()) return;
    QVariantMap info;
    QStringList items, dependents;
    bool crystal = false;
    int atomCount = 0;
    for (auto& [sid, set] : m_sel.atoms) {
        const Structure* st = m_doc->structure(sid);
        if (!st || set.empty()) continue;
        crystal |= st->crystal.has_value();
        atomCount += int(set.size());
        std::vector<AtomId> ids(set.begin(), set.end());
        for (ObjectId dep : m_doc->dependentsOfAtoms(sid, ids)) dependents << m_doc->object(dep)->name;
    }
    if (atomCount) items << tr("%n atom(s)", nullptr, atomCount);
    int bondCount = int(m_sel.bondCount());
    if (bondCount) items << tr("%n bond(s)", nullptr, bondCount);
    for (ObjectId id : m_sel.objects) {
        const SceneObject* o = m_doc->object(id);
        if (!o) continue;
        items << o->name;
        for (ObjectId d : m_doc->descendants(id)) dependents << m_doc->object(d)->name;
        for (ObjectId d : m_doc->dependentsOf(id)) dependents << m_doc->object(d)->name;
    }
    dependents.removeDuplicates();
    for (const QString& i : items) dependents.removeAll(i);
    info["items"] = items;
    info["dependents"] = dependents;
    info["crystal"] = crystal;
    info["atomCount"] = atomCount;
    info["title"] = items.size() == 1 ? tr("Delete %1?").arg(items.front()) : tr("Delete %n items?", nullptr, int(items.size()));
    m_deleteInfo = info;
    emit deleteRequested(info);
}

void AppController::confirmDelete(const QString& scope) {
    if (m_sel.empty()) return;
    DocumentEdit e(*m_doc, m_deleteInfo.value(QStringLiteral("title")).toString().remove(QLatin1Char('?')));
    std::set<ObjectId> removed;
    for (ObjectId id : m_sel.objects) {
        if (!m_doc->object(id)) continue;
        for (ObjectId d : m_doc->dependentsOf(id)) { e.remove(d); removed.insert(d); }
        e.remove(id);
        removed.insert(id);
    }
    const EditScope es = scope == QLatin1String("equivalent") ? EditScope::EquivalentSites : EditScope::ThisSiteOnly;
    std::set<ObjectId> touched;
    for (auto& [sid, set] : m_sel.atoms) touched.insert(sid);
    for (auto& [sid, set] : m_sel.bonds) touched.insert(sid);
    for (ObjectId sid : touched) {
        if (removed.count(sid)) continue;
        SceneObjectPtr so = m_doc->objectPtr(sid);
        auto* sd = so ? so->as<StructureData>() : nullptr;
        if (!sd || !sd->structure) continue;
        std::shared_ptr<Structure> ns;
        std::vector<AtomId> atoms;
        if (auto it = m_sel.atoms.find(sid); it != m_sel.atoms.end()) atoms.assign(it->second.begin(), it->second.end());
        if (!atoms.empty()) {
            if (sd->structure->crystal) ns = makeVacancies(*sd->structure, atoms, es);
            else {
                ns = std::make_shared<Structure>(*sd->structure);
                ns->removeAtoms(atoms);
                ns->finalize();
            }
            std::vector<AtomId> gone;
            for (const Atom& a : sd->structure->atoms)
                if (!ns->atom(a.id)) gone.push_back(a.id);
            for (ObjectId d : m_doc->dependentsOfAtoms(sid, gone))
                if (!removed.count(d)) { e.remove(d); removed.insert(d); }
        }
        if (auto it = m_sel.bonds.find(sid); it != m_sel.bonds.end()) {
            if (!ns) ns = std::make_shared<Structure>(*sd->structure);
            for (BondId b : it->second) ns->removeBond(b);
            ns->finalize();
        }
        if (!ns) continue;
        auto copy = std::make_shared<SceneObject>(*so);
        copy->asMut<StructureData>()->structure = ns;
        e.replace(copy);
    }
    if (inspectorDirty()) clearPending();
    m_sel.clear();
    pushCommand(e.finish());
    selectionTouched();
}

// ============================================================================ structure operations
static ObjectId targetStructure(const Document& doc, const Selection& sel, bool wantMolecule) {
    auto ok = [&](ObjectId id) {
        const Structure* s = doc.structure(id);
        return s && (!wantMolecule || !s->crystal);
    };
    if (sel.primary && ok(sel.primary)) return sel.primary;
    for (auto& [sid, set] : sel.atoms)
        if (ok(sid)) return sid;
    if (sel.primary) {
        // a plane / measurement / unit cell → its structure
        const SceneObject* o = doc.object(sel.primary);
        if (o) {
            if (auto* p = o->as<PlaneData>(); p && ok(p->structure)) return p->structure;
            if (auto* u = o->as<UnitCellData>(); u && ok(u->structure)) return u->structure;
            if (auto* m = o->as<MeasurementData>(); m && !m->refs.empty() && ok(m->refs[0].structure)) return m->refs[0].structure;
            if (ok(o->parent)) return o->parent;
        }
    }
    for (ObjectId id : doc.objectsOfKind(ObjectKind::Structure))
        if (ok(id)) return id;
    return kNoObject;
}

void AppController::addSectionPlane(int h, int k, int l) {
    ObjectId sid = targetStructure(*m_doc, m_sel, false);
    const Structure* st = m_doc->structure(sid);
    if (!st) { emit notify(tr("Add or open a structure first."), QStringLiteral("info")); return; }
    PlaneData p;
    p.structure = sid;
    Miller hkl{h, k, l};
    if (st->crystal) {
        p.hkl = hkl;
        p.useMiller = true;
        p.normal = st->crystal->cell.planeNormal(hkl);
        p.anchor = st->crystal->supercell().toCartesian({0.5, 0.5, 0.5});
    } else {
        p.useMiller = false;
        p.normal = normalize(Vec3{double(h), double(k), double(l)});
        p.anchor = st->centroid();
        p.extent = PlaneExtent::Supercell;
    }
    auto obj = std::make_shared<SceneObject>();
    obj->id = m_doc->allocateId();
    obj->kind = ObjectKind::Plane;
    obj->parent = sid;
    obj->name = st->crystal ? QStringLiteral("Plane ") + hkl.text() : tr("Section plane");
    obj->data = p;
    DocumentEdit e(*m_doc, tr("Add %1").arg(obj->name));
    const ObjectId id = obj->id;
    e.add(obj);
    pushCommand(e.finish());
    Selection s;
    s.objects.insert(id);
    s.primary = id;
    m_sel = s;
    selectionTouched();
}

void AppController::relaxSelection(const QString& method) {
    ObjectId sid = targetStructure(*m_doc, m_sel, true);
    const Structure* st = m_doc->structure(sid);
    if (!st) {
        emit notify(tr("Force-field relaxation works on molecules. Periodic crystals are not supported by MMFF94 or UFF."), QStringLiteral("warning"));
        return;
    }
    if (!rdkitAvailable()) { emit notify(tr("Relaxation needs the RDKit service, which is not available in this build."), QStringLiteral("error")); return; }
    RelaxOptions opt;
    opt.method = method;
    for (const Atom& a : st->atoms)
        if (a.frozen) opt.frozen.push_back(a.id);
    // with a partial atom selection, only the selected atoms move
    if (auto it = m_sel.atoms.find(sid); it != m_sel.atoms.end() && !it->second.empty() && it->second.size() < st->atoms.size())
        for (const Atom& a : st->atoms)
            if (!it->second.count(a.id)) opt.frozen.push_back(a.id);
    auto input = std::make_shared<Structure>(*st);
    auto holder = std::make_shared<RelaxResult>();
    const uint64_t rev = m_doc->revision;
    const QString name = tr("Relaxing (%1)").arg(method);
    m_jobs.start(name, rev,
        [input, opt, holder](JobContext& ctx) -> QVariant {
            *holder = relaxStructure(*input, opt, &ctx.cancel, [&ctx](double p) { ctx.progress = p; });
            return QVariant(holder->ok);
        },
        [this, sid, holder, method](const JobResult& jr) {
            if (jr.cancelled || holder->cancelled) { setStatus(QStringLiteral("Ready"), tr("Relaxation cancelled; the model is unchanged.")); return; }
            if (jr.failed || !holder->ok || !holder->result) {
                emit notify(tr("Relaxation failed: %1").arg(jr.failed ? jr.error : holder->error), QStringLiteral("error"));
                return;
            }
            if (jr.revision != m_doc->revision) {
                emit notify(tr("The model changed while relaxing, so the result was not applied. Run Relax again."), QStringLiteral("warning"));
                return;
            }
            SceneObjectPtr so = m_doc->objectPtr(sid);
            if (!so) return;
            auto copy = std::make_shared<SceneObject>(*so);
            copy->asMut<StructureData>()->structure = holder->result;
            const QString text = tr("Relax geometry (%1): %2 \u2192 %3 %4, RMSD %5 \u00C5%6")
                                     .arg(holder->method).arg(holder->energyBefore, 0, 'f', 2).arg(holder->energyAfter, 0, 'f', 2)
                                     .arg(holder->energyUnit).arg(holder->rmsd, 0, 'f', 3)
                                     .arg(holder->converged ? QString() : tr(" (not converged)"));
            DocumentEdit e(*m_doc, text);
            e.replace(copy);
            pushCommand(e.finish());
            setStatus(QStringLiteral("Ready"), text);
            Q_UNUSED(method);
        });
    refreshStatus();
}

void AppController::cancelJobs() {
    m_jobs.cancelAll();
    setStatus(QStringLiteral("Ready"), tr("Cancelling background work\u2026"));
}

void AppController::addHydrogens() {
    ObjectId sid = targetStructure(*m_doc, m_sel, true);
    SceneObjectPtr so = m_doc->objectPtr(sid);
    auto* sd = so ? so->as<StructureData>() : nullptr;
    if (!sd || !sd->structure) return;
    int added = 0;
    QString err;
    std::shared_ptr<Structure> ns;
    if (rdkitAvailable() && !sd->structure->connectivityInferred) ns = addHydrogensRDKit(*sd->structure, &added, &err);
    if (!ns) {
        std::vector<AtomId> only;
        if (auto it = m_sel.atoms.find(sid); it != m_sel.atoms.end()) only.assign(it->second.begin(), it->second.end());
        ns = addHydrogensGeometric(*sd->structure, only, &added);
    }
    if (!ns || added == 0) { emit notify(tr("No hydrogens were needed for the current valences."), QStringLiteral("info")); return; }
    auto copy = std::make_shared<SceneObject>(*so);
    copy->asMut<StructureData>()->structure = ns;
    DocumentEdit e(*m_doc, tr("Add %n hydrogen(s)", nullptr, added));
    e.replace(copy);
    pushCommand(e.finish());
}

void AppController::removeHydrogens() {
    ObjectId sid = targetStructure(*m_doc, m_sel, true);
    SceneObjectPtr so = m_doc->objectPtr(sid);
    auto* sd = so ? so->as<StructureData>() : nullptr;
    if (!sd || !sd->structure) return;
    std::vector<AtomId> only;
    if (auto it = m_sel.atoms.find(sid); it != m_sel.atoms.end()) only.assign(it->second.begin(), it->second.end());
    int removed = 0;
    auto ns = forma::removeHydrogens(*sd->structure, only, &removed);
    if (!ns || removed == 0) { emit notify(tr("There are no hydrogens to remove."), QStringLiteral("info")); return; }
    DocumentEdit e(*m_doc, tr("Remove %n hydrogen(s)", nullptr, removed));
    std::vector<AtomId> gone;
    for (const Atom& a : sd->structure->atoms)
        if (!ns->atom(a.id)) gone.push_back(a.id);
    for (ObjectId d : m_doc->dependentsOfAtoms(sid, gone)) e.remove(d);
    auto copy = std::make_shared<SceneObject>(*so);
    copy->asMut<StructureData>()->structure = ns;
    e.replace(copy);
    pushCommand(e.finish());
}

void AppController::validateStructure() {
    ObjectId sid = targetStructure(*m_doc, m_sel, false);
    const Structure* st = m_doc->structure(sid);
    if (!st) return;
    auto issues = forma::validateStructure(*st);
    QStringList lines;
    std::set<AtomId> flagged;
    for (const ChemIssue& i : issues) {
        lines << i.text;
        flagged.insert(i.atoms.begin(), i.atoms.end());
    }
    if (rdkitAvailable() && !st->crystal && st->atoms.size() < 20000) {
        SanitizeReport r = sanitizeCheck(*st);
        for (const QString& p : r.problems) lines << tr("RDKit: %1").arg(p);
        if (r.ok && r.stereocenters) lines << tr("%n stereocentre(s) perceived from 3D coordinates", nullptr, r.stereocenters);
    }
    if (st->crystal) {
        SymmetryCheck c = verifySymmetry(*st);
        if (c.checked) lines << c.message;
    }
    if (lines.isEmpty()) {
        emit notify(tr("No problems found: valences, contacts and connectivity are consistent."), QStringLiteral("info"));
        return;
    }
    if (!flagged.empty()) {
        Selection s;
        s.atoms[sid] = flagged;
        m_sel = s;
        selectionTouched();
    }
    emit notify(lines.mid(0, 6).join(QStringLiteral("\n")) + (lines.size() > 6 ? tr("\n\u2026 and %n more", nullptr, int(lines.size() - 6)) : QString()),
                issues.empty() ? QStringLiteral("info") : QStringLiteral("warning"));
}

void AppController::cropSphere(double radius) {
    ObjectId sid = targetStructure(*m_doc, m_sel, false);
    SceneObjectPtr so = m_doc->objectPtr(sid);
    auto* sd = so ? so->as<StructureData>() : nullptr;
    if (!sd || !sd->structure || !(radius > 0)) return;
    Vec3 c = sd->structure->crystal ? sd->structure->crystal->supercell().toCartesian({0.5, 0.5, 0.5}) : sd->structure->centroid();
    if (auto it = m_sel.atoms.find(sid); it != m_sel.atoms.end() && it->second.size() == 1)
        if (const Atom* a = sd->structure->atom(*it->second.begin())) c = a->pos;
    auto ns = forma::cropSphere(*sd->structure, c, radius);
    if (!ns || ns->atoms.empty()) { emit notify(tr("The sphere contains no atoms."), QStringLiteral("warning")); return; }
    auto copy = std::make_shared<SceneObject>(*so);
    copy->asMut<StructureData>()->structure = ns;
    DocumentEdit e(*m_doc, tr("Crop to %1 \u00C5 sphere (%n atoms)", nullptr, int(ns->atoms.size())).arg(radius, 0, 'f', 1));
    e.replace(copy);
    pushCommand(e.finish());
}

void AppController::analyzeSurface() {
    ObjectId sid = targetStructure(*m_doc, m_sel, false);
    const Structure* st = m_doc->structure(sid);
    if (!st) return;
    SurfaceReport r = forma::analyzeSurface(*st);
    Selection s;
    s.atoms[sid] = std::set<AtomId>(r.surface.begin(), r.surface.end());
    if (s.atoms[sid].empty()) s.atoms.erase(sid);
    m_sel = s;
    selectionTouched();
    QStringList hist;
    for (auto& [cn, count] : r.histogram) hist << tr("CN %1: %2").arg(cn).arg(count);
    emit notify(tr("%n under-coordinated site(s) (bulk coordination %1). %2", nullptr, r.surfaceAtoms).arg(r.bulkCoordination).arg(hist.join(QStringLiteral(", "))),
                QStringLiteral("info"));
}

void AppController::captureRevision(const QString& name) {
    ModelRevision rv;
    rv.id = m_doc->nextRevisionId;
    const_cast<Document*>(m_doc.get())->nextRevisionId++;
    rv.name = name.trimmed().isEmpty() ? tr("Revision %1").arg(m_doc->revisions.size() + 1) : name.trimmed();
    rv.created = QDateTime::currentDateTimeUtc();
    for (auto& [id, o] : m_doc->objects)
        if (o->kind == ObjectKind::Structure || o->kind == ObjectKind::Orbital || o->kind == ObjectKind::Volume || o->kind == ObjectKind::Nucleus) rv.objects[id] = o;
    auto revs = m_doc->revisions;
    revs.push_back(rv);
    DocumentEdit e(*m_doc, tr("Capture revision \u201C%1\u201D").arg(rv.name));
    e.setRevisions(revs);
    pushCommand(e.finish());
    emit notify(tr("Captured model revision \u201C%1\u201D.").arg(rv.name), QStringLiteral("info"));
}

QVariantList AppController::revisions() const {
    QVariantList out;
    for (const ModelRevision& r : m_doc->revisions)
        out.append(QVariantMap{{"id", QVariant::fromValue<quint64>(r.id)}, {"name", r.name},
                               {"created", QLocale::system().toString(r.created.toLocalTime(), QLocale::ShortFormat)}});
    return out;
}

void AppController::setCompare(const QString& mode, quint64 revisionId) {
    bool found = false;
    for (auto& r : m_doc->revisions) found |= r.id == revisionId;
    m_compareMode = (mode == QLatin1String("off") || !found) ? QStringLiteral("off") : mode;
    m_compareRevision = m_compareMode == QLatin1String("off") ? 0 : revisionId;
    if (m_compareMode == QLatin1String("side")) {
        setLayout(QStringLiteral("split"));
        if (ViewportItem* a = viewport(0))
            if (ViewportItem* b = viewport(1)) b->setCamera(a->camera(), false);
    }
    scheduleSnapshot();
    emit compareChanged();
    emit panesChanged();
    emit actionsChanged();
}

// ============================================================================ scale drill-down
QVariantList AppController::breadcrumb() const {
    QVariantList out;
    for (size_t i = 0; i < m_levels.size(); ++i) out.append(QVariantMap{{"label", m_levels[i].label}, {"level", int(i)}});
    out.append(QVariantMap{{"label", m_levelLabel.isEmpty() ? m_doc->title : m_levelLabel}, {"level", int(m_levels.size())}});
    return out;
}

void AppController::drillDown() {
    std::unique_ptr<Document> next;
    QString label;
    // atom → hydrogen-like reference orbital (Slater Zeff) ; orbital scene → nucleus
    if (m_sel.atomCount() == 1) {
        auto [sid, ids] = selectedAtomsOfOneStructure(m_sel);
        const Structure* st = m_doc->structure(sid);
        const Atom* a = st ? st->atom(ids.front()) : nullptr;
        if (!a) return;
        int n = 1, l = 0;
        double zeff = a->z == 1 ? 1.0 : slaterZeff(a->z, &n, &l);
        if (a->z == 1) { n = 1; l = 0; }
        n = std::min(n, 4);
        l = std::min(l, n - 1);
        int m = l == 1 ? 0 : l == 2 ? -2 : 0;
        next = makeOrbitalStudy(n, l, m);
        // retarget the orbital to the element's outermost electron
        for (auto& [id, o] : next->objects)
            if (o->as<OrbitalData>()) {
                auto c = std::make_shared<SceneObject>(*o);
                auto* od = c->asMut<OrbitalData>();
                od->zEff = zeff;
                od->isolatedReference = a->z != 1;
                if (a->z != 1)
                    od->referenceNote = tr("Hydrogen-like reference for the outermost %1 electron with Slater Z\u2091\u2092\u2092 = %2. Qualitative: not a many-electron calculation.")
                                            .arg(elementSymbol(a->z)).arg(zeff, 0, 'f', 2);
                next->objects[id] = c;
            }
        next->title = tr("%1 atom").arg(elementName(a->z));
        next->metadata["viewTitle"] = elementName(a->z);
        next->metadata["element"] = a->z;
        next->metadata["isotopeA"] = a->isotope ? a->isotope : element(a->z).commonA;
        for (auto& [id, o] : next->objects)
            if (o->kind == ObjectKind::Group && o->parent == kNoObject && o->name == QLatin1String("Hydrogen")) {
                auto c = std::make_shared<SceneObject>(*o);
                c->name = elementName(a->z);
                next->objects[id] = c;
            }
        label = tr("%1 (%2)").arg(elementName(a->z), atomIdText(a->id));
    } else if (!m_doc->objectsOfKind(ObjectKind::Orbital).empty()) {
        int z = m_doc->metadata.value(QStringLiteral("element")).toInt(1);
        int A = m_doc->metadata.value(QStringLiteral("isotopeA")).toInt(element(z).commonA);
        if (z < 1) z = 1;
        if (A < z) A = element(z).commonA;
        next = makeNucleusStudy(z, A);
        label = tr("Nucleus %1").arg(isotopeLabel(z, A));
    } else {
        emit notify(tr("Select one atom to drill down to its orbital, then to its nucleus."), QStringLiteral("info"));
        return;
    }
    if (!next) return;
    guardPending([this, doc = std::shared_ptr<Document>(next.release()), label]() mutable {
        Level lv;
        lv.doc = std::move(m_doc);
        lv.undo = std::make_unique<UndoStack>(std::move(m_undo));
        lv.sel = m_sel;
        lv.forceDirty = m_forceDirty;
        lv.label = m_levelLabel.isEmpty() ? lv.doc->title : m_levelLabel;
        for (int p = 0; p < 4; ++p) {
            ViewportItem* v = viewport(p);
            lv.cameras.push_back(v ? v->camera() : Camera{});
        }
        m_levels.push_back(std::move(lv));
        m_undo = UndoStack();
        m_levelLabel = label;
        setDocument(std::make_unique<Document>(std::move(*doc)), true);
    });
}

void AppController::navigateBreadcrumb(int level) {
    if (level < 0 || level >= int(m_levels.size())) return;
    guardPending([this, level] {
        while (int(m_levels.size()) > level + 1) m_levels.pop_back();
        Level lv = std::move(m_levels.back());
        m_levels.pop_back();
        m_levelLabel = m_levels.empty() && lv.label == lv.doc->title ? QString() : lv.label;
        setDocument(std::move(lv.doc), !lv.forceDirty);
        m_undo = std::move(*lv.undo);
        m_sel = lv.sel;
        for (int p = 0; p < int(lv.cameras.size()); ++p)
            if (ViewportItem* v = viewport(p)) v->setCamera(lv.cameras[p], false);
        historyTouched();
        selectionTouched();
    });
}

void AppController::focusSelection() {
    ViewportItem* vp = viewport(m_activePane);
    if (!vp) return;
    Box3 b;
    for (auto& [sid, set] : m_sel.atoms)
        if (const Structure* st = m_doc->structure(sid))
            for (AtomId id : set)
                if (const Atom* a = st->atom(id)) b.add(a->pos);
    for (auto& [sid, set] : m_sel.bonds)
        if (const Structure* st = m_doc->structure(sid))
            for (BondId id : set)
                if (int bi = st->bondIndexOf(id); bi >= 0) {
                    if (const Atom* a = st->atom(st->bonds[bi].a)) b.add(a->pos);
                    b.add(st->bondEndB(st->bonds[bi]));
                }
    for (ObjectId id : m_sel.objects) {
        if (const Structure* st = m_doc->structure(id)) { Box3 sb = st->bounds(); b.add(sb.lo); b.add(sb.hi); }
        if (const SceneObject* o = m_doc->object(id)) {
            if (auto* m = o->as<MeasurementData>())
                for (const AtomRef& r : m->refs)
                    if (const Structure* st = m_doc->structure(r.structure))
                        if (const Atom* a = st->atom(r.atom)) b.add(a->pos);
            if (auto* p = o->as<PlaneData>()) b.add(p->anchor + p->normal * p->offset);
        }
    }
    if (!b.valid()) { vp->fitAll(); return; }
    vp->fitBox(b.lo.x - 1.5, b.lo.y - 1.5, b.lo.z - 1.5, b.hi.x + 1.5, b.hi.y + 1.5, b.hi.z + 1.5);
}

void AppController::setBackground(const QString& key) {
    RenderSettings r = m_doc->render;
    r.background = backgroundFromKey(key);
    if (r == m_doc->render) return;
    DocumentEdit e(*m_doc, tr("Change background"));
    e.setRender(r);
    pushCommand(e.finish());
}

void AppController::setGridVisible(bool on) {
    RenderSettings r = m_doc->render;
    r.showGrid = on;
    if (r == m_doc->render) return;
    DocumentEdit e(*m_doc, on ? tr("Show ground grid") : tr("Hide ground grid"));
    e.setRender(r);
    pushCommand(e.finish());
}

void AppController::setLightingModel(const QString& model) {
    RenderSettings r = m_doc->render;
    r.lighting = model == QLatin1String("pathtraced") ? LightingModel::PathTraced : LightingModel::Raster;
    if (r == m_doc->render) return;
    DocumentEdit e(*m_doc, r.lighting == LightingModel::PathTraced ? tr("Use path-traced lighting") : tr("Use raster lighting"));
    e.setRender(r);
    pushCommand(e.finish());
    emit pathTraceChanged();
}

// ============================================================================ preferences
void AppController::setReducedMotion(bool r) {
    if (r == m_reducedMotion) return;
    m_reducedMotion = r;
    for (auto& [p, vp] : m_viewports)
        if (vp) vp->setReducedMotion(r);
    saveSettings();
    emit prefsChanged();
    emit actionsChanged();
}

void AppController::setHighContrast(bool h) {
    if (h == m_highContrast) return;
    m_highContrast = h;
    saveSettings();
    emit prefsChanged();
    emit actionsChanged();
}

void AppController::setDocksVisible(bool v) {
    if (v == m_docksVisible) return;
    m_docksVisible = v;
    emit prefsChanged();
    emit actionsChanged();
}

} // namespace forma
