// Application controller: owns the document, undo history, selection, pending
// inspector edits and background jobs, and exposes them to the QML shell.
#pragma once
#include "SavedViewsModel.h"
#include "SceneTreeModel.h"
#include "Updater.h"
#include "core/Commands.h"
#include "core/Document.h"
#include "core/Selection.h"
#include "jobs/JobManager.h"
#include "render/GpuCalibration.h"
#include "render/GpuInfo.h"
#include "render/SceneSnapshot.h"
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace forma {

/// Write an exported PNG (keeps the image's text keys). Large images use faster compression.
bool savePngImage(const QImage& img, const QString& path);

class ViewportItem;
class PathTraceRunner;
struct PathTraceSettings;

struct ActionDef {
    QString id, text, shortcut, category, icon;
    std::function<void()> run;
    std::function<bool()> enabled;
    std::function<bool()> checked;   // empty → not checkable
};

// Draws measurement / annotation labels of a snapshot into an exported image (AppFiles.cpp).
void paintOverlayLabels(QImage& img, const SceneSnapshot& snap, const Camera& cam);

class AppController : public QObject {
    Q_OBJECT


    // document
    Q_PROPERTY(QString documentTitle READ documentTitle NOTIFY documentChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY documentChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY historyChanged)
    Q_PROPERTY(QString sceneKind READ sceneKind NOTIFY documentChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString undoText READ undoText NOTIFY historyChanged)
    Q_PROPERTY(QString redoText READ redoText NOTIFY historyChanged)
    Q_PROPERTY(QObject* tree READ tree CONSTANT)
    Q_PROPERTY(QObject* views READ views CONSTANT)
    Q_PROPERTY(QObject* jobs READ jobs CONSTANT)
    // inspector
    Q_PROPERTY(QString inspectorKind READ inspectorKind NOTIFY inspectorChanged)
    Q_PROPERTY(QString inspectorTitle READ inspectorTitle NOTIFY inspectorChanged)
    Q_PROPERTY(QVariantMap inspector READ inspector NOTIFY inspectorChanged)
    Q_PROPERTY(bool inspectorDirty READ inspectorDirty NOTIFY inspectorChanged)
    Q_PROPERTY(QString inspectorError READ inspectorError NOTIFY inspectorChanged)
    // status
    Q_PROPERTY(QVariantList statusItems READ statusItems NOTIFY statusChanged)
    Q_PROPERTY(QString statusState READ statusState NOTIFY statusChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusChanged)
    Q_PROPERTY(QString selectionText READ selectionText NOTIFY selectionChanged)
    Q_PROPERTY(int selectedAtomCount READ selectedAtomCount NOTIFY selectionChanged)
    // layout / panes
    Q_PROPERTY(QString layout READ layout WRITE setLayout NOTIFY layoutChanged)
    Q_PROPERTY(int activePane READ activePane WRITE setActivePane NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList panes READ panes NOTIFY panesChanged)
    // tools
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(QString measureType READ measureType WRITE setMeasureType NOTIFY toolChanged)
    Q_PROPERTY(int measurePicks READ measurePicks NOTIFY toolChanged)
    Q_PROPERTY(QString toolHint READ toolHint NOTIFY toolChanged)
    Q_PROPERTY(QString transformMode READ transformMode NOTIFY transformChanged)
    Q_PROPERTY(QString transformAxis READ transformAxis NOTIFY transformChanged)
    Q_PROPERTY(QString transformText READ transformText NOTIFY transformChanged)
    // catalog / navigation
    Q_PROPERTY(QVariantList actions READ actions NOTIFY actionsChanged)
    Q_PROPERTY(QVariantList samples READ samples CONSTANT)
    Q_PROPERTY(QStringList recentFiles READ recentFiles NOTIFY recentChanged)
    Q_PROPERTY(QVariantList breadcrumb READ breadcrumb NOTIFY documentChanged)
    Q_PROPERTY(QVariantList revisions READ revisions NOTIFY documentChanged)
    Q_PROPERTY(QString compareMode READ compareMode NOTIFY compareChanged)
    Q_PROPERTY(quint64 compareRevision READ compareRevision NOTIFY compareChanged)
    Q_PROPERTY(QVariantList recoveryItems READ recoveryItems NOTIFY recoveryChanged)
    // preferences
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY prefsChanged)
    Q_PROPERTY(bool highContrast READ highContrast WRITE setHighContrast NOTIFY prefsChanged)
    Q_PROPERTY(bool docksVisible READ docksVisible WRITE setDocksVisible NOTIFY prefsChanged)
    Q_PROPERTY(bool showGrid READ showGrid NOTIFY documentChanged)
    Q_PROPERTY(QString background READ background NOTIFY documentChanged)
    Q_PROPERTY(bool pathTracing READ pathTracing NOTIFY pathTraceChanged)
    Q_PROPERTY(int pathTraceSamples READ pathTraceSamples NOTIFY pathTraceChanged)
    Q_PROPERTY(int pathTraceTarget READ pathTraceTarget NOTIFY pathTraceChanged)
    Q_PROPERTY(QString pathTraceUrl READ pathTraceUrl NOTIFY pathTraceChanged)
    Q_PROPERTY(QString pathTraceDevice READ pathTraceDevice NOTIFY pathTraceChanged)
    // graphics: detected GPU, quality tier, dynamic resolution, path-tracing device, export limits
    Q_PROPERTY(QVariantMap graphics READ graphics NOTIFY graphicsChanged)
    Q_PROPERTY(QString qualityMode READ qualityMode WRITE setQualityMode NOTIFY graphicsChanged)
    Q_PROPERTY(bool dynamicResolution READ dynamicResolution WRITE setDynamicResolution NOTIFY graphicsChanged)
    Q_PROPERTY(bool pathTraceGpu READ pathTraceGpu WRITE setPathTraceGpu NOTIFY graphicsChanged)
    Q_PROPERTY(QString graphicsAdapter READ graphicsAdapter WRITE setGraphicsAdapter NOTIFY graphicsChanged)
    Q_PROPERTY(QString rdkitVersion READ rdkitVersion CONSTANT)
    Q_PROPERTY(QString gemmiVersion READ gemmiVersion CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)

public:
    explicit AppController(QObject* parent = nullptr);
    ~AppController() override;
    static AppController* instance();
    static AppController* create(QQmlEngine*, QJSEngine*);

    // ------------------------------------------------------------- accessors
    QString documentTitle() const { return m_doc->title; }
    QString filePath() const { return m_doc->filePath; }
    bool dirty() const { return !m_undo.isClean() || m_forceDirty; }
    QString sceneKind() const { return m_doc->sceneKind; }
    bool canUndo() const { return m_undo.canUndo(); }
    bool canRedo() const { return m_undo.canRedo(); }
    QString undoText() const { return m_undo.undoText(); }
    QString redoText() const { return m_undo.redoText(); }
    QObject* tree() { return &m_tree; }
    QObject* views() { return &m_views; }
    QObject* jobs() { return &m_jobs; }
    JobManager& jobManager() { return m_jobs; }
    Updater* updater() const { return m_updater; }
    QString inspectorKind() const { return m_inspectorKind; }
    QString inspectorTitle() const { return m_inspectorTitle; }
    QVariantMap inspector() const { return m_inspector; }
    bool inspectorDirty() const { return !m_overrides.empty() || m_pendingRender.has_value(); }
    QString inspectorError() const { return m_inspectorError; }
    QVariantList statusItems() const { return m_statusItems; }
    QString statusState() const { return m_statusState; }
    QString statusMessage() const { return m_statusMessage; }
    QString selectionText() const;
    int selectedAtomCount() const { return int(m_sel.atomCount()); }
    QString layout() const { return m_layout; }
    void setLayout(const QString& l);
    int activePane() const { return m_activePane; }
    void setActivePane(int i);
    QVariantList panes() const;
    QString tool() const { return m_tool; }
    void setTool(const QString& t);
    QString measureType() const { return m_measureType; }
    void setMeasureType(const QString& t);
    int measurePicks() const { return int(m_measureRefs.size()); }
    QString toolHint() const;
    QString transformMode() const { return m_transformMode; }
    QString transformAxis() const { return m_transformAxis; }
    QString transformText() const { return m_transformText; }
    QVariantList actions() const;
    QVariantList samples() const;
    QStringList recentFiles() const { return m_recent; }
    QVariantList breadcrumb() const;
    QVariantList revisions() const;
    QString compareMode() const { return m_compareMode; }
    quint64 compareRevision() const { return m_compareRevision; }
    QVariantList recoveryItems() const { return m_recoveryItems; }
    bool reducedMotion() const { return m_reducedMotion; }
    void setReducedMotion(bool r);
    bool highContrast() const { return m_highContrast; }
    void setHighContrast(bool h);
    bool docksVisible() const { return m_docksVisible; }
    void setDocksVisible(bool v);
    bool showGrid() const { return m_doc->render.showGrid; }
    QString background() const { return backgroundKey(m_doc->render.background); }
    bool pathTracing() const;
    int pathTraceSamples() const { return m_ptSamples; }
    int pathTraceTarget() const { return m_ptTarget; }
    QString pathTraceUrl() const { return m_ptUrl; }
    QString pathTraceDevice() const;
    QVariantMap graphics() const;
    QString qualityMode() const { return m_qualityMode; }
    void setQualityMode(const QString& mode);
    bool dynamicResolution() const { return m_dynamicResolution; }
    void setDynamicResolution(bool on);
    bool pathTraceGpu() const { return m_ptGpu; }
    void setPathTraceGpu(bool on);
    /// "auto" or the GpuAdapter::key() to render on; saved, and applied when FORMA next starts.
    QString graphicsAdapter() const { return m_adapterSetting; }
    void setGraphicsAdapter(const QString& key);
    /// Measure the current GPU again (GpuCalibration) on a worker thread and apply the result.
    Q_INVOKABLE void measureGpu();
    bool canMeasureGpu() const;
    bool measuringGpu() const { return m_calibrating; }
    /// Re-read renderDevice() (what QRhi actually renders on); viewports call this when their backend
    /// is known. The adapter, its measurement and the automatic tier follow the actual device.
    void onRenderDeviceReported();
    /// Cached measurement for an adapter + backend (empty when the driver or backend changed).
    static GpuCalibration savedCalibration(const GpuAdapter& a, const QString& backend);
    static void saveCalibration(const GpuCalibration& c);
    /// GPU detection and the automatic quality tier; called by main() before the window exists.
    /// `sessionTier` (from --quality) overrides the saved choice for this session only; `backend`
    /// is the graphics API in use ("vulkan", "d3d12", "d3d11", "opengl", "d3d12-warp").
    void initGraphics(const QString& sessionTier, bool automation, const QString& backend = {});
    GpuTier effectiveTier() const;
    /// Largest raster / path-traced export on this machine (pixels per side, and total pixels).
    QSize maxExportSize(bool pathTraced) const;
    qint64 maxExportPixels(bool pathTraced, bool* limitedBySpeed = nullptr) const;
    /// Path-trace settings for this machine (device, bounces) on top of the document's render settings.
    PathTraceSettings pathTraceSettings(const RenderSettings& r) const;
    QString rdkitVersion() const;
    QString gemmiVersion() const;
    QString qtVersion() const;
    QString version() const;

    const Document& document() const { return *m_doc; }
    int historyIndex() const { return m_undo.index(); }
    int historyCount() const { return m_undo.count(); }
    const Selection& selection() const { return m_sel; }
    SnapshotPtr snapshot() const { return m_snap; }
    ViewportItem* viewport(int pane) const;
    /// Replace the document (takes ownership). Clears history and selection.
    void setDocument(std::unique_ptr<Document> doc, bool clean = true);
    /// Push one undoable command (applies it).
    void pushCommand(std::unique_ptr<Command> cmd);
    /// Snapshot built synchronously with the current state (tests, captures).
    SnapshotPtr buildSnapshotNow(uint64_t revisionOverride = 0, const std::unordered_map<ObjectId, SceneObjectPtr>* extraOverrides = nullptr, int quality = 1) const;
    /// Wait until no rebuild/capture work is queued (tests / CLI screenshot mode).
    bool settled() const;
    void setRecoveryEnabled(bool e) { m_recoveryEnabled = e; }
    /// Called once the UI is up: enables autosave/recovery and scans for crash-recovery files.
    void startSession(bool recovery);

    // ------------------------------------------------------------- QML API
    Q_INVOKABLE void registerViewport(QObject* item, int pane);
    Q_INVOKABLE void unregisterViewport(QObject* item);
    Q_INVOKABLE void trigger(const QString& actionId);
    Q_INVOKABLE bool actionEnabled(const QString& actionId) const;
    Q_INVOKABLE void openSample(const QString& key);
    Q_INVOKABLE void newDocument();
    Q_INVOKABLE bool openFile(const QString& pathOrUrl);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QString& pathOrUrl);
    Q_INVOKABLE bool importFile(const QString& pathOrUrl, bool intoCurrent);
    Q_INVOKABLE bool exportStructure(const QString& pathOrUrl);
    Q_INVOKABLE bool exportGlbFile(const QString& pathOrUrl);
    Q_INVOKABLE bool exportCube(const QString& pathOrUrl);
    /// mode: "viewport" | "4k" | "custom"; renderer: "raster" | "pathtraced"
    Q_INVOKABLE void exportImage(const QString& pathOrUrl, const QString& mode, int width, int height, bool transparent,
                                 bool overlays, const QString& renderer, int samples);
    Q_INVOKABLE void importSmiles(const QString& smiles, bool newDocument);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // tree
    Q_INVOKABLE void selectRow(int row, int modifiers);
    Q_INVOKABLE void toggleExpanded(int row);
    Q_INVOKABLE void toggleVisible(int row);
    Q_INVOKABLE void renameRow(int row, const QString& name);
    Q_INVOKABLE void setTreeFilter(const QString& text);
    Q_INVOKABLE void selectObject(quint64 id, int modifiers = 0);
    /// Select one atom of a structure (Shift adds, Ctrl toggles) — used by automation and the CLI.
    Q_INVOKABLE void selectAtom(quint64 structure, quint32 atom, int modifiers = 0);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectAll();

    // inspector
    /// Edit an inspector field. Immediate kinds commit when `commit` is true (sliders pass false while dragging);
    /// pending kinds (torsion, atom and crystal-geometry edits) wait for Apply.
    Q_INVOKABLE void setField(const QString& key, const QVariant& value, bool commit = true);
    Q_INVOKABLE void commitField();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void revert();
    Q_INVOKABLE void resolvePending(const QString& choice);   // "apply" | "revert" | "stay"
    Q_INVOKABLE QVariantList elementChoices() const;

    // saved views
    Q_INVOKABLE void applyView(int index);
    Q_INVOKABLE void addView();
    Q_INVOKABLE void updateView(int index);
    Q_INVOKABLE void renameView(int index, const QString& name);
    Q_INVOKABLE void duplicateView(int index);
    Q_INVOKABLE void deleteView(int index);
    Q_INVOKABLE void moveView(int index, int delta);

    // editing
    Q_INVOKABLE void requestDelete();
    Q_INVOKABLE void confirmDelete(const QString& scope);
    Q_INVOKABLE void addSectionPlane(int h, int k, int l);
    Q_INVOKABLE void addMeasurementFromSelection();
    Q_INVOKABLE void relaxSelection(const QString& method);
    Q_INVOKABLE void cancelJobs();
    Q_INVOKABLE void addHydrogens();
    Q_INVOKABLE void removeHydrogens();
    Q_INVOKABLE void validateStructure();
    Q_INVOKABLE void cropSphere(double radius);
    Q_INVOKABLE void analyzeSurface();
    Q_INVOKABLE void captureRevision(const QString& name);
    Q_INVOKABLE void setCompare(const QString& mode, quint64 revisionId);
    Q_INVOKABLE void drillDown();
    Q_INVOKABLE void navigateBreadcrumb(int level);
    Q_INVOKABLE void focusSelection();
    Q_INVOKABLE void setBackground(const QString& key);
    Q_INVOKABLE void setGridVisible(bool on);
    Q_INVOKABLE void setLightingModel(const QString& model);

    // transform typed input (G / R then X/Y/Z, number, Enter)
    Q_INVOKABLE void beginTransform(const QString& mode);
    Q_INVOKABLE void transformKey(const QString& key);
    Q_INVOKABLE void commitTransform();
    Q_INVOKABLE void cancelTransform();
    Q_INVOKABLE bool handleEscape();
    Q_INVOKABLE void handleEnter();

    // recovery
    Q_INVOKABLE void recover(int index);
    Q_INVOKABLE void discardRecovery();
    Q_INVOKABLE void restoreDefaultLayout();
    Q_INVOKABLE QString fileUrlToPath(const QString& url) const;
    Q_INVOKABLE QString suggestedFileName(const QString& extension) const;

signals:
    void documentChanged();
    void historyChanged();
    void inspectorChanged();
    void statusChanged();
    void selectionChanged();
    void layoutChanged();
    void panesChanged();
    void toolChanged();
    void transformChanged();
    void actionsChanged();
    void recentChanged();
    void compareChanged();
    void recoveryChanged();
    void prefsChanged();
    void pathTraceChanged();
    void graphicsChanged();
    void snapshotChanged();
    void pendingPrompt(const QString& message);
    void deleteRequested(const QVariantMap& info);
    void notify(const QString& message, const QString& kind);   // kind: info | warning | error
    void requestDialog(const QString& name);                     // QML opens the named dialog
    void imageExported(const QString& path, bool ok, const QString& message);
    void defaultLayoutRequested();

private:
    Updater* m_updater = nullptr;   // update check and self-update (QML singleton "Updater")
    friend class SceneTreeModel;
    friend class SavedViewsModel;
    // core plumbing
    void buildActions();
    void historyTouched();
    void scheduleSnapshot();
    void rebuildSnapshot();
    void refreshInspector();
    void refreshStatus();
    void setStatus(const QString& state, const QString& msg);
    void selectionTouched();
    void applySelection(const Selection& s);
    bool guardPending(std::function<void()> continuation);
    void setupPaneCameras();
    void renderThumbnails(int onlyIndex = -1);
    void onCapture(int pane, int id, const QImage& img);
    void addRecent(const QString& path);
    void autosave();
    void scanRecovery();
    void clearRecoveryFile();
    void loadSettings();
    void saveSettings();

    // inspector helpers
    SceneObjectPtr current(ObjectId id) const;     // override or committed
    void setOverride(SceneObjectPtr o);
    QVariantMap readPlane(const SceneObject& o) const;
    QVariantMap readTorsion(const SceneObject& o) const;
    QVariantMap readMeasurement(const SceneObject& o) const;
    QVariantMap readOrbital(const SceneObject& o) const;
    QVariantMap readStructure(const SceneObject& o) const;
    QVariantMap readAtoms() const;
    QVariantMap readRender() const;
    QVariantMap readGeneric(const SceneObject& o) const;
    bool writeField(const QString& key, const QVariant& v);
    void previewTorsion(ObjectId measId, double angle);
    void previewStructureEdit(ObjectId sid, std::shared_ptr<Structure> s);
    void previewTorsionPending();
    void previewAtomPending();
    void previewStructurePending(ObjectId sid);
    void clearPending();
    bool mutateObject(ObjectId id, const std::function<bool(SceneObject&)>& f);
    RenderSettings& pendingRender();
    bool pendingKind() const;

    // viewport events
    void onPicked(int pane, int kind, quint64 object, quint32 atom, quint32 bond, int modifiers, bool doubleClick);
    void onBoxSelected(const QVariantList& atoms, int modifiers);
    void onPlaneDrag(quint64 plane, double offset, int phase);
    void onTorsionDrag(quint64 meas, double angle, int phase);
    void onMoveDrag(quint64 object, quint32 atom, double dx, double dy, double dz, int phase);
    void updateTransformPreview();
    void finishMeasurePick();

    // navigation stack (scale drill-down)
    struct Level {
        std::unique_ptr<Document> doc;
        std::unique_ptr<UndoStack> undo;
        Selection sel;
        std::vector<Camera> cameras;
        QString label;
        bool forceDirty = false;
    };

    std::unique_ptr<Document> m_doc;
    UndoStack m_undo;
    Selection m_sel;
    bool m_forceDirty = false;
    std::vector<Level> m_levels;              // parents of the current document
    QString m_levelLabel;

    SceneTreeModel m_tree;
    SavedViewsModel m_views;
    JobManager m_jobs;

    std::map<int, QPointer<ViewportItem>> m_viewports;
    SnapshotPtr m_snap, m_compareSnap;
    bool m_snapPending = false;
    QString m_layout = QStringLiteral("single");
    int m_activePane = 0;
    int m_activeView = -1;

    // pending inspector edit
    std::unordered_map<ObjectId, SceneObjectPtr> m_overrides;
    std::optional<RenderSettings> m_pendingRender;
    std::optional<TorsionGizmo> m_torsionRef;
    ObjectId m_previewStructure = kNoObject;
    std::shared_ptr<const StructureData> m_previewReference;
    QString m_inspectorKind, m_inspectorTitle, m_inspectorError;
    QVariantMap m_inspector;
    ObjectId m_inspectTarget = kNoObject;
    std::function<void()> m_pendingContinuation;
    double m_planeDragStart = 0;
    QString m_pendingText;
    bool m_pendingBlocked = false;
    struct TorsionPending { ObjectId meas = kNoObject; std::optional<double> angle; std::optional<double> bond[3]; } m_torsionPending;
    struct StructurePending { std::optional<CellParams> cell; std::optional<std::array<int, 3>> rep; } m_structurePending;
    struct AtomPending { std::optional<int> element; std::optional<Vec3> pos; QString scope = QStringLiteral("site"); } m_atomPending;

    // status
    QVariantList m_statusItems;
    QString m_statusState = QStringLiteral("Ready"), m_statusMessage;

    // tools
    QString m_tool = QStringLiteral("select");
    QString m_measureType = QStringLiteral("auto");
    std::vector<AtomRef> m_measureRefs;
    QString m_transformMode, m_transformAxis, m_transformText;
    ObjectId m_transformStructure = kNoObject;
    Vec3 m_dragDelta;

    // delete
    QVariantMap m_deleteInfo;

    // compare
    QString m_compareMode = QStringLiteral("off");
    uint64_t m_compareRevision = 0;

    // thumbnails
    std::map<int, uint64_t> m_thumbRequests;   // capture id -> view id
    uint64_t m_thumbDocStamp = 0;
    QTimer m_thumbTimer;

    // export captures
    struct ExportJob { QString path; bool overlays; };
    std::map<int, ExportJob> m_exportRequests;

    // path tracing
    std::unique_ptr<PathTraceRunner> m_pathTracer;
    int m_ptSamples = 0, m_ptTarget = 0;
    QString m_ptUrl, m_ptDevice;
    void restartPathTrace();

    // graphics
    void applyGraphicsProfile();
    void classifyAdapter();
    void loadCalibration();
    const GpuAdapter* currentAdapter() const;
    QString m_qualityMode = QStringLiteral("auto"), m_sessionTier, m_adapterSetting = QStringLiteral("auto"), m_backend;
    bool m_dynamicResolution = true, m_ptGpu = true, m_automation = false, m_calibrating = false;
    int m_adapter = -1;
    GpuClass m_autoClass;
    GpuCalibration m_calibration;
    RenderDevice m_renderDevice;
    int m_appliedTier = -1;

    // preferences / persistence
    bool m_reducedMotion = false, m_highContrast = false, m_docksVisible = true;
    QStringList m_recent;
    QVariantList m_recoveryItems;
    bool m_recoveryEnabled = true;
    QTimer m_autosaveTimer;

    std::vector<ActionDef> m_actions;
    std::map<QString, size_t> m_actionIndex;
};

} // namespace forma
