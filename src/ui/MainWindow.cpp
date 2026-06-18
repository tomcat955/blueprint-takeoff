#include "MainWindow.h"
#include "UndoCommands.h"
#include "PdfImportDialog.h"
#include "ShapePickerDialog.h"
#include "OcrCorrectionDialog.h"
#include "PriceBookEditDialog.h"
#include "KeywordListManager.h"
#include "TextStyleBar.h"
#include "../models/Page.h"
#include "../core/DimensionDetector.h"
#include "../core/CrashHandler.h"
#include "../core/PdfiumTextExtractor.h"
#include "../core/PdfBackend.h"
#include "../core/PageOrientationNormalizer.h"
#include "../core/VectorDimensionDetector.h"
#include "../test/PerformanceBenchmark.h"
#include "ParametricModelingWindow.h"
// For SplitReason enum and TextRun struct used in debug overlay

#include <QMenuBar>
#include <QMenu>
#include <QToolButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QInputDialog>
#include <QLabel>
#include <QFileInfo>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QDialog>
#include <QGroupBox>
#include <QDoubleSpinBox>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QStandardPaths>
#include <QPushButton>

// Helper to write performance logs to a file
static void perfLog(const QString& msg) {
    static QString logPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/blueprint_perf.log";
    QFile file(logPath);
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream stream(&file);
        stream << msg << "\n";
    }
}
#include <QApplication>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QTimer>
#include <QThread>
#include <QPointer>
#include <QThread>
#include <QProcess>
#include <QtConcurrent>
#include <QLineF>
#include <cmath>
#include <algorithm>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , m_blueprintView(nullptr)
    , m_pagesPanel(nullptr)
    , m_itemsPanel(nullptr)
    , m_propertiesDock(nullptr)
    , m_quoteDock(nullptr)
    , m_textSearchDock(nullptr)
    , m_mainSplitter(nullptr)
    , m_leftSplitter(nullptr)
    , m_toolBar(nullptr)
    , m_newProjectAction(nullptr)
    , m_openProjectAction(nullptr)
    , m_saveProjectAction(nullptr)
    , m_saveProjectAsAction(nullptr)
    , m_addImagePageAction(nullptr)
    , m_addPdfAction(nullptr)
    , m_importShapesAction(nullptr)
    , m_exitAction(nullptr)
    , m_undoAction(nullptr)
    , m_redoAction(nullptr)
    , m_deleteAction(nullptr)
    , m_deletePageAction(nullptr)
    , m_extractPdfTextAction(nullptr)
    , m_noneToolAction(nullptr)
    , m_calibrateAction(nullptr)
    , m_lineAction(nullptr)
    , m_polylineAction(nullptr)
    , m_toolGroup(nullptr)
    , m_undoStack(nullptr)
    , m_currentPageId()
    , m_selectedItemId(-1)
    , m_extractionManager(nullptr)
    , m_textPipeline(nullptr)
    , m_extractionStatusLabel(nullptr)
    , m_zoomTestHarness(nullptr)
{
    m_undoStack = new QUndoStack(this);
    m_extractionManager = new PdfTextExtractionManager(this);
    m_textPipeline = new PdfTextPipeline(this);
    
    // Rendered page cache uses QMap now (keeps all pages for instant switching)
    
    // Initialize debounce timer for rapid navigation
    m_highlightDebounceTimer = new QTimer(this);
    m_highlightDebounceTimer->setSingleShot(true);
    m_highlightDebounceTimer->setInterval(100);  // 100ms debounce
    m_pendingLocalIndex = -1;
    m_applyingHighlights = false;
    connect(m_highlightDebounceTimer, &QTimer::timeout, this, &MainWindow::applyPendingHighlight);
    
    setupUi();
    connectSignals();
    updateWindowTitle();
    resize(1400, 900);

    // Initialize zoom test harness after UI is set up
    m_zoomTestHarness = new ZoomTestHarness(m_blueprintView, this);

    // Load (or seed) the price book and assembly catalog. These live in
    // %APPDATA%/BlueprintTakeoff/ so the user can hand-edit JSON if needed,
    // but the Tools->Edit Price Book... dialog is the recommended path.
    {
        QString err;
        if (!m_priceBook.loadFromFile(PriceBook::userPriceBookPath(), &err)) {
            m_priceBook = PriceBook::defaultPriceBook();
            m_priceBook.saveToFile(PriceBook::userPriceBookPath());
        }
        // (assembly catalog removed — the new file-explorer assembly system
        // uses Project::assemblies() instead of a static JSON catalog.)
    }
}

MainWindow::~MainWindow()
{
    // === SAFE SHUTDOWN ===
    // Stop background workers first and wait for them to complete
    // This prevents crashes from signals being delivered after destruction
    
    // 1. Stop the text extraction pipeline
    if (m_textPipeline) {
        m_textPipeline->stop();  // Sets shutdown flag + cancels
        // Wait for any running workers to complete
        QThread::msleep(100);  // Give workers time to notice cancellation
    }
    
    // 2. Stop the extraction manager
    if (m_extractionManager) {
        m_extractionManager->cancel();
    }
    
    // 3. Stop any pending debounce timers
    if (m_highlightDebounceTimer) {
        m_highlightDebounceTimer->stop();
    }
    
    // 4. Disconnect all signals from background workers to prevent callbacks
    if (m_textPipeline) {
        disconnect(m_textPipeline, nullptr, this, nullptr);
    }
    if (m_extractionManager) {
        disconnect(m_extractionManager, nullptr, this, nullptr);
    }
    
    // 5. Clear the blueprint view's scene to prevent dangling graphics items
    if (m_blueprintView) {
        m_blueprintView->clearImage();
    }
    
    // Note: Qt automatically deletes child objects, but we need to
    // ensure workers are stopped before destruction proceeds
}

void MainWindow::setupUi()
{
    createMenuBar();
    createToolBar();
    createStatusBar();
    createCentralWidget();
    createDockWidgets();
}

void MainWindow::createMenuBar()
{
    QMenuBar* menuBar = new QMenuBar(this);
    setMenuBar(menuBar);

    // === File menu ===
    QMenu* fileMenu = menuBar->addMenu("&File");

    m_newProjectAction = new QAction("&New Project...", this);
    m_newProjectAction->setShortcut(QKeySequence::New);
    m_newProjectAction->setStatusTip("Create a new project");
    fileMenu->addAction(m_newProjectAction);

    m_openProjectAction = new QAction("&Open Project...", this);
    m_openProjectAction->setShortcut(QKeySequence::Open);
    m_openProjectAction->setStatusTip("Open an existing project file");
    fileMenu->addAction(m_openProjectAction);

    fileMenu->addSeparator();

    m_saveProjectAction = new QAction("&Save", this);
    m_saveProjectAction->setShortcut(QKeySequence::Save);
    m_saveProjectAction->setStatusTip("Save the current project");
    m_saveProjectAction->setEnabled(false);
    fileMenu->addAction(m_saveProjectAction);

    m_saveProjectAsAction = new QAction("Save &As...", this);
    m_saveProjectAsAction->setShortcut(QKeySequence::SaveAs);
    m_saveProjectAsAction->setStatusTip("Save the current project to a new file");
    m_saveProjectAsAction->setEnabled(false);
    fileMenu->addAction(m_saveProjectAsAction);

    fileMenu->addSeparator();

    m_addImagePageAction = new QAction("Add &Image Page...", this);
    m_addImagePageAction->setStatusTip("Add an image (PNG/JPG) as a new page");
    m_addImagePageAction->setEnabled(false);
    fileMenu->addAction(m_addImagePageAction);

    m_addPdfAction = new QAction("Add P&DF...", this);
    m_addPdfAction->setStatusTip("Add pages from a PDF file");
    m_addPdfAction->setEnabled(false);
    fileMenu->addAction(m_addPdfAction);

    fileMenu->addSeparator();

    m_importShapesAction = new QAction("Import Additional &Shapes...", this);
    m_importShapesAction->setStatusTip("Import additional shapes from a CSV file");
    fileMenu->addAction(m_importShapesAction);

    fileMenu->addSeparator();

    m_exitAction = new QAction("E&xit", this);
    m_exitAction->setShortcut(QKeySequence::Quit);
    m_exitAction->setStatusTip("Exit the application");
    fileMenu->addAction(m_exitAction);

    // === Edit menu ===
    QMenu* editMenu = menuBar->addMenu("&Edit");

    m_undoAction = m_undoStack->createUndoAction(this, "&Undo");
    m_undoAction->setShortcut(QKeySequence::Undo);
    editMenu->addAction(m_undoAction);

    m_redoAction = m_undoStack->createRedoAction(this, "&Redo");
    m_redoAction->setShortcut(QKeySequence::Redo);
    editMenu->addAction(m_redoAction);

    editMenu->addSeparator();

    m_deleteAction = new QAction("&Delete Item", this);
    m_deleteAction->setShortcut(QKeySequence::Delete);
    m_deleteAction->setStatusTip("Delete the selected takeoff item");
    m_deleteAction->setEnabled(false);
    editMenu->addAction(m_deleteAction);

    m_quickAssignAction = new QAction("&Quick Assign Designation...", this);
    m_quickAssignAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
    m_quickAssignAction->setStatusTip("Bulk-assign a steel designation to all selected items. (Ctrl+K)");
    m_quickAssignAction->setEnabled(false);
    connect(m_quickAssignAction, &QAction::triggered, this, [this]() {
        if (!m_itemsPanel) return;
        const QList<int> ids = m_itemsPanel->selectedMeasurementIds();
        if (ids.isEmpty()) return;
        onSetDesignationForSelected(ids);
    });
    editMenu->addAction(m_quickAssignAction);

    m_deletePageAction = new QAction("Delete &Page", this);
    m_deletePageAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Delete));
    m_deletePageAction->setStatusTip("Delete the selected page");
    editMenu->addAction(m_deletePageAction);

    editMenu->addSeparator();

    m_findTextAction = new QAction("&Find Text...", this);
    m_findTextAction->setShortcut(QKeySequence::Find);
    m_findTextAction->setStatusTip("Search for text across PDF pages");
    editMenu->addAction(m_findTextAction);
    m_deletePageAction->setEnabled(false);
    editMenu->addAction(m_deletePageAction);

    // === View menu ===
    QMenu* viewMenu = menuBar->addMenu("&View");
    
    m_rotateClockwiseAction = new QAction("Rotate Page &Clockwise", this);
    m_rotateClockwiseAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
    m_rotateClockwiseAction->setStatusTip("Rotate the current page 90° clockwise");
    m_rotateClockwiseAction->setEnabled(false);
    connect(m_rotateClockwiseAction, &QAction::triggered, this, &MainWindow::onRotatePageClockwise);
    viewMenu->addAction(m_rotateClockwiseAction);
    
    m_rotateCounterClockwiseAction = new QAction("Rotate Page Counter-Clock&wise", this);
    m_rotateCounterClockwiseAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));
    m_rotateCounterClockwiseAction->setStatusTip("Rotate the current page 90° counter-clockwise");
    m_rotateCounterClockwiseAction->setEnabled(false);
    connect(m_rotateCounterClockwiseAction, &QAction::triggered, this, &MainWindow::onRotatePageCounterClockwise);
    viewMenu->addAction(m_rotateCounterClockwiseAction);
    
    viewMenu->addSeparator();
    
    m_showOrientationDebugAction = new QAction("Orientation &ROI Debug", this);
    m_showOrientationDebugAction->setCheckable(true);
    m_showOrientationDebugAction->setChecked(false);
    m_showOrientationDebugAction->setStatusTip("Show page orientation ROI and detection results");
    connect(m_showOrientationDebugAction, &QAction::toggled, this, &MainWindow::onShowOrientationDebug);
    viewMenu->addAction(m_showOrientationDebugAction);
    
    m_enableOrientationDetectionAction = new QAction("Enable Orientation &Detection", this);
    m_enableOrientationDetectionAction->setCheckable(true);
    m_enableOrientationDetectionAction->setChecked(true);  // Enabled by default - auto-rotate on PDF load
    m_enableOrientationDetectionAction->setStatusTip("Automatically detect and correct page orientation (use PDF metadata by default)");
    connect(m_enableOrientationDetectionAction, &QAction::toggled, this, &MainWindow::onEnableOrientationDetection);
    viewMenu->addAction(m_enableOrientationDetectionAction);
    
    viewMenu->addSeparator();
    
    m_clearPageCacheAction = new QAction("Clear Page Cache && &Reload", this);
    m_clearPageCacheAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F5));
    m_clearPageCacheAction->setStatusTip("Clear all cached page renders and reload current page");
    connect(m_clearPageCacheAction, &QAction::triggered, this, &MainWindow::onClearPageCache);
    viewMenu->addAction(m_clearPageCacheAction);

    viewMenu->addSeparator();

    m_showDesignationLabelsAction = new QAction("Show Designation &Labels", this);
    m_showDesignationLabelsAction->setCheckable(true);
    m_showDesignationLabelsAction->setChecked(true);
    m_showDesignationLabelsAction->setStatusTip(
        "Show the small designation and length label drawn next to each measurement.");
    connect(m_showDesignationLabelsAction, &QAction::toggled,
            this, [this](bool on) {
                if (m_blueprintView) m_blueprintView->setShowDesignationLabels(on);
            });
    viewMenu->addAction(m_showDesignationLabelsAction);

    // === Tools menu ===
    QMenu* toolsMenu = menuBar->addMenu("&Tools");

    m_enableSnapAction = new QAction("Enable &Snap", this);
    m_enableSnapAction->setCheckable(true);
    m_enableSnapAction->setChecked(true);  // Snap enabled by default
    m_enableSnapAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    m_enableSnapAction->setStatusTip("Enable snapping to PDF drawing lines");
    toolsMenu->addAction(m_enableSnapAction);

    m_stickyToolAction = new QAction("Sticky &Tool", this);
    m_stickyToolAction->setCheckable(true);
    m_stickyToolAction->setChecked(true);  // Default ON: stay in Line/Polyline after each measurement
    m_stickyToolAction->setStatusTip("Stay in the active measurement tool after each draw "
                                     "(no auto-switch back to Pan)");
    toolsMenu->addAction(m_stickyToolAction);

    toolsMenu->addSeparator();

    m_editPriceBookAction = new QAction("&Edit Price Book...", this);
    m_editPriceBookAction->setStatusTip("Edit mesh, labor, and steel rates used for assembly quotes.");
    connect(m_editPriceBookAction, &QAction::triggered, this, [this]() {
        PriceBookEditDialog dlg(m_priceBook, this);
        if (dlg.exec() == QDialog::Accepted) {
            m_priceBook = dlg.editedPriceBook();
            updateQuoteSummary();
            updateStatusBar("Price book updated.");
        }
    });
    toolsMenu->addAction(m_editPriceBookAction);

    // Paint Mode used to live here as a Tools menu toggle. It's been replaced
    // by the always-visible "Shape:" combobox at the top of the items panel —
    // pick a shape there and every new line auto-tags with it.

    toolsMenu->addSeparator();

    m_extractPdfTextAction = new QAction("&Extract PDF Text...", this);
    m_extractPdfTextAction->setStatusTip("Extract searchable text from all PDF pages");
    m_extractPdfTextAction->setEnabled(false);
    toolsMenu->addAction(m_extractPdfTextAction);
    
    toolsMenu->addSeparator();
    
    m_manageKeywordListsAction = new QAction("Manage &Keyword Lists...", this);
    m_manageKeywordListsAction->setStatusTip("Create, edit, and manage keyword search lists");
    connect(m_manageKeywordListsAction, &QAction::triggered, this, &MainWindow::onManageKeywordLists);
    toolsMenu->addAction(m_manageKeywordListsAction);
    
    toolsMenu->addSeparator();
    
    m_parametricModelingAction = new QAction("&Parametric Modeling...", this);
    m_parametricModelingAction->setStatusTip("Open parametric modeling interface");
    connect(m_parametricModelingAction, &QAction::triggered, this, &MainWindow::onParametricModeling);
    toolsMenu->addAction(m_parametricModelingAction);
    
    toolsMenu->addSeparator();
    
    m_testHighlightAction = new QAction("&Test Highlight...", this);
    m_testHighlightAction->setStatusTip("Test PDF text search highlighting with sample text");
    connect(m_testHighlightAction, &QAction::triggered, this, &MainWindow::onTestHighlight);
    toolsMenu->addAction(m_testHighlightAction);
    
    m_runBenchmarkAction = new QAction("Run &Performance Benchmark...", this);
    m_runBenchmarkAction->setStatusTip("Run performance benchmark on current PDF");
    m_runBenchmarkAction->setEnabled(false);
    connect(m_runBenchmarkAction, &QAction::triggered, this, &MainWindow::onRunBenchmark);
    toolsMenu->addAction(m_runBenchmarkAction);

    // === Debug submenu ===
    QMenu* debugMenu = toolsMenu->addMenu("&Debug");
    
    m_enableDebugLoggingAction = new QAction("&Enable Debug Logging", this);
    m_enableDebugLoggingAction->setCheckable(true);
    m_enableDebugLoggingAction->setChecked(DebugLogger::instance().isEnabled());
    m_enableDebugLoggingAction->setStatusTip("Enable debug logging to debug.log file");
    connect(m_enableDebugLoggingAction, &QAction::toggled, this, &MainWindow::onEnableDebugLogging);
    debugMenu->addAction(m_enableDebugLoggingAction);

    m_clearDebugLogAction = new QAction("&Clear Debug Log", this);
    m_clearDebugLogAction->setStatusTip("Clear the debug.log file");
    connect(m_clearDebugLogAction, &QAction::triggered, this, &MainWindow::onClearDebugLog);
    debugMenu->addAction(m_clearDebugLogAction);

    debugMenu->addSeparator();

    m_runZoomTestAction = new QAction("Run &Zoom Tests", this);
    m_runZoomTestAction->setStatusTip("Run automated zoom functionality tests");
    connect(m_runZoomTestAction, &QAction::triggered, this, &MainWindow::onRunZoomTest);
    debugMenu->addAction(m_runZoomTestAction);
    
    debugMenu->addSeparator();
    
    m_enableDuplicateDiagAction = new QAction("Enable &Duplicate Diagnostics", this);
    m_enableDuplicateDiagAction->setCheckable(true);
    m_enableDuplicateDiagAction->setChecked(DuplicateDiagnostics::instance().isEnabled());
    m_enableDuplicateDiagAction->setStatusTip("Enable detailed duplicate detection logging");
    connect(m_enableDuplicateDiagAction, &QAction::toggled, this, &MainWindow::onEnableDuplicateDiagnostics);
    debugMenu->addAction(m_enableDuplicateDiagAction);
    
    m_generateDuplicateReportAction = new QAction("Generate Duplicate &Report...", this);
    m_generateDuplicateReportAction->setStatusTip("Generate a report of duplicate search results");
    connect(m_generateDuplicateReportAction, &QAction::triggered, this, &MainWindow::onGenerateDuplicateReport);
    debugMenu->addAction(m_generateDuplicateReportAction);
    
    debugMenu->addSeparator();
    
    m_showEmbeddedTextOverlayAction = new QAction("Show &Text Boxes Overlay", this);
    m_showEmbeddedTextOverlayAction->setCheckable(true);
    m_showEmbeddedTextOverlayAction->setChecked(false);
    m_showEmbeddedTextOverlayAction->setStatusTip("Show debug overlay of extracted text boxes (PDFium coordinates)");
    connect(m_showEmbeddedTextOverlayAction, &QAction::toggled, this, &MainWindow::onShowEmbeddedTextOverlay);
    debugMenu->addAction(m_showEmbeddedTextOverlayAction);
    
    debugMenu->addSeparator();
    
    // Debug Token Overlay submenu
    QMenu* tokenOverlayMenu = debugMenu->addMenu("Token Debug &Overlay");
    
    m_showTextTokensAction = new QAction("Show All Text &Tokens", this);
    m_showTextTokensAction->setCheckable(true);
    m_showTextTokensAction->setChecked(false);
    m_showTextTokensAction->setStatusTip("Show all text tokens with angle-based coloring (green=horiz, blue=vert, orange=rotated)");
    connect(m_showTextTokensAction, &QAction::toggled, this, &MainWindow::onShowTextTokens);
    tokenOverlayMenu->addAction(m_showTextTokensAction);
    
    m_showPathOverlayAction = new QAction("Show &Path Segments", this);
    m_showPathOverlayAction->setCheckable(true);
    m_showPathOverlayAction->setChecked(false);
    m_showPathOverlayAction->setStatusTip("Show detected line segments colored by type (green=object, orange=dim, gray=border, brown=hatch)");
    connect(m_showPathOverlayAction, &QAction::toggled, this, &MainWindow::onShowPathOverlay);
    tokenOverlayMenu->addAction(m_showPathOverlayAction);
    
    m_showVectorDimensionsAction = new QAction("Show &Vector Dimensions", this);
    m_showVectorDimensionsAction->setCheckable(true);
    m_showVectorDimensionsAction->setChecked(false);
    m_showVectorDimensionsAction->setStatusTip("Show dimension systems inferred from vector graphics (no text/OCR)");
    connect(m_showVectorDimensionsAction, &QAction::toggled, this, &MainWindow::onShowVectorDimensions);
    tokenOverlayMenu->addAction(m_showVectorDimensionsAction);
    
    m_showRailRunsAction = new QAction("Show &Rail Runs", this);
    m_showRailRunsAction->setCheckable(true);
    m_showRailRunsAction->setChecked(false);
    m_showRailRunsAction->setStatusTip("Show continuous rail runs constructed from path segments");
    connect(m_showRailRunsAction, &QAction::toggled, this, &MainWindow::onShowRailRuns);
    tokenOverlayMenu->addAction(m_showRailRunsAction);
    
    m_showDimensionTokensAction = new QAction("Show &Dimensions Only", this);
    m_showDimensionTokensAction->setCheckable(true);
    m_showDimensionTokensAction->setChecked(false);
    m_showDimensionTokensAction->setStatusTip("Show only tokens that parse as dimensions, with parsed inches label");
    connect(m_showDimensionTokensAction, &QAction::toggled, this, &MainWindow::onShowDimensionTokens);
    tokenOverlayMenu->addAction(m_showDimensionTokensAction);
    
    m_showDimensionLinksAction = new QAction("Show Dimension &Links", this);
    m_showDimensionLinksAction->setCheckable(true);
    m_showDimensionLinksAction->setChecked(false);
    m_showDimensionLinksAction->setStatusTip("Show link lines from selected dimension to candidates");
    connect(m_showDimensionLinksAction, &QAction::toggled, this, &MainWindow::onShowDimensionLinks);
    tokenOverlayMenu->addAction(m_showDimensionLinksAction);
    
    tokenOverlayMenu->addSeparator();
    
    m_showSplitBoundariesAction = new QAction("Show &Split Boundaries", this);
    m_showSplitBoundariesAction->setCheckable(true);
    m_showSplitBoundariesAction->setChecked(false);
    m_showSplitBoundariesAction->setStatusTip("Show tick marks at token split points (magenta=angle, cyan=gap, orange=jitter, red=area)");
    connect(m_showSplitBoundariesAction, &QAction::toggled, this, &MainWindow::onShowSplitBoundaries);
    tokenOverlayMenu->addAction(m_showSplitBoundariesAction);
    
    debugMenu->addSeparator();
    
    m_segmentationTuningAction = new QAction("&Segmentation Tuning...", this);
    m_segmentationTuningAction->setStatusTip("Adjust token segmentation parameters and preview results");
    connect(m_segmentationTuningAction, &QAction::triggered, this, &MainWindow::onShowSegmentationTuning);
    debugMenu->addAction(m_segmentationTuningAction);
    
    QAction* reextractEmbeddedAction = new QAction("&Re-extract Embedded Text (Current Page)", this);
    reextractEmbeddedAction->setStatusTip("Clear cached embedded text and re-extract with PDFium for current page");
    connect(reextractEmbeddedAction, &QAction::triggered, this, &MainWindow::onReextractEmbeddedText);
    debugMenu->addAction(reextractEmbeddedAction);
}

void MainWindow::createToolBar()
{
    m_toolBar = new QToolBar("Tools", this);
    m_toolBar->setMovable(false);
    addToolBar(Qt::TopToolBarArea, m_toolBar);

    // Add open button to toolbar
    m_toolBar->addAction(m_openProjectAction);
    m_toolBar->addSeparator();

    // Create action group for exclusive tool selection
    m_toolGroup = new QActionGroup(this);
    m_toolGroup->setExclusive(true);
    connect(m_toolGroup, &QActionGroup::triggered, this,
            [this](QAction*) {
                updateDrawingContextLabel();
                // Active Shape combobox filter: area tool gets MESH+PLATE,
                // every other tool gets Linear (W, HSS, etc.).
                if (m_itemsPanel && m_project.isOpen()) {
                    const Tool t = m_blueprintView ? m_blueprintView->currentTool() : Tool::None;
                    if (t == Tool::Count) {
                        m_itemsPanel->setAvailableDesignations(m_project.countDesignations());
                        m_itemsPanel->setActiveShape(m_lastCountShape);    // restore this tool's count type
                    } else if (t == Tool::Area || t == Tool::Rectangle || t == Tool::Deduct) {
                        m_itemsPanel->setAvailableDesignations(m_project.areaDesignations());
                        m_itemsPanel->setActiveShape(m_lastAreaShape);     // restore this tool's mesh
                    } else {
                        m_itemsPanel->setAvailableDesignations(m_project.linearDesignations());
                        m_itemsPanel->setActiveShape(m_lastLinearShape);   // restore this tool's angle/etc.
                    }
                }
            });

    // Pan/Select tool (no measurement)
    m_noneToolAction = new QAction("Pan/Select", this);
    m_noneToolAction->setCheckable(true);
    m_noneToolAction->setChecked(true);
    m_noneToolAction->setStatusTip("Pan/zoom, click a part to select it, Ctrl+click to select several");
    m_toolGroup->addAction(m_noneToolAction);
    m_toolBar->addAction(m_noneToolAction);

    m_toolBar->addSeparator();

    // ========== MEASURE DROPDOWN ==========
    // Create measure actions (add to tool group for exclusivity)
    m_calibrateAction = new QAction("Calibration Line", this);
    m_calibrateAction->setCheckable(true);
    m_calibrateAction->setStatusTip("Calibrate: click two points and enter the real distance");
    m_toolGroup->addAction(m_calibrateAction);

    m_lineAction = new QAction("Measure Line", this);
    m_lineAction->setCheckable(true);
    m_lineAction->setStatusTip("Measure a line: click two points");
    m_toolGroup->addAction(m_lineAction);

    m_polylineAction = new QAction("Polyline", this);
    m_polylineAction->setCheckable(true);
    m_polylineAction->setStatusTip("Measure a polyline: click points, double-click to finish");
    m_toolGroup->addAction(m_polylineAction);

    m_areaAction = new QAction("Area (Polygon)", this);
    m_areaAction->setCheckable(true);
    m_areaAction->setStatusTip("Measure an area (closed polygon): click points, "
                               "double-click to close. Use with mesh or plate.");
    m_toolGroup->addAction(m_areaAction);
    connect(m_areaAction, &QAction::triggered, this, &MainWindow::onToolArea);

    m_rectangleAction = new QAction("Area (Rectangle)", this);
    m_rectangleAction->setCheckable(true);
    m_rectangleAction->setStatusTip("Measure a rectangular area: click two opposite "
                                    "corners. Axis-aligned, ideal for mesh sheets.");
    m_toolGroup->addAction(m_rectangleAction);
    connect(m_rectangleAction, &QAction::triggered, this, &MainWindow::onToolRectangle);

    m_deductAction = new QAction("Deduct (cutout)", this);
    m_deductAction->setCheckable(true);
    m_deductAction->setStatusTip("Deduct an opening (door/window) from a material's net SF: "
                                 "set the Shape box to that material, then draw the hole.");
    m_toolGroup->addAction(m_deductAction);
    connect(m_deductAction, &QAction::triggered, this, &MainWindow::onToolDeduct);

    // Create Measure dropdown menu
    m_measureMenu = new QMenu(this);
    m_measureMenu->addAction(m_lineAction);
    m_measureMenu->addAction(m_calibrateAction);
    m_measureMenu->addAction(m_polylineAction);
    m_measureMenu->addAction(m_areaAction);
    m_measureMenu->addAction(m_rectangleAction);
    m_measureMenu->addSeparator();
    m_measureMenu->addAction(m_deductAction);

    // Create Measure button with dropdown
    m_measureButton = new QToolButton(this);
    m_measureButton->setText("Measure");
    m_measureButton->setMenu(m_measureMenu);
    m_measureButton->setPopupMode(QToolButton::InstantPopup);
    m_measureButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_toolBar->addWidget(m_measureButton);

    m_toolBar->addSeparator();

    // ========== COUNT ==========
    m_countAction = new QAction("Count", this);
    m_countAction->setCheckable(true);
    m_countAction->setStatusTip("Count tool: click to drop a tally marker per item. "
                                "Stays armed; pick a type in the Shape box.");
    m_toolGroup->addAction(m_countAction);
    connect(m_countAction, &QAction::triggered, this, &MainWindow::onToolCount);
    m_toolBar->addAction(m_countAction);

    m_toolBar->addSeparator();

    // ========== DRAW DROPDOWN (empty for now) ==========
    // ========== DRAW DROPDOWN ==========
    // Create draw actions (add to tool group for exclusivity)
    m_textAction = new QAction("Text", this);
    m_textAction->setCheckable(true);
    m_textAction->setStatusTip("Add text annotation: click to place, type to edit");
    m_toolGroup->addAction(m_textAction);

    // Create Draw dropdown menu
    m_drawMenu = new QMenu(this);
    m_drawMenu->addAction(m_textAction);

    m_drawButton = new QToolButton(this);
    m_drawButton->setText("Draw");
    m_drawButton->setMenu(m_drawMenu);
    m_drawButton->setPopupMode(QToolButton::InstantPopup);
    m_drawButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_toolBar->addWidget(m_drawButton);

    m_toolBar->addSeparator();

    // ========== PAGE NAVIGATION ==========
    m_prevPageAction = new QAction("◀ Prev", this);
    m_prevPageAction->setShortcut(QKeySequence(Qt::Key_PageUp));
    m_prevPageAction->setStatusTip("Go to the previous page");
    m_prevPageAction->setEnabled(false);
    m_toolBar->addAction(m_prevPageAction);

    m_pageIndicatorLabel = new QLabel("— / —", this);
    m_pageIndicatorLabel->setMinimumWidth(70);
    m_pageIndicatorLabel->setAlignment(Qt::AlignCenter);
    m_pageIndicatorLabel->setStyleSheet("QLabel { padding: 0 8px; }");
    m_toolBar->addWidget(m_pageIndicatorLabel);

    m_nextPageAction = new QAction("Next ▶", this);
    m_nextPageAction->setShortcut(QKeySequence(Qt::Key_PageDown));
    m_nextPageAction->setStatusTip("Go to the next page");
    m_nextPageAction->setEnabled(false);
    m_toolBar->addAction(m_nextPageAction);

    m_toolBar->addSeparator();

    // ========== ZOOM ==========
    m_zoomOutAction = new QAction("Zoom −", this);
    m_zoomOutAction->setShortcut(QKeySequence::ZoomOut);
    m_zoomOutAction->setStatusTip("Zoom out (Ctrl+-)");
    m_toolBar->addAction(m_zoomOutAction);

    m_zoomLabel = new QLabel("100%", this);
    m_zoomLabel->setMinimumWidth(54);
    m_zoomLabel->setAlignment(Qt::AlignCenter);
    m_zoomLabel->setStyleSheet("QLabel { padding: 0 6px; }");
    m_toolBar->addWidget(m_zoomLabel);

    m_zoomInAction = new QAction("Zoom +", this);
    m_zoomInAction->setShortcut(QKeySequence::ZoomIn);
    m_zoomInAction->setStatusTip("Zoom in (Ctrl+=)");
    m_toolBar->addAction(m_zoomInAction);

    m_zoom100Action = new QAction("100%", this);
    m_zoom100Action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
    m_zoom100Action->setStatusTip("Reset zoom to 100% (Ctrl+0)");
    m_toolBar->addAction(m_zoom100Action);

    m_fitWidthAction = new QAction("Fit Width", this);
    m_fitWidthAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    m_fitWidthAction->setStatusTip("Fit the page width to the view (Ctrl+1)");
    m_toolBar->addAction(m_fitWidthAction);

    m_fitPageAction = new QAction("Fit Page", this);
    m_fitPageAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    m_fitPageAction->setStatusTip("Fit the whole page in the view (Ctrl+2)");
    m_toolBar->addAction(m_fitPageAction);

    // Create the text style bar (floating toolbar)
    m_textStyleBar = new TextStyleBar(this);
    m_textStyleBar->hide();
}

void MainWindow::createStatusBar()
{
    statusBar()->showMessage("Ready. Create a new project or open an existing one.");

    // Permanent context label on the right edge: shows tool / assembly / shape.
    m_drawingContextLabel = new QLabel(this);
    m_drawingContextLabel->setStyleSheet(
        "QLabel { padding: 0 8px; color: #444; }");
    statusBar()->addPermanentWidget(m_drawingContextLabel);
    updateDrawingContextLabel();

    // Add extraction status label (initially hidden)
    m_extractionStatusLabel = new QLabel(this);
    m_extractionStatusLabel->setVisible(false);
    statusBar()->addPermanentWidget(m_extractionStatusLabel);
}

void MainWindow::updateDrawingContextLabel()
{
    if (!m_drawingContextLabel) return;

    QString toolName = "Pan/Select";
    if (m_blueprintView) {
        switch (m_blueprintView->currentTool()) {
            case Tool::None:      toolName = "Pan/Select"; break;
            case Tool::Calibrate: toolName = "Calibrate"; break;
            case Tool::Line:      toolName = "Line"; break;
            case Tool::Polyline:  toolName = "Polyline"; break;
            case Tool::Area:      toolName = "Area (Polygon)"; break;
            case Tool::Rectangle: toolName = "Area (Rectangle)"; break;
            case Tool::Text:      toolName = "Text"; break;
        }
    }

    // Show the assembly new lines will ACTUALLY route into: the tree current-item
    // (currentAssemblyId()) takes precedence, falling back to the combo — same
    // order as the routing in onMeasurementCompleted, so the label can't lie.
    QString assemblyLabel = "Standalone";
    if (m_itemsPanel) {
        int route = m_itemsPanel->currentAssemblyId();      // -1 = nothing useful selected
        if (route < 0) route = m_itemsPanel->activeAssemblyId();
        if (route > 0) {
            if (const Assembly* a = m_project.findAssembly(route)) {
                assemblyLabel = a->mark();
            }
        }
    }

    QString shapeLabel = "(none)";
    if (m_itemsPanel && !m_itemsPanel->activeShape().isEmpty()) {
        shapeLabel = m_itemsPanel->activeShape();
    }

    m_drawingContextLabel->setText(
        QString("Tool: %1   |   Drawing into: %2   |   Shape: %3")
            .arg(toolName, assemblyLabel, shapeLabel));
}

void MainWindow::createCentralWidget()
{
    m_mainSplitter = new QSplitter(Qt::Horizontal, this);

    // Left panel: Pages + Items + Bookmarks in vertical splitter
    m_leftSplitter = new QSplitter(Qt::Vertical, m_mainSplitter);
    
    // Pages panel
    m_pagesPanel = new PagesPanel(m_leftSplitter);
    m_leftSplitter->addWidget(m_pagesPanel);
    
    // Items panel (was Measurements panel)
    m_itemsPanel = new MeasurementPanel(m_leftSplitter);
    m_leftSplitter->addWidget(m_itemsPanel);
    
    // Bookmarks panel
    m_bookmarksPanel = new BookmarksPanel(m_leftSplitter);
    m_leftSplitter->addWidget(m_bookmarksPanel);
    
    // Set left splitter sizes
    m_leftSplitter->setSizes({150, 250, 200});
    
    m_mainSplitter->addWidget(m_leftSplitter);

    // Center: Blueprint view
    m_blueprintView = new BlueprintView(m_mainSplitter);
    m_mainSplitter->addWidget(m_blueprintView);

    // Set initial sizes (left panel narrower)
    m_mainSplitter->setSizes({250, 1000});

    setCentralWidget(m_mainSplitter);
}

void MainWindow::createDockWidgets()
{
    // Properties dock (right side)
    m_propertiesDock = new PropertiesDock(this);
    addDockWidget(Qt::RightDockWidgetArea, m_propertiesDock);

    // Quote dock (bottom)
    m_quoteDock = new QuoteDock(this);
    addDockWidget(Qt::BottomDockWidgetArea, m_quoteDock);

    // Text search dock (right side, below properties)
    m_textSearchDock = new TextSearchDock(this);
    addDockWidget(Qt::RightDockWidgetArea, m_textSearchDock);

    // Trade Lens dock (bottom area)
    m_tradeLensDock = new TradeLensDock(this);
    addDockWidget(Qt::BottomDockWidgetArea, m_tradeLensDock);
    
    // Token Inspector dock (right side, for debugging)
    m_tokenInspectorDock = new TokenInspectorDock(this);
    addDockWidget(Qt::RightDockWidgetArea, m_tokenInspectorDock);
    m_tokenInspectorDock->hide();  // Hidden by default
}

void MainWindow::connectSignals()
{
    // File menu actions
    connect(m_newProjectAction, &QAction::triggered, this, &MainWindow::onNewProject);
    connect(m_openProjectAction, &QAction::triggered, this, &MainWindow::onOpenProject);
    connect(m_saveProjectAction, &QAction::triggered, this, &MainWindow::onSaveProject);
    connect(m_saveProjectAsAction, &QAction::triggered, this, &MainWindow::onSaveProjectAs);

    // Page navigation
    connect(m_prevPageAction, &QAction::triggered, this, &MainWindow::onPrevPage);
    connect(m_nextPageAction, &QAction::triggered, this, &MainWindow::onNextPage);

    // Zoom
    connect(m_zoomInAction, &QAction::triggered, this, &MainWindow::onZoomIn);
    connect(m_zoomOutAction, &QAction::triggered, this, &MainWindow::onZoomOut);
    connect(m_zoom100Action, &QAction::triggered, this, &MainWindow::onZoom100);
    connect(m_fitWidthAction, &QAction::triggered, this, &MainWindow::onFitWidth);
    connect(m_fitPageAction, &QAction::triggered, this, &MainWindow::onFitPage);

    // Find text
    connect(m_findTextAction, &QAction::triggered, this, &MainWindow::onFindText);

    // Mirror BlueprintView's zoom into the toolbar label (wheel zoom etc.)
    connect(m_blueprintView, &BlueprintView::zoomChanged,
            this, [this](double){ updateZoomLabel(); });

    connect(m_addImagePageAction, &QAction::triggered, this, &MainWindow::onAddImagePage);
    connect(m_addPdfAction, &QAction::triggered, this, &MainWindow::onAddPdf);
    connect(m_importShapesAction, &QAction::triggered, this, &MainWindow::onImportShapes);
    connect(m_exitAction, &QAction::triggered, this, &MainWindow::onExit);

    // Edit menu actions
    connect(m_deleteAction, &QAction::triggered, this, &MainWindow::onDeleteItem);
    connect(m_deletePageAction, &QAction::triggered, this, &MainWindow::onDeletePage);

    // Tool actions
    connect(m_noneToolAction, &QAction::triggered, this, &MainWindow::onToolNone);
    connect(m_calibrateAction, &QAction::triggered, this, &MainWindow::onToolCalibrate);
    connect(m_lineAction, &QAction::triggered, this, &MainWindow::onToolLine);
    connect(m_polylineAction, &QAction::triggered, this, &MainWindow::onToolPolyline);
    connect(m_textAction, &QAction::triggered, this, &MainWindow::onToolText);

    // Set up text style bar for BlueprintView
    m_blueprintView->setTextStyleBar(m_textStyleBar);

    // Blueprint view signals
    connect(m_blueprintView, &BlueprintView::calibrationCompleted,
            this, &MainWindow::onCalibrationCompleted);
    connect(m_blueprintView, &BlueprintView::measurementCompleted,
            this, &MainWindow::onMeasurementCompleted);
    connect(m_blueprintView, &BlueprintView::liveMeasurementChanged,
            this, &MainWindow::onLiveMeasurementChanged);
    connect(m_blueprintView, &BlueprintView::toolCancelled,
            this, &MainWindow::onToolCancelled);
    connect(m_blueprintView, &BlueprintView::measurementClicked,
            this, &MainWindow::onMeasurementClickedInView);
    connect(m_blueprintView, &BlueprintView::measurementContextMenuRequested,
            this, &MainWindow::onMeasurementContextMenu);
    connect(m_blueprintView, &BlueprintView::canvasContextMenuRequested,
            this, &MainWindow::onCanvasContextMenu);
    connect(m_blueprintView, &BlueprintView::dimensionSuggested,
            this, &MainWindow::onDimensionSuggested);
    connect(m_blueprintView, &BlueprintView::pdfLinesReady,
            this, [this](int lineCount) {
                // Cache the detected lines for this page
                if (!m_currentPageId.isEmpty() && lineCount > 0) {
                    m_detectedLinesCache[m_currentPageId] = m_blueprintView->detectedPdfLines();
                    qDebug() << "[CACHE] Cached" << lineCount << "PDF lines for page" << m_currentPageId;
                }
            });

    // Text annotation signals
    connect(m_blueprintView, &BlueprintView::textAnnotationChanged,
            this, &MainWindow::onTextAnnotationChanged);
    connect(m_blueprintView, &BlueprintView::textAnnotationDeleted,
            this, &MainWindow::onTextAnnotationDeleted);

    // Pages panel signals
    connect(m_pagesPanel, &PagesPanel::pageSelected,
            this, &MainWindow::onPageSelected);
    connect(m_pagesPanel, &PagesPanel::pageDeleteRequested,
            this, &MainWindow::onPageDeleteRequested);

    // Items panel signals
    connect(m_itemsPanel, &MeasurementPanel::measurementSelected,
            this, &MainWindow::onItemSelected);
    connect(m_itemsPanel, &MeasurementPanel::setDesignationRequested,
            this, &MainWindow::onSetDesignationForSelected);
    connect(m_itemsPanel, &MeasurementPanel::deleteSelectedRequested,
            this, &MainWindow::onDeleteSelected);
    connect(m_itemsPanel, &MeasurementPanel::newAssemblyRequested,
            this, &MainWindow::onNewAssemblyRequested);
    connect(m_itemsPanel, &MeasurementPanel::activeAssemblyChanged,
            this, &MainWindow::onActiveAssemblyChanged);
    connect(m_itemsPanel, &MeasurementPanel::renameAssemblyRequested,
            this, &MainWindow::onRenameAssemblyRequested);
    connect(m_itemsPanel, &MeasurementPanel::setAssemblyQtyRequested,
            this, &MainWindow::onSetAssemblyQtyRequested);
    connect(m_itemsPanel, &MeasurementPanel::deleteAssemblyRequested,
            this, &MainWindow::onDeleteAssemblyRequested);
    connect(m_itemsPanel, &MeasurementPanel::setDesignationForAssemblyRequested,
            this, &MainWindow::onSetDesignationForAssemblyRequested);
    connect(m_itemsPanel, &MeasurementPanel::highlightAssemblyOnPdfRequested,
            this, &MainWindow::onHighlightAssemblyOnPdfRequested);
    connect(m_itemsPanel, &MeasurementPanel::jumpToItemRequested,
            this, &MainWindow::onJumpToItemRequested);
    connect(m_itemsPanel, &MeasurementPanel::moveItemsToAssemblyRequested,
            this, &MainWindow::onMoveItemsToAssemblyRequested);
    connect(m_itemsPanel, &MeasurementPanel::activeShapeChanged,
            this, &MainWindow::onActiveShapeChanged);
    connect(m_itemsPanel, &MeasurementPanel::itemsReparentedViaDrop,
            this, &MainWindow::onItemsReparentedViaDrop);

    // Undo stack signals
    connect(m_undoStack, &QUndoStack::cleanChanged,
            this, &MainWindow::onUndoStackCleanChanged);

    // Properties dock signals
    connect(m_propertiesDock, &PropertiesDock::designationChanged,
            this, &MainWindow::onDesignationChanged);
    connect(m_propertiesDock, &PropertiesDock::notesChanged,
            this, &MainWindow::onNotesChanged);
    connect(m_propertiesDock, &PropertiesDock::qtyChanged,
            this, &MainWindow::onQtyChanged);
    connect(m_propertiesDock, &PropertiesDock::pickShapeRequested,
            this, &MainWindow::onPickShapeRequested);
    connect(m_propertiesDock, &PropertiesDock::suggestFromNearbyTextRequested,
            this, &MainWindow::onSuggestFromNearbyTextRequested);
    connect(m_propertiesDock, &PropertiesDock::lengthSourceChanged,
            this, &MainWindow::onLengthSourceChanged);
    connect(m_propertiesDock, &PropertiesDock::highlightOcrBboxRequested,
            this, &MainWindow::onHighlightOcrBboxRequested);
    connect(m_propertiesDock, &PropertiesDock::correctOcrRequested,
            this, &MainWindow::onCorrectOcrRequested);

    // Quote dock signals
    connect(m_quoteDock, &QuoteDock::materialPriceChanged,
            this, &MainWindow::onMaterialPriceChanged);
    connect(m_quoteDock, &QuoteDock::currentPageOnlyChanged,
            this, &MainWindow::onCurrentPageOnlyChanged);
    connect(m_quoteDock, &QuoteDock::quoteRowItemsSelected,
            this, [this](const QSet<int>& ids) {
                if (m_blueprintView) {
                    m_blueprintView->highlightMeasurements(ids);
                }
                // Mirror: push QuoteDock selection -> items panel.
                if (m_itemsPanel) {
                    m_itemsPanel->selectItemsById(ids);
                }
                updateDeleteActionState();
            });

    // Mirror: items panel selection -> QuoteDock highlights the matching row.
    // ALSO: filter the quote summary to the selected assembly so the user
    // sees only that folder's totals (cleared when no assembly is targeted).
    connect(m_itemsPanel, &MeasurementPanel::measurementSelectionChanged,
            this, [this](const QSet<int>& ids) {
                if (!m_quoteDock) return;
                const int asm_id = m_itemsPanel ? m_itemsPanel->currentAssemblyId() : -1;
                m_quoteDock->setAssemblyFilter(asm_id);   // -1 means "show all"
                m_quoteDock->selectRowForItems(ids);
            });

    // Tools menu
    connect(m_enableSnapAction, &QAction::toggled,
            this, &MainWindow::onSnapToggled);
    connect(m_extractPdfTextAction, &QAction::triggered,
            this, &MainWindow::onExtractPdfText);

    // Text search dock signals
    connect(m_textSearchDock, &TextSearchDock::pageRequested,
            this, &MainWindow::onTextSearchPageRequested);
    connect(m_textSearchDock, &TextSearchDock::saveHighlightRequested,
            this, &MainWindow::onSaveCurrentHighlight);
    connect(m_textSearchDock, &TextSearchDock::rectCountsRequested,
            this, &MainWindow::onRectCountsRequested);

    // Trade Lens dock signals
    connect(m_tradeLensDock, &TradeLensDock::findingSelected,
            this, &MainWindow::onTradeLensFindingSelected);

    // Debug token overlay signals
    connect(m_blueprintView, &BlueprintView::debugTokenClicked,
            this, &MainWindow::onDebugTokenClicked);
    connect(m_tokenInspectorDock, &TokenInspectorDock::candidateClicked,
            this, &MainWindow::onInspectorCandidateClicked);

    // Bookmarks panel signals
    connect(m_bookmarksPanel, &BookmarksPanel::bookmarkClicked,
            this, &MainWindow::onBookmarkClicked);
    connect(m_bookmarksPanel, &BookmarksPanel::addBookmarkRequested,
            this, &MainWindow::onAddBookmarkRequested);

    // Extraction manager signals (legacy)
    // SAFETY: Use Qt::QueuedConnection for thread-safety even though
    // extraction manager marshals signals through invokeMethod
    connect(m_extractionManager, &PdfTextExtractionManager::extractionStarted,
            this, &MainWindow::onExtractionStarted, Qt::QueuedConnection);
    connect(m_extractionManager, &PdfTextExtractionManager::pageExtracted,
            this, &MainWindow::onPageExtracted, Qt::QueuedConnection);
    connect(m_extractionManager, &PdfTextExtractionManager::extractionFinished,
            this, &MainWindow::onExtractionFinished, Qt::QueuedConnection);
    connect(m_extractionManager, &PdfTextExtractionManager::extractionError,
            this, &MainWindow::onExtractionError, Qt::QueuedConnection);

    // New text pipeline signals
    // THREAD AFFINITY: PdfTextPipeline signals may be emitted from worker threads
    // Use Qt::QueuedConnection to ensure slots run on GUI thread
    connect(m_textPipeline, &PdfTextPipeline::started, this, [this](int totalPages) {
        if (totalPages > 0) {
            m_extractionStatusLabel->setText(QString("Reading PDF text... (0/%1)").arg(totalPages));
            m_extractionStatusLabel->setVisible(true);
        }
    }, Qt::QueuedConnection);
    connect(m_textPipeline, &PdfTextPipeline::progressUpdated, this, [this](int current, int total, const QString& msg) {
        Q_UNUSED(msg)
        m_extractionStatusLabel->setText(QString("Reading PDF text... (%1/%2)").arg(current).arg(total));
    }, Qt::QueuedConnection);
    connect(m_textPipeline, &PdfTextPipeline::finished, this, [this](int success, int needsOcr, int failed) {
        m_extractionStatusLabel->setVisible(false);
        if (success > 0 || needsOcr > 0) {
            statusBar()->showMessage(QString("PDF text: %1 OK, %2 need OCR, %3 failed")
                                     .arg(success).arg(needsOcr).arg(failed), 5000);
        }
        // CRASH FIX: Update quote summary after text extraction completes
        // This ensures project data is stable when we access it
        scheduleQuoteSummaryUpdate(100);
    }, Qt::QueuedConnection);
    connect(m_textPipeline, &PdfTextPipeline::pageProcessed, this,
            [this](const QString& pageId, const QString& status, const QString& method) {
                Q_UNUSED(method)
                // Cache status for quick checks on navigation (no DB query needed)
                m_cachedPageTextStatus.insert(pageId, status);
                
                // Update Pages list indicator
                if (m_pagesPanel) {
                    m_pagesPanel->setPageNeedsOcr(pageId, status == "NEEDS_OCR");
                }

                // If user is currently viewing this page, prompt immediately once status is known
                if (pageId == m_currentPageId) {
                    Page* p = m_project.findPage(pageId);
                    if (p) {
                        maybePromptScannedPdfPage(*p);
                    }
                }
            }, Qt::QueuedConnection);
    connect(m_textPipeline, &PdfTextPipeline::error, this, [this](const QString& msg) {
        m_extractionStatusLabel->setVisible(false);
        statusBar()->showMessage(QString("PDF text error: %1").arg(msg), 5000);
    }, Qt::QueuedConnection);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (maybeSave()) {
        event->accept();
    } else {
        event->ignore();
    }
}

// ============================================================================
// File Menu Slots
// ============================================================================

void MainWindow::onNewProject()
{
    if (!maybeSave()) {
        return;
    }

    QString filePath = QFileDialog::getSaveFileName(
        this,
        "Create New Project",
        QString(),
        Project::FILE_FILTER
    );

    if (filePath.isEmpty()) {
        return;
    }

    // Ensure proper extension
    if (!filePath.endsWith(Project::FILE_EXTENSION)) {
        filePath += Project::FILE_EXTENSION;
    }

    clearProject();

    if (m_project.create(filePath)) {
        // Enable project-specific actions
        m_addImagePageAction->setEnabled(true);
        m_addPdfAction->setEnabled(true);
        m_importShapesAction->setEnabled(true);
        m_extractPdfTextAction->setEnabled(true);
        m_runBenchmarkAction->setEnabled(true);
        m_saveProjectAction->setEnabled(true);
        m_saveProjectAsAction->setEnabled(true);
        setModified(false);

        // Set database on text search dock, bookmarks panel, and trade lens
        m_textSearchDock->setDatabase(m_project.database());
        m_bookmarksPanel->setDatabase(m_project.database());
        m_tradeLensDock->setDatabase(m_project.database());

        // Hand the items panel the project so it can build the assembly tree.
        // (Mirrors onOpenProject — without this a freshly *created* project
        // leaves the panel's project pointer null, so refreshTree() early-exits
        // and new assemblies never appear in the tree or the active-assembly combo.)
        if (m_itemsPanel) {
            m_itemsPanel->setProject(&m_project);
        }

        // Auto-import default AISC shapes if not already loaded
        autoImportDefaultShapes();

        // Load prompt suppression setting for this project (default off)
        if (m_project.database()) {
            m_cachedSuppressScannedPrompt =
                (m_project.database()->getProjectSetting("suppress_scanned_pdf_prompt", "0") == "1");
        } else {
            m_cachedSuppressScannedPrompt = false;
        }
        m_scannedPromptShownPages.clear();
        m_cachedPageTextStatus.clear();
        
        // Load material price from project
        m_quoteDock->setMaterialPricePerLb(m_project.materialPricePerLb());
        
        updateWindowTitle();
        updateStatusBar(QString("New project created: %1. Add an image or PDF to begin.")
                       .arg(QFileInfo(filePath).fileName()));
    } else {
        QMessageBox::critical(this, "Error", 
            QString("Failed to create project: %1").arg(m_project.lastError()));
    }
}

void MainWindow::onOpenProject()
{
    if (!maybeSave()) {
        return;
    }

    QString filePath = QFileDialog::getOpenFileName(
        this,
        "Open Project",
        QString(),
        Project::FILE_FILTER
    );

    if (filePath.isEmpty()) {
        return;
    }

    clearProject();

    if (m_project.open(filePath)) {
        // Migrate to new text schema if needed (drops old tables)
        m_project.database()->migrateToNewTextSchema();

        // One-time wipe of the page-image cache for projects that were last
        // opened before auto-orientation defaulted ON. Old cached images were
        // stored at the wrong (un-rotated) orientation and would render
        // sideways even though detection now picks up the right rotation.
        if (m_project.database()->getProjectSetting("orientation_v2_invalidated", "0") != "1") {
            int wiped = 0;
            for (const Page& p : m_project.pages()) {
                if (m_project.database()->hasPageCache(p.id())) {
                    m_project.database()->deletePageCache(p.id());
                    ++wiped;
                }
            }
            m_project.database()->setProjectSetting("orientation_v2_invalidated", "1");
            if (wiped > 0) {
                qDebug() << "[ORIENTATION_V2] Wiped" << wiped
                         << "stale page-image caches (pre-auto-orientation default).";
            }
        }

        // Enable project-specific actions
        m_addImagePageAction->setEnabled(true);
        m_addPdfAction->setEnabled(true);
        m_importShapesAction->setEnabled(true);
        m_extractPdfTextAction->setEnabled(true);
        m_runBenchmarkAction->setEnabled(true);
        m_saveProjectAction->setEnabled(true);
        m_saveProjectAsAction->setEnabled(true);
        setModified(false);
        
        // Set database on text search dock, bookmarks panel, and trade lens dock
        m_textSearchDock->setDatabase(m_project.database());
        m_bookmarksPanel->setDatabase(m_project.database());
        m_tradeLensDock->setDatabase(m_project.database());

        // Hand the items panel the project so it can build the assembly tree.
        if (m_itemsPanel) {
            m_itemsPanel->setProject(&m_project);
        }
        
        // Populate pages panel
        for (const Page& page : m_project.pages()) {
            m_pagesPanel->addPage(page);
        }
        
        // (Page selection is handled by restoreUiState() below — it jumps to the
        // sheet/assembly you left off in, falling back to the first page.)

        // Load settings
        m_quoteDock->setMaterialPricePerLb(m_project.materialPricePerLb());

        // Auto-import default AISC shapes if not already loaded
        autoImportDefaultShapes();

        // Resume where you left off: restore the active assembly, current page,
        // and per-tool shapes persisted in the project file. Runs after the tree,
        // pages, and designation lists are ready.
        restoreUiState();

        // Load prompt suppression setting for this project
        if (m_project.database()) {
            m_cachedSuppressScannedPrompt =
                (m_project.database()->getProjectSetting("suppress_scanned_pdf_prompt", "0") == "1");
        } else {
            m_cachedSuppressScannedPrompt = false;
        }
        m_scannedPromptShownPages.clear();
        m_cachedPageTextStatus.clear();
        
        // Automatically extract PDF text in background using new pipeline
        m_textPipeline->processProject(m_project.database(), m_project.pages());
        
        // Pre-load all PDF pages for instant switching
        preloadAllPdfPages();
        
        scheduleQuoteSummaryUpdate(0);
        
        updateWindowTitle();
        updateStatusBar(QString("Project loaded: %1").arg(QFileInfo(filePath).fileName()));
    } else {
        QMessageBox::critical(this, "Error", 
            QString("Failed to open project: %1").arg(m_project.lastError()));
    }
}

bool MainWindow::isScannedPromptSuppressedForProject() const
{
    return m_cachedSuppressScannedPrompt;
}

bool MainWindow::pageNeedsOcr(const Page& page) const
{
    if (page.type() != Page::Pdf) {
        return false;
    }

    // Fast path: use cached pipeline status if present
    if (m_cachedPageTextStatus.contains(page.id())) {
        return m_cachedPageTextStatus.value(page.id()) == "NEEDS_OCR";
    }

    // Fallback: query DB status (requires matching source_mtime + dpi)
    const ProjectDatabase* db = m_project.database();
    if (!db || !db->isOpen()) {
        return false;
    }

    QFileInfo fi(page.sourcePath());
    qint64 mtime = fi.exists() ? fi.lastModified().toSecsSinceEpoch() : 0;
    if (mtime == 0) {
        return false;
    }

    ProjectDatabase::PageTextStatus st = db->getTextStatus(page.sourcePath(), mtime, page.pdfPageIndex(), 150);
    return st.status == ProjectDatabase::TextStatus::NeedsOcr;
}

void MainWindow::maybePromptScannedPdfPage(const Page& page)
{
    if (!m_project.isOpen()) {
        return;
    }
    if (isScannedPromptSuppressedForProject()) {
        return;
    }
    if (m_scannedPromptShownPages.contains(page.id())) {
        return;
    }
    if (!pageNeedsOcr(page)) {
        return;
    }

    m_scannedPromptShownPages.insert(page.id());

    // Use standard buttons to simplify dialog
    QMessageBox::StandardButton result = QMessageBox::question(
        this,
        "This page appears scanned",
        "Selectable text wasn't detected on this page.\n\n"
        "OCR is required to automatically pick up printed dimensions on the sheet.\n\n"
        "Would you like to be notified for other scanned pages in this project?",
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::Yes
    );

    if (result == QMessageBox::No) {
        if (m_project.database()) {
            m_project.database()->setProjectSetting("suppress_scanned_pdf_prompt", "1");
        }
        m_cachedSuppressScannedPrompt = true;
    }
}

void MainWindow::onAddImagePage()
{
    if (!m_project.isOpen()) {
        return;
    }

    QString filePath = QFileDialog::getOpenFileName(
        this,
        "Add Image Page",
        QString(),
        "Images (*.png *.jpg *.jpeg);;All Files (*)"
    );

    if (filePath.isEmpty()) {
        return;
    }

    // Create a new image page
    Page page = Page::createImagePage(filePath);
    m_project.addPage(page);
    m_pagesPanel->addPage(page);
    
    // Select the new page
    m_pagesPanel->selectPage(page.id());
    
    updateStatusBar(QString("Added page: %1. Calibrate before measuring.").arg(page.listDisplayString()));
}

void MainWindow::onAddPdf()
{
    if (!m_project.isOpen()) {
        return;
    }

    // Check if PDF support is available (now using PDFium via PdfBackend)
    if (!PdfBackend::isAvailable()) {
        QMessageBox::information(this, "PDF Support Not Available",
            "PDF support requires PDFium which is not available.\n\n"
            "For now, you can convert your PDF pages to PNG/JPG images and use 'Add Image Page'.");
        return;
    }

    QString filePath = QFileDialog::getOpenFileName(
        this,
        "Add PDF",
        QString(),
        "PDF Files (*.pdf);;All Files (*)"
    );

    if (filePath.isEmpty()) {
        return;
    }

    // Try to open the PDF using PdfBackend (PDFium)
    PdfBackend& backend = PdfBackend::instance();
    if (!backend.openPdf(filePath)) {
        QMessageBox::warning(this, "Error", 
            QString("Failed to open PDF: %1").arg(backend.lastError()));
        return;
    }

    int totalPages = backend.pageCount();
    if (totalPages == 0) {
        QMessageBox::warning(this, "Error", "PDF has no pages.");
        backend.close();
        return;
    }

    // Show import dialog
    PdfImportDialog dialog(filePath, totalPages, this);
    if (dialog.exec() != QDialog::Accepted) {
        backend.close();
        return;
    }

    int fromPage = dialog.fromPage();
    int toPage = dialog.toPage();

    // Import selected pages
    QString firstPageId;
    QVector<Page> newPages;
    for (int i = fromPage; i <= toPage; ++i) {
        Page page = Page::createPdfPage(filePath, i - 1, totalPages);  // 0-based index
        m_project.addPage(page);
        m_pagesPanel->addPage(page);
        newPages.append(page);
        
        if (firstPageId.isEmpty()) {
            firstPageId = page.id();
        }
    }

    // Don't close PDF yet - we'll preload all pages first
    
    // Automatically extract text for new PDF pages using new pipeline
    m_textPipeline->processPages(m_project.database(), newPages);

    // Pre-load all pages for instant switching
    preloadAllPdfPages();

    // Select the first imported page
    if (!firstPageId.isEmpty()) {
        m_pagesPanel->selectPage(firstPageId);
    }

    int count = toPage - fromPage + 1;
    updateStatusBar(QString("Added %1 page(s) from PDF. Calibrate before measuring.").arg(count));
}

void MainWindow::onImportShapes()
{
    if (!m_project.isOpen()) {
        return;
    }

    QString filePath = QFileDialog::getOpenFileName(
        this,
        "Import Additional Shapes",
        QString(),
        "CSV Files (*.csv);;All Files (*)"
    );

    if (filePath.isEmpty()) {
        return;
    }

    int count = m_project.importShapesFromCsv(filePath);

    if (count < 0) {
        QMessageBox::critical(this, "Import Error",
            QString("Failed to import shapes: %1").arg(m_project.lastError()));
    } else if (count == 0) {
        QMessageBox::warning(this, "Import", "No shapes were imported from the file.");
    } else {
        refreshDesignationAutocomplete();
        QMessageBox::information(this, "Import Complete",
            QString("Successfully imported %1 shapes.\n\nTotal shapes in project: %2")
            .arg(count).arg(m_project.shapeCount()));
    }
}

void MainWindow::onExit()
{
    close();
}

// ============================================================================
// Edit Menu Slots
// ============================================================================

void MainWindow::onUndo()
{
    m_undoStack->undo();
}

void MainWindow::onRedo()
{
    m_undoStack->redo();
}

void MainWindow::onDeleteItem()
{
    // Quote-row delete path: when QuoteDock has the focus and a row selected,
    // delete every TakeoffItem in that designation group (with confirmation).
    // Otherwise fall through to single-item delete from MeasurementPanel.
    QWidget* focused = QApplication::focusWidget();
    const bool quoteDockHasFocus =
        m_quoteDock && focused && m_quoteDock->isAncestorOf(focused);
    const bool itemsPanelHasSelection =
        m_itemsPanel && m_itemsPanel->selectedMeasurementId() >= 0;
    const bool routeToQuoteDock = m_quoteDock
        && !m_quoteDock->selectedRowItemIds().isEmpty()
        && (quoteDockHasFocus || !itemsPanelHasSelection);

    if (routeToQuoteDock) {
        const QSet<int> idSet = m_quoteDock->selectedRowItemIds();
        const QString designation = m_quoteDock->selectedRowDesignation();
        const bool pageOnly = m_quoteDock->isCurrentPageOnly();

        // Count how many items in the project match this designation (M),
        // for the dialog's "X more on other pages" wording.
        const QVector<TakeoffItem> allItems = m_project.takeoffItems();
        int projectMatchCount = 0;
        const QString matchKey = (designation == "(No designation)") ? QString() : designation;
        for (const TakeoffItem& it : allItems) {
            const QString itKey = it.designation();
            if ((matchKey.isEmpty() && itKey.isEmpty()) ||
                (!matchKey.isEmpty() && itKey == matchKey)) {
                projectMatchCount += 1;
            }
        }
        const int pageMatchCount = idSet.size();

        // Resolve the current page number for the dialog wording.
        int pageNumber = -1;
        if (!m_currentPageId.isEmpty()) {
            const QVector<Page>& pgs = m_project.pages();
            for (int i = 0; i < pgs.size(); ++i) {
                if (pgs[i].id() == m_currentPageId) {
                    pageNumber = i + 1;
                    break;
                }
            }
        }

        QMessageBox confirm(this);
        confirm.setWindowTitle("Delete quote items?");
        confirm.setIcon(QMessageBox::Warning);
        QString body;
        QString deleteBtnText;
        if (pageOnly) {
            body = QString(
                "Current Page Only is on.\n\n"
                "Delete the %1 %2 item(s) on page %3?\n\n"
                "There are %4 %2 item(s) in the full project. Items on other "
                "pages will not be deleted. To delete all matching project "
                "items, turn off Current Page Only and delete again.")
                .arg(pageMatchCount)
                .arg(designation)
                .arg(pageNumber > 0 ? QString::number(pageNumber) : QString("?"))
                .arg(projectMatchCount);
            deleteBtnText = "Delete Page Items";
        } else {
            body = QString(
                "Delete all %1 %2 item(s) in this project?\n\n"
                "This can be undone.")
                .arg(projectMatchCount)
                .arg(designation);
            deleteBtnText = "Delete Items";
        }
        confirm.setText(body);
        QPushButton* deleteBtn = confirm.addButton(deleteBtnText, QMessageBox::AcceptRole);
        QPushButton* cancelBtn = confirm.addButton("Cancel", QMessageBox::RejectRole);
        confirm.setDefaultButton(cancelBtn);
        confirm.exec();
        if (confirm.clickedButton() != deleteBtn) {
            return;
        }

        // Gather copies of every item we're about to delete, in stable ID order
        // so undo restores them in a deterministic sequence.
        QList<int> idList(idSet.constBegin(), idSet.constEnd());
        std::sort(idList.begin(), idList.end());
        QVector<TakeoffItem> deletedCopies;
        deletedCopies.reserve(idList.size());
        for (int itemId : idList) {
            if (const TakeoffItem* it = m_project.findTakeoffItem(itemId)) {
                deletedCopies.append(*it);
            }
        }
        for (const TakeoffItem& copy : deletedCopies) {
            removeTakeoffItemInternal(copy.id());
        }

        const QString cmdLabel = QString("Delete %1 %2 item(s)")
            .arg(deletedCopies.size())
            .arg(designation);
        m_undoStack->push(new DeleteTakeoffItemGroupCommand(
            this, deletedCopies, cmdLabel));
        setModified(true);
        refreshAllViewsAfterMutation();
        return;
    }

    // MeasurementPanel path. Two cases:
    //   1. Multi-select  -> composite confirm + composite undo command
    //   2. Single-select -> existing single-item path
    const QList<int> panelIds = m_itemsPanel->selectedMeasurementIds();
    if (panelIds.size() > 1) {
        QMessageBox confirm(this);
        confirm.setWindowTitle("Delete selected items?");
        confirm.setIcon(QMessageBox::Warning);
        confirm.setText(QString("Delete %1 selected measurement(s)?\n\n"
                                "This can be undone.").arg(panelIds.size()));
        QPushButton* deleteBtn = confirm.addButton("Delete Items", QMessageBox::AcceptRole);
        QPushButton* cancelBtn = confirm.addButton("Cancel", QMessageBox::RejectRole);
        confirm.setDefaultButton(cancelBtn);
        confirm.exec();
        if (confirm.clickedButton() != deleteBtn) {
            return;
        }

        QVector<TakeoffItem> deletedCopies;
        deletedCopies.reserve(panelIds.size());
        for (int itemId : panelIds) {
            if (const TakeoffItem* it = m_project.findTakeoffItem(itemId)) {
                deletedCopies.append(*it);
            }
        }
        for (const TakeoffItem& copy : deletedCopies) {
            removeTakeoffItemInternal(copy.id());
        }
        m_undoStack->push(new DeleteTakeoffItemGroupCommand(
            this, deletedCopies,
            QString("Delete %1 item(s)").arg(deletedCopies.size())));
        setModified(true);
        return;
    }

    int selectedId = m_itemsPanel->selectedMeasurementId();
    if (selectedId < 0) {
        return;
    }

    // Find the item
    TakeoffItem* item = m_project.findTakeoffItem(selectedId);
    if (!item) {
        return;
    }

    // Create copy for undo
    TakeoffItem copy = *item;

    // Remove the item
    removeTakeoffItemInternal(selectedId);

    // Push undo command
    m_undoStack->push(new DeleteTakeoffItemCommand(this, copy));
    setModified(true);
    refreshAllViewsAfterMutation();
}

void MainWindow::onDeletePage()
{
    if (m_currentPageId.isEmpty()) {
        return;
    }
    onPageDeleteRequested(m_currentPageId);
    setModified(true);
}

// ============================================================================
// Tool Slots
// ============================================================================

void MainWindow::onToolNone()
{
    CrashHandler::setLastAction("MainWindow::onToolNone");
    if (!m_blueprintView) {
        qCritical() << "onToolNone: m_blueprintView is null";
        return;
    }
    m_blueprintView->setTool(Tool::None);
    updateStatusBar("Pan mode. Use mouse wheel to zoom, drag to pan.");
}

void MainWindow::onToolCalibrate()
{
    CrashHandler::setLastAction("MainWindow::onToolCalibrate");
    if (!m_blueprintView || !m_noneToolAction) {
        qCritical() << "onToolCalibrate: UI not ready"
                    << "blueprintView" << (m_blueprintView != nullptr)
                    << "noneToolAction" << (m_noneToolAction != nullptr);
        return;
    }
    if (m_currentPageId.isEmpty()) {
        QMessageBox::information(this, "No Page Selected",
            "Please add and select a page first.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    
    m_blueprintView->setTool(Tool::Calibrate);
    updateStatusBar("Calibrate: Click Point A, then Point B, then enter the real distance.");
}

void MainWindow::onToolLine()
{
    CrashHandler::setLastAction("MainWindow::onToolLine");
    if (!m_blueprintView || !m_noneToolAction) {
        qCritical() << "onToolLine: UI not ready"
                    << "blueprintView" << (m_blueprintView != nullptr)
                    << "noneToolAction" << (m_noneToolAction != nullptr);
        return;
    }
    if (m_currentPageId.isEmpty()) {
        QMessageBox::information(this, "No Page Selected",
            "Please add and select a page first.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    
    // Check calibration for current page
    Page* page = m_project.findPage(m_currentPageId);
    if (!page || !page->calibration().isCalibrated()) {
        QMessageBox::information(this, "Calibration Required",
            "Please calibrate this page first using the Calibrate tool.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    
    m_lastDrawTool = Tool::Line;
    m_blueprintView->setTool(Tool::Line);
    updateStatusBar("Line tool: Click two points to measure distance.");
}

void MainWindow::onToolCount()
{
    CrashHandler::setLastAction("MainWindow::onToolCount");
    if (!m_blueprintView || !m_noneToolAction) {
        return;
    }
    if (m_currentPageId.isEmpty()) {
        QMessageBox::information(this, "No Page Selected",
            "Please add and select a page first.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    // No calibration guard — counting needs no scale, so it works on any page.
    m_lastDrawTool = Tool::Count;
    m_blueprintView->setTool(Tool::Count);
    updateStatusBar("Count tool: click each item to tally. Pick a type in the Shape box. "
                    "Stays armed — click Pan/Select when done.");
}

void MainWindow::onToolPolyline()
{
    CrashHandler::setLastAction("MainWindow::onToolPolyline");
    if (!m_blueprintView || !m_noneToolAction) {
        qCritical() << "onToolPolyline: UI not ready"
                    << "blueprintView" << (m_blueprintView != nullptr)
                    << "noneToolAction" << (m_noneToolAction != nullptr);
        return;
    }
    if (m_currentPageId.isEmpty()) {
        QMessageBox::information(this, "No Page Selected",
            "Please add and select a page first.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    
    // Check calibration for current page
    Page* page = m_project.findPage(m_currentPageId);
    if (!page || !page->calibration().isCalibrated()) {
        QMessageBox::information(this, "Calibration Required",
            "Please calibrate this page first using the Calibrate tool.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    
    m_lastDrawTool = Tool::Polyline;
    m_blueprintView->setTool(Tool::Polyline);
    updateStatusBar("Polyline tool: Click points, double-click to finish.");
}

void MainWindow::onToolArea()
{
    CrashHandler::setLastAction("MainWindow::onToolArea");
    if (!m_blueprintView || !m_noneToolAction) return;
    if (m_currentPageId.isEmpty()) {
        QMessageBox::information(this, "No Page Selected",
            "Please add and select a page first.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    Page* page = m_project.findPage(m_currentPageId);
    if (!page || !page->calibration().isCalibrated()) {
        QMessageBox::information(this, "Calibration Required",
            "Please calibrate this page first using the Calibrate tool.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    m_lastDrawTool = Tool::Area;
    m_blueprintView->setTool(Tool::Area);
    updateStatusBar("Area tool: Click vertices of the polygon, double-click to close.");
}

void MainWindow::onToolDeduct()
{
    CrashHandler::setLastAction("MainWindow::onToolDeduct");
    if (!m_blueprintView || !m_noneToolAction) return;
    if (m_currentPageId.isEmpty()) {
        QMessageBox::information(this, "No Page Selected",
            "Please add and select a page first.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    Page* page = m_project.findPage(m_currentPageId);
    if (!page || !page->calibration().isCalibrated()) {
        QMessageBox::information(this, "Calibration Required",
            "Please calibrate this page first using the Calibrate tool.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    m_lastDrawTool = Tool::Deduct;
    m_blueprintView->setTool(Tool::Deduct);
    updateStatusBar("Deduct tool: set the Shape box to the material you're cutting, then "
                    "draw the opening (click corners, double-click to close).");
}

void MainWindow::onToolRectangle()
{
    CrashHandler::setLastAction("MainWindow::onToolRectangle");
    if (!m_blueprintView || !m_noneToolAction) return;
    if (m_currentPageId.isEmpty()) {
        QMessageBox::information(this, "No Page Selected",
            "Please add and select a page first.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    Page* page = m_project.findPage(m_currentPageId);
    if (!page || !page->calibration().isCalibrated()) {
        QMessageBox::information(this, "Calibration Required",
            "Please calibrate this page first using the Calibrate tool.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    m_lastDrawTool = Tool::Rectangle;
    m_blueprintView->setTool(Tool::Rectangle);
    updateStatusBar("Rectangle tool: Click two opposite corners.");
}

void MainWindow::onToolText()
{
    CrashHandler::setLastAction("MainWindow::onToolText");
    if (!m_blueprintView || !m_noneToolAction) {
        qCritical() << "onToolText: UI not ready"
                    << "blueprintView" << (m_blueprintView != nullptr)
                    << "noneToolAction" << (m_noneToolAction != nullptr);
        return;
    }
    if (m_currentPageId.isEmpty()) {
        QMessageBox::information(this, "No Page Selected",
            "Please add and select a page first.");
        m_noneToolAction->setChecked(true);
        m_blueprintView->setTool(Tool::None);
        return;
    }
    
    // Text tool doesn't require calibration
    m_blueprintView->setCurrentPageId(m_currentPageId);
    m_blueprintView->setTool(Tool::Text);
    updateStatusBar("Text tool: Click to place text, type to edit. Press Enter to finish, Escape to cancel.");
}

void MainWindow::onTextAnnotationChanged(const TextAnnotation& annotation)
{
    CrashHandler::setLastAction("MainWindow::onTextAnnotationChanged");
    
    if (annotation.isEmpty()) {
        qDebug() << "Ignoring empty text annotation";
        return;
    }
    
    TextAnnotation updated = annotation;
    updated.setPageId(m_currentPageId);
    
    if (annotation.id() < 0) {
        // New annotation - insert into database
        int newId = m_project.database()->insertTextAnnotation(updated);
        if (newId > 0) {
            updated.setId(newId);
            // Re-add to view with proper ID
            m_blueprintView->addTextAnnotation(updated);
            qDebug() << "Created text annotation" << newId << ":" << updated.text().left(20);
        } else {
            qWarning() << "Failed to insert text annotation";
        }
    } else {
        // Update existing annotation
        if (m_project.database()->updateTextAnnotation(updated)) {
            m_blueprintView->updateTextAnnotation(updated);
            qDebug() << "Updated text annotation" << updated.id() << ":" << updated.text().left(20);
        } else {
            qWarning() << "Failed to update text annotation" << updated.id();
        }
    }
}

void MainWindow::onTextAnnotationDeleted(int annotationId)
{
    CrashHandler::setLastAction("MainWindow::onTextAnnotationDeleted");
    
    if (annotationId < 0) return;
    
    if (m_project.database()->deleteTextAnnotation(annotationId)) {
        qDebug() << "Deleted text annotation" << annotationId;
    } else {
        qWarning() << "Failed to delete text annotation" << annotationId;
    }
}

// ============================================================================
// View Signal Slots
// ============================================================================

void MainWindow::onCalibrationCompleted(double pixelsPerInch)
{
    // Sync calibration to current page
    Page* page = m_project.findPage(m_currentPageId);
    if (page) {
        page->calibration() = m_blueprintView->calibration();
        m_project.updatePage(*page);
        setModified(true);
    }

    updateStatusBar(QString("Calibration complete: %1 pixels/inch. Ready to measure.")
                    .arg(pixelsPerInch, 0, 'f', 2));

    // Switch to pan mode after calibration
    m_noneToolAction->setChecked(true);
}

void MainWindow::onMeasurementCompleted(const Measurement& measurement)
{
    CrashHandler::setLastAction("MainWindow::onMeasurementCompleted");
    QElapsedTimer perfTimer;
    perfTimer.start();

    // Safety check: must have a current page
    if (m_currentPageId.isEmpty()) {
        qWarning() << "onMeasurementCompleted: No current page selected";
        return;
    }

    // Safety check: must have valid measurement points
    if (measurement.points().isEmpty()) {
        qWarning() << "onMeasurementCompleted: Measurement has no points";
        return;
    }
    
    // Convert Measurement to TakeoffItem
    TakeoffItem item;
    item.setPageId(m_currentPageId);
    {
        TakeoffItem::Kind k;
        switch (measurement.type()) {
            case MeasurementType::Line:     k = TakeoffItem::Line; break;
            case MeasurementType::Polyline: k = TakeoffItem::Polyline; break;
            case MeasurementType::Area:     k = TakeoffItem::Area; break;
            case MeasurementType::Count:    k = TakeoffItem::Count; break;
            default:                        k = TakeoffItem::Line; break;
        }
        item.setKind(k);
    }
    const bool isCount = (item.kind() == TakeoffItem::Count);
    item.setPoints(measurement.points());
    item.setLengthInches(measurement.lengthInches());
    item.setMeasuredLengthIn(measurement.lengthInches());  // Store explicitly
    item.setQty(1);

    // Task 3: route the new item into the assembly the user is working in.
    if (m_itemsPanel) {
        const int treeAsm = m_itemsPanel->currentAssemblyId();
        if (treeAsm >= 0) {
            item.setAssemblyId(treeAsm);
        }
    }

    // The active "Shape:" type to auto-tag this item with.
    const QString activeShape = m_itemsPanel ? m_itemsPanel->activeShape() : QString();
    const bool autoApplied = !activeShape.isEmpty();

    // Counts stamp their type onto the item BEFORE it is persisted, so a placed-
    // and-tagged count is a SINGLE undo entry (one Ctrl+Z = one bolt). Lines keep
    // their existing tag-as-a-second-step behavior below.
    if (isCount && autoApplied) {
        const auto shape = m_project.getShapeByDesignation(activeShape);
        item.setDesignation(activeShape);
        item.setShapeId(shape.id);
    }

    // Add to project FIRST (gets ID assigned) - item appears immediately
    addTakeoffItemInternal(item);

    // Push undo command
    if (m_undoStack) {
        m_undoStack->push(new AddTakeoffItemCommand(this, item));
    }

    // Lines/areas: auto-tag as a second step so the user doesn't retype the
    // designation for every piece in a run.
    if (!isCount && autoApplied) {
        TakeoffItem* live = m_project.findTakeoffItem(item.id());
        if (live) {
            const QString oldDes = live->designation();
            const auto shape = m_project.getShapeByDesignation(activeShape);
            live->setDesignation(activeShape);
            live->setShapeId(shape.id);
            m_project.updateTakeoffItem(*live);
            updateItemDisplay(item.id());
            updateQuoteSummary();
            if (m_undoStack) {
                m_undoStack->push(new SetTakeoffItemFieldCommand(
                    this, item.id(), TakeoffItemField::Designation,
                    oldDes, activeShape));
            }
            updateStatusBar(QString("Auto-tagged: %1").arg(activeShape));
        }
    }

    // Auto-select the new item and focus the designation field. Skipped for
    // counts: jumping the tree selection and stealing focus on every click would
    // wreck a rapid counting run.
    if (m_itemsPanel && !isCount) {
        m_itemsPanel->selectMeasurement(item.id());
    }
    if (m_propertiesDock && !autoApplied && !isCount) {
        // Only steal focus when nothing was auto-applied — otherwise the user
        // is probably about to draw another piece in a row.
        m_propertiesDock->focusDesignationField();
    }

    // Sticky Tool: re-activate the last drawing tool so the user keeps drawing
    // without a toolbar trip. Count ALWAYS stays armed (rapid placement is the
    // whole point) — the view is already Tool::Count, so just keep the button lit.
    const bool stickyOn = m_stickyToolAction && m_stickyToolAction->isChecked();
    if (isCount) {
        if (m_countAction) m_countAction->setChecked(true);
    } else if (stickyOn && m_lastDrawTool == Tool::Line && m_lineAction) {
        m_lineAction->setChecked(true);
        m_blueprintView->setTool(Tool::Line);
    } else if (stickyOn && m_lastDrawTool == Tool::Polyline && m_polylineAction) {
        m_polylineAction->setChecked(true);
        m_blueprintView->setTool(Tool::Polyline);
    }
    // Area + Rectangle intentionally NOT re-activated by Sticky Tool.
    else if (m_noneToolAction) {
        m_noneToolAction->setChecked(true);
    }

    // Counts need no OCR/dimension detection. Roll into the quote and show the
    // running tally (last status message, so nothing stomps it), then return.
    if (isCount) {
        updateQuoteSummary();
        const int asmId = item.assemblyId();
        int n = 0;
        for (const TakeoffItem& t : m_project.takeoffItemsForAssembly(asmId)) {
            if (t.kind() == TakeoffItem::Count
                && t.designation().compare(activeShape, Qt::CaseInsensitive) == 0) {
                n += t.qty();
            }
        }
        QString asmLabel = "Standalone";
        if (asmId > 0) {
            if (const Assembly* a = m_project.findAssembly(asmId)) asmLabel = a->mark();
        }
        const QString typeLabel = activeShape.isEmpty() ? QStringLiteral("(untyped)") : activeShape;
        updateStatusBar(QString("%1  ▸  %2:  %3").arg(asmLabel, typeLabel).arg(n));
        return;
    }

    qDebug() << "[PERF] UI updated:" << perfTimer.elapsed() << "ms";

    // Run OCR detection asynchronously in background
    int itemId = item.id();
    QString pageId = item.pageId();
    QVector<QPointF> points = item.points();
    double lengthInches = item.lengthInches();
    
    updateStatusBar(QString("Item added: %1 - detecting dimension...").arg(item.displayString()));
    
    // Run OCR in background thread
    QtConcurrent::run([this, itemId, pageId, points, lengthInches]() {
        // Find the page
        const Page* page = nullptr;
        for (const Page& p : m_project.pages()) {
            if (p.id() == pageId) {
                page = &p;
                break;
            }
        }
        if (!page) return;
        
        // Create a temporary item for OCR detection
        TakeoffItem tempItem;
        tempItem.setId(itemId);
        tempItem.setPageId(pageId);
        tempItem.setPoints(points);
        tempItem.setLengthInches(lengthInches);
        tempItem.setMeasuredLengthIn(lengthInches);
        
        // Detect OCR (this is the slow part)
        detectAndApplyOcrDimension(tempItem);
        
        // Post results back to UI thread
        QMetaObject::invokeMethod(this, [this, itemId, tempItem]() {
            // Update the item in the database with OCR results
            TakeoffItem* dbItem = m_project.findTakeoffItem(itemId);
            qDebug() << "[DIM] Callback: dbItem=" << (dbItem ? "found" : "null") 
                     << "hasOcrLength=" << tempItem.hasOcrLength()
                     << "detectionBackend=" << tempItem.detectionBackend();
            
            if (dbItem && tempItem.hasOcrLength()) {
                dbItem->setOcrLengthIn(tempItem.ocrLengthIn());
                dbItem->setOcrLengthText(tempItem.ocrLengthText());
                dbItem->setOcrLengthBboxPx(tempItem.ocrLengthBboxPx());
                dbItem->setOcrConfidence(tempItem.ocrConfidence());
                dbItem->setOcrTokensUsed(tempItem.ocrTokensUsed());
                dbItem->setDetectionBackend(tempItem.detectionBackend());  // Copy detection backend!
                dbItem->setLengthSource(tempItem.lengthSource());  // Copy length source too
                
                qDebug() << "[DIM] Updated dbItem: detectionBackend=" << dbItem->detectionBackend()
                         << "ocrLengthIn=" << dbItem->ocrLengthIn()
                         << "ocrLengthText=" << dbItem->ocrLengthText();
                
                m_project.updateTakeoffItem(*dbItem);
                
                // Update UI
                updatePropertiesPanel();
                updateStatusBar(QString("PDF text found: %1").arg(tempItem.ocrLengthText()));
            } else {
                qDebug() << "[DIM] Callback: NOT updating - dbItem=" << (dbItem ? "found" : "null")
                         << "hasOcrLength=" << tempItem.hasOcrLength();
            }
        }, Qt::QueuedConnection);
    });
    
    qDebug() << "[PERF] Total sync time:" << perfTimer.elapsed() << "ms (OCR running async)";
    setModified(true);
}

void MainWindow::onLiveMeasurementChanged(double inches)
{
    if (inches > 0.0) {
        updateStatusBar(QString("Current: %1 in").arg(inches, 0, 'f', 2));
    }
}

void MainWindow::onItemSelected(int itemId)
{
    m_selectedItemId = itemId;
    
    if (m_blueprintView) {
        m_blueprintView->highlightMeasurement(itemId);
    }
    updateDeleteActionState();

    // Update properties panel
    updatePropertiesPanel();
    
    if (itemId >= 0) {
        const TakeoffItem* item = m_project.findTakeoffItem(itemId);
        if (item) {
            updateStatusBar(QString("Selected: %1").arg(item->displayString()));
        }
    }
}

void MainWindow::onMeasurementClickedInView(int itemId, bool addToSelection)
{
    if (!m_itemsPanel) return;

    if (addToSelection) {
        // Ctrl+click on the drawing: toggle this part in/out of the current
        // multi-selection so the user can pick several parts, then act on them
        // all (set designation, delete, move to assembly, etc.).
        QSet<int> ids = m_itemsPanel->selectedMeasurementIdSet();
        if (ids.contains(itemId)) ids.remove(itemId);
        else                      ids.insert(itemId);
        m_itemsPanel->selectItemsById(ids);                 // tree multi-selection (signals blocked)
        if (m_blueprintView) m_blueprintView->highlightMeasurements(ids);  // light up all picked parts
        m_selectedItemId = ids.isEmpty() ? -1 : itemId;
        updatePropertiesPanel();
        updateDeleteActionState();
        // Report the ACTUAL tree selection count (ground truth for what Delete
        // will act on), not just the intended set.
        const int selCount = m_itemsPanel->selectedMeasurementIds().size();
        updateStatusBar(QString("%1 part(s) selected — Delete removes them, or set a designation.")
                            .arg(selCount));
        return;
    }

    // Plain click: single-select (replaces any prior selection).
    m_itemsPanel->selectMeasurement(itemId);  // triggers onItemSelected via signal
}

void MainWindow::onMeasurementContextMenu(int itemId, const QPoint& globalPos)
{
    if (!m_itemsPanel) return;
    const TakeoffItem* clicked = m_project.findTakeoffItem(itemId);
    if (!clicked) return;

    // If the right-clicked part isn't already in the current multi-selection,
    // single-select it so the menu acts on what was actually clicked. If it IS
    // part of a multi-selection, keep the whole selection (act on all selected).
    const QSet<int> priorSel = m_itemsPanel->selectedMeasurementIdSet();
    if (!priorSel.contains(itemId)) {
        m_itemsPanel->selectMeasurement(itemId);   // also refreshes Properties + highlight
    }
    QList<int> ids = m_itemsPanel->selectedMeasurementIds();
    if (ids.isEmpty()) ids << itemId;               // defensive
    const int n = ids.size();
    const bool multi = n > 1;
    const int asmId = clicked->assemblyId();         // 0 == standalone (not in an assembly)

    QMenu menu(this);

    QAction* desigAct = menu.addAction(multi
        ? QString("Set designation / shape for %1 items...").arg(n)
        : QString("Set designation / shape..."));
    QAction* qtyAct = menu.addAction(multi
        ? QString("Set quantity for %1 items...").arg(n)
        : QString("Set quantity..."));
    // Notes overwrite all selected with the same text, so only offer it single.
    QAction* notesAct = multi ? nullptr : menu.addAction("Edit notes...");

    menu.addSeparator();

    QAction* moveAct = menu.addAction(multi
        ? QString("Move %1 items to assembly...").arg(n)
        : QString("Move to assembly..."));
    // 'mark' and assembly qty live on the Assembly, not the part — only meaningful
    // when this part is inside one. Gray out for standalone parts.
    QAction* renameAsmAct = menu.addAction("Rename assembly / set mark...");
    QAction* asmQtyAct    = menu.addAction("Set assembly quantity...");
    renameAsmAct->setEnabled(asmId > 0);
    asmQtyAct->setEnabled(asmId > 0);

    menu.addSeparator();

    QAction* jumpAct   = menu.addAction("Jump to page");
    QAction* hiliteAct = menu.addAction("Highlight on PDF");

    menu.addSeparator();

    QAction* delAct = menu.addAction(multi
        ? QString("Delete %1 items").arg(n)
        : QString("Delete"));

    QAction* picked = menu.exec(globalPos);
    if (!picked) return;

    if (picked == desigAct) {
        onSetDesignationForSelected(ids);
    } else if (picked == qtyAct) {
        bool ok = false;
        const int cur = clicked->qty();
        const int v = QInputDialog::getInt(this,
            multi ? QString("Set quantity for %1 items").arg(n) : QString("Set quantity"),
            "Pieces (qty):", cur, 1, 9999, 1, &ok);
        if (ok) onQtyChanged(itemId, cur, v);        // fans out via propertyEditTargets()
    } else if (notesAct && picked == notesAct) {
        bool ok = false;
        const QString cur = clicked->notes();
        const QString text = QInputDialog::getMultiLineText(this,
            "Edit notes", "Notes:", cur, &ok);
        if (ok) onNotesChanged(itemId, cur, text);
    } else if (picked == moveAct) {
        onMoveItemsToAssemblyRequested(ids);
    } else if (picked == renameAsmAct) {
        onRenameAssemblyRequested(asmId);
    } else if (picked == asmQtyAct) {
        onSetAssemblyQtyRequested(asmId);
    } else if (picked == jumpAct) {
        onJumpToItemRequested(itemId);
    } else if (picked == hiliteAct) {
        if (m_blueprintView) {
            QSet<int> hs;
            for (int id : ids) hs.insert(id);
            m_blueprintView->highlightMeasurements(hs);
        }
    } else if (picked == delAct) {
        onDeleteSelected(ids);
    }
}

void MainWindow::onCanvasContextMenu(const QPointF& scenePos, const QPoint& globalPos)
{
    Q_UNUSED(scenePos);

    // Build the menu straight from the real tool actions: they're checkable and
    // in an exclusive group, so the active tool shows a checkmark and clicking
    // one fires its existing slot (toolbar sync + per-tool designation swap).
    QMenu menu(this);
    if (m_noneToolAction)  menu.addAction(m_noneToolAction);   // Pan/Select
    menu.addSeparator();
    if (m_lineAction)      menu.addAction(m_lineAction);
    if (m_polylineAction)  menu.addAction(m_polylineAction);
    if (m_areaAction)      menu.addAction(m_areaAction);
    if (m_rectangleAction) menu.addAction(m_rectangleAction);
    if (m_countAction)     menu.addAction(m_countAction);
    if (m_textAction)      menu.addAction(m_textAction);
    menu.addSeparator();
    if (m_calibrateAction) menu.addAction(m_calibrateAction);

    menu.exec(globalPos);   // actions self-trigger; nothing to dispatch here
}

void MainWindow::onSetDesignationForSelected(const QList<int>& itemIds)
{
    if (itemIds.isEmpty()) return;

    // Make sure shapes are loaded.
    if (!m_project.hasShapes()) {
        QMessageBox::information(this, "No Shapes Imported",
            "No AISC shapes have been imported yet. Use File → Import Shapes "
            "first, then try again.");
        return;
    }

    ShapePickerDialog dialog(m_project.database(), this);
    if (dialog.exec() != QDialog::Accepted) return;

    const int newShapeId = dialog.selectedShapeId();
    const QString newDesignation = dialog.selectedShapeLabel();
    if (newShapeId < 0 || newDesignation.isEmpty()) return;

    // Capture each item's prior designation for granular undo.
    QVector<SetTakeoffItemFieldGroupCommand::Change> changes;
    changes.reserve(itemIds.size());
    for (int id : itemIds) {
        const TakeoffItem* it = m_project.findTakeoffItem(id);
        if (!it) continue;
        changes.append({id, QVariant(it->designation())});
    }
    if (changes.isEmpty()) return;

    // Apply the new designation to every selected item.
    for (const auto& c : changes) {
        setTakeoffItemFieldInternal(c.itemId, TakeoffItemField::Designation,
                                    QVariant(newDesignation));
    }

    if (m_undoStack) {
        m_undoStack->push(new SetTakeoffItemFieldGroupCommand(
            this, TakeoffItemField::Designation,
            std::move(changes), QVariant(newDesignation),
            QString("Set Designation on %1 item(s) to %2")
                .arg(itemIds.size()).arg(newDesignation)));
    }

    // Remember as last-used so Paint Mode keeps working.
    m_lastUsedDesignation = newDesignation;
    updateStatusBar(QString("Set %1 item(s) to %2")
                        .arg(itemIds.size()).arg(newDesignation));
    setModified(true);
}

void MainWindow::onDeleteSelected(const QList<int>& itemIds)
{
    if (itemIds.isEmpty()) return;

    // Single-item path keeps the same UX as before (no confirmation dialog,
    // because Ctrl+Z is right there).
    if (itemIds.size() == 1) {
        const int id = itemIds.first();
        const TakeoffItem* it = m_project.findTakeoffItem(id);
        if (!it) return;
        TakeoffItem copy = *it;
        removeTakeoffItemInternal(id);
        if (m_undoStack) {
            m_undoStack->push(new DeleteTakeoffItemCommand(this, copy));
        }
        setModified(true);
        return;
    }

    // Multi-select: confirm + composite undo.
    QMessageBox confirm(this);
    confirm.setWindowTitle("Delete selected items?");
    confirm.setIcon(QMessageBox::Warning);
    confirm.setText(QString("Delete %1 selected measurement(s)?\n\n"
                            "This can be undone.").arg(itemIds.size()));
    QPushButton* deleteBtn = confirm.addButton("Delete Items", QMessageBox::AcceptRole);
    QPushButton* cancelBtn = confirm.addButton("Cancel", QMessageBox::RejectRole);
    confirm.setDefaultButton(cancelBtn);
    confirm.exec();
    if (confirm.clickedButton() != deleteBtn) return;

    QVector<TakeoffItem> deletedCopies;
    deletedCopies.reserve(itemIds.size());
    for (int id : itemIds) {
        if (const TakeoffItem* it = m_project.findTakeoffItem(id)) {
            deletedCopies.append(*it);
        }
    }
    for (const TakeoffItem& copy : deletedCopies) {
        removeTakeoffItemInternal(copy.id());
    }
    if (m_undoStack) {
        m_undoStack->push(new DeleteTakeoffItemGroupCommand(
            this, deletedCopies,
            QString("Delete %1 item(s)").arg(deletedCopies.size())));
    }
    setModified(true);
    refreshAllViewsAfterMutation();
}

// ----------------------------------------------------------------------------
// Assembly tree handlers
// ----------------------------------------------------------------------------

void MainWindow::onNewAssemblyRequested()
{
    // Pre-fill with the base name of the most recently created assembly (highest
    // id), with the auto-assigned "-N" count stripped. So after CW1Panel-2,
    // hitting "+" then Enter makes CW1Panel-3. Reads from the project (not session
    // memory) so it survives reopening, and follows whatever series you were last
    // building if you have more than one. The text is pre-selected, so typing a
    // new base name overwrites it instantly.
    QString defaultName = "Assembly";
    {
        const QVector<Assembly> all = m_project.assemblies();
        const Assembly* latest = nullptr;
        for (const Assembly& a : all) {
            if (!latest || a.id() > latest->id()) latest = &a;
        }
        if (latest) {
            QString base = latest->name().trimmed();
            if (base.isEmpty()) base = latest->mark().trimmed();
            base.remove(QRegularExpression(QStringLiteral("[-_]\\s*\\d+\\s*$")));  // strip trailing -N / _N
            base = base.trimmed();
            if (!base.isEmpty()) defaultName = base;
        }
    }

    bool ok = false;
    const QString name = QInputDialog::getText(
        this, "New Assembly",
        "Assembly name (the app will auto-suffix a number):",
        QLineEdit::Normal, defaultName, &ok).trimmed();
    if (!ok || name.isEmpty()) return;

    Assembly a;
    a.setName(name);
    a.setMark(m_project.suggestMarkForName(name));
    a.setPageId(m_currentPageId);
    a.setQty(1);

    int newId = m_project.addAssembly(a);
    if (newId <= 0) {
        QMessageBox::warning(this, "Could not create assembly",
            QString("Database refused the insert: %1").arg(m_project.lastError()));
        return;
    }
    m_itemsPanel->setActiveAssemblyId(newId);
    updateStatusBar(QString("New assembly: %1 (now active)").arg(a.mark()));
    setModified(true);
    refreshAllViewsAfterMutation();
    // Make the new assembly the current tree node too. New measurements route by
    // the tree's current item (currentAssemblyId()), so without this, drawing
    // after "+ New assembly" would keep landing in the previously-selected
    // assembly instead of the one just created.
    m_itemsPanel->setCurrentAssembly(newId);
    saveUiState();
}

void MainWindow::onActiveAssemblyChanged(int assemblyId)
{
    // Keep the tree's current-item in lockstep with the combo. New measurements
    // route by the tree current-item (currentAssemblyId()), so without this a
    // combo change wouldn't actually redirect where new lines land.
    if (m_itemsPanel) m_itemsPanel->setCurrentAssembly(assemblyId);

    if (assemblyId == 0) {
        updateStatusBar("Drawing into: Standalone (no assembly).");
    } else if (const Assembly* a = m_project.findAssembly(assemblyId)) {
        updateStatusBar(QString("Drawing into: %1").arg(a->mark()));
    }
    updateDrawingContextLabel();
    saveUiState();
}

void MainWindow::onRenameAssemblyRequested(int assemblyId)
{
    Assembly* a = m_project.findAssembly(assemblyId);
    if (!a) return;
    bool ok = false;
    const QString newMark = QInputDialog::getText(
        this, "Rename assembly", "New mark:",
        QLineEdit::Normal, a->mark(), &ok).trimmed();
    if (!ok || newMark.isEmpty() || newMark == a->mark()) return;
    Assembly updated = *a;
    updated.setMark(newMark);
    m_project.updateAssembly(updated);
    setModified(true);
    refreshAllViewsAfterMutation();
}

void MainWindow::onSetAssemblyQtyRequested(int assemblyId)
{
    Assembly* a = m_project.findAssembly(assemblyId);
    if (!a) return;
    bool ok = false;
    const int newQty = QInputDialog::getInt(
        this, "Set assembly quantity",
        QString("Quantity for %1:").arg(a->mark()),
        a->qty(), 1, 9999, 1, &ok);
    if (!ok || newQty == a->qty()) return;
    Assembly updated = *a;
    updated.setQty(newQty);
    m_project.updateAssembly(updated);
    setModified(true);
    refreshAllViewsAfterMutation();
}

void MainWindow::onDeleteAssemblyRequested(int assemblyId)
{
    Assembly* a = m_project.findAssembly(assemblyId);
    if (!a) return;
    const QString mark = a->mark();

    QMessageBox box(this);
    box.setWindowTitle("Delete assembly?");
    box.setIcon(QMessageBox::Warning);
    box.setText(QString("Delete the assembly %1?\n\n"
                        "What should happen to the items inside?").arg(mark));
    QPushButton* moveBtn = box.addButton("Move items to (No assembly)", QMessageBox::AcceptRole);
    QPushButton* deleteAllBtn = box.addButton("Delete items too", QMessageBox::DestructiveRole);
    QPushButton* cancelBtn = box.addButton("Cancel", QMessageBox::RejectRole);
    box.setDefaultButton(cancelBtn);
    box.exec();
    QAbstractButton* clicked = box.clickedButton();
    if (clicked == cancelBtn || clicked == nullptr) return;

    const bool deleteChildren = (clicked == deleteAllBtn);
    m_project.removeAssembly(assemblyId, deleteChildren);
    if (m_itemsPanel->activeAssemblyId() == assemblyId) {
        m_itemsPanel->setActiveAssemblyId(0);
    }
    if (m_blueprintView && deleteChildren) {
        // Items that were deleted need to disappear from the canvas too.
        // loadCurrentPage replays from the canonical DB state.
        loadCurrentPage();
    }
    updateStatusBar(QString("Assembly %1 deleted.").arg(mark));
    setModified(true);
    refreshAllViewsAfterMutation();
}

void MainWindow::onSetDesignationForAssemblyRequested(int assemblyId)
{
    const QVector<TakeoffItem> kids = m_project.takeoffItemsForAssembly(assemblyId);
    if (kids.isEmpty()) {
        QMessageBox::information(this, "Empty assembly",
            "This assembly has no items yet.");
        return;
    }
    QList<int> ids;
    ids.reserve(kids.size());
    for (const TakeoffItem& it : kids) ids.append(it.id());
    onSetDesignationForSelected(ids);
}

void MainWindow::onHighlightAssemblyOnPdfRequested(int assemblyId)
{
    if (!m_blueprintView) return;
    const QVector<TakeoffItem> kids = m_project.takeoffItemsForAssembly(assemblyId);
    QSet<int> ids;
    for (const TakeoffItem& it : kids) ids.insert(it.id());
    m_blueprintView->highlightMeasurements(ids);
}

void MainWindow::onJumpToItemRequested(int itemId)
{
    if (!m_blueprintView) return;
    const TakeoffItem* item = m_project.findTakeoffItem(itemId);
    if (!item) return;

    // Switch to the item's page if it lives on a different sheet. selectPage()
    // fires onPageSelected() synchronously, which runs loadCurrentPage() and
    // re-adds this page's measurement graphics — so the focus call below finds
    // the item's graphics ready.
    const QString pageId = item->pageId();
    if (!pageId.isEmpty() && pageId != m_currentPageId && m_pagesPanel) {
        m_pagesPanel->selectPage(pageId);
    }

    m_blueprintView->highlightMeasurement(itemId);
    if (!m_blueprintView->focusMeasurement(itemId, /*zoom=*/true)) {
        updateStatusBar("Jumped to page, but this item has no drawn geometry to center on.");
    }
    // Reflect the jump in the tree/properties selection too.
    if (m_itemsPanel) m_itemsPanel->selectMeasurement(itemId);
}

void MainWindow::onActiveShapeChanged(const QString& designation)
{
    m_lastUsedDesignation = designation;
    rememberShapeByType(designation);
    if (designation.isEmpty()) {
        updateStatusBar("Active shape cleared. New lines will be unassigned.");
    } else {
        updateStatusBar(QString("Active shape: %1 (new lines auto-tag)").arg(designation));
    }
    updateDrawingContextLabel();
    saveUiState();
}

void MainWindow::rememberShapeByType(const QString& designation)
{
    if (designation.isEmpty()) return;
    // Classify by the active DRAWING tool — reliable even for a free-typed count
    // type that isn't a stored shape.
    const Tool t = m_blueprintView ? m_blueprintView->currentTool() : Tool::None;
    if (t == Tool::Count)                                            { m_lastCountShape = designation;  return; }
    if (t == Tool::Area || t == Tool::Rectangle || t == Tool::Deduct) { m_lastAreaShape = designation;   return; }
    if (t == Tool::Line || t == Tool::Polyline)                      { m_lastLinearShape = designation; return; }
    // No drawing tool active (e.g. editing a selected item's designation in
    // Pan/Select): fall back to which list the designation belongs to.
    const QString d = designation.toUpper();
    for (const QString& a : m_project.areaDesignations())  { if (a.toUpper() == d) { m_lastAreaShape = designation;  return; } }
    for (const QString& c : m_project.countDesignations()) { if (c.toUpper() == d) { m_lastCountShape = designation;  return; } }
    m_lastLinearShape = designation;
}

void MainWindow::saveUiState()
{
    if (m_restoringUiState) return;
    if (!m_project.isOpen() || !m_project.database()) return;
    auto* db = m_project.database();
    if (m_itemsPanel) {
        db->setProjectSetting("ui_active_assembly_id",
                              QString::number(m_itemsPanel->activeAssemblyId()));
    }
    db->setProjectSetting("ui_current_page_id", m_currentPageId);
    db->setProjectSetting("ui_last_linear_shape", m_lastLinearShape);
    db->setProjectSetting("ui_last_area_shape", m_lastAreaShape);
    db->setProjectSetting("ui_last_count_shape", m_lastCountShape);
}

void MainWindow::restoreUiState()
{
    if (!m_project.isOpen() || !m_project.database()) return;
    auto* db = m_project.database();
    m_restoringUiState = true;

    // Per-tool shapes.
    m_lastLinearShape = db->getProjectSetting("ui_last_linear_shape", QString());
    m_lastAreaShape   = db->getProjectSetting("ui_last_area_shape", QString());
    m_lastCountShape  = db->getProjectSetting("ui_last_count_shape", QString());

    // Resume into the assembly we left off in (saved active), else the latest-made
    // one (highest id). This is the "jump to the latest panel" behaviour.
    int asmId = db->getProjectSetting("ui_active_assembly_id", "0").toInt();
    if (asmId > 0 && !m_project.findAssembly(asmId)) asmId = 0;  // was deleted
    if (asmId == 0) {
        const QVector<Assembly> all = m_project.assemblies();
        const Assembly* latest = nullptr;
        for (const Assembly& a : all) {
            if (!latest || a.id() > latest->id()) latest = &a;
        }
        if (latest) asmId = latest->id();
    }

    // Which page to show: the saved page, else the resumed assembly's page, else first.
    QString pageId = db->getProjectSetting("ui_current_page_id", QString());
    if ((pageId.isEmpty() || !m_project.findPage(pageId)) && asmId > 0) {
        if (const Assembly* a = m_project.findAssembly(asmId)) pageId = a->pageId();
    }
    if (m_pagesPanel) {
        if (!pageId.isEmpty() && m_project.findPage(pageId)) {
            m_pagesPanel->selectPage(pageId);
        } else if (!m_project.pages().isEmpty()) {
            m_pagesPanel->selectPage(m_project.pages().first().id());
        }
    }

    // Activate + select the resumed assembly so new lines route into it and the
    // tree highlights where you were.
    if (asmId > 0 && m_itemsPanel) {
        m_itemsPanel->setActiveAssemblyId(asmId);
        m_itemsPanel->setCurrentAssembly(asmId);
    }

    m_restoringUiState = false;
}

void MainWindow::onItemsReparentedViaDrop(const QList<QPair<int, int>>& changes)
{
    if (changes.isEmpty()) return;
    for (const auto& change : changes) {
        const int itemId = change.first;
        const int newAssemblyId = change.second;
        TakeoffItem* it = m_project.findTakeoffItem(itemId);
        if (!it) continue;
        it->setAssemblyId(newAssemblyId);
        m_project.updateTakeoffItem(*it);
    }
    updateStatusBar(QString("Moved %1 item(s) via drag.").arg(changes.size()));
    setModified(true);
    refreshAllViewsAfterMutation();
}

void MainWindow::onMoveItemsToAssemblyRequested(const QList<int>& itemIds)
{
    if (itemIds.isEmpty()) return;

    QStringList options;
    options << "(No assembly)";
    QVector<int> idForOption;
    idForOption.append(0);
    for (const Assembly& a : m_project.assemblies()) {
        options << a.mark();
        idForOption.append(a.id());
    }
    options << "+ New assembly...";
    idForOption.append(-1);

    bool ok = false;
    const QString picked = QInputDialog::getItem(
        this, "Move to assembly",
        QString("Move %1 item(s) to:").arg(itemIds.size()),
        options, 0, false, &ok);
    if (!ok) return;
    const int chosenIdx = options.indexOf(picked);
    if (chosenIdx < 0) return;
    int targetId = idForOption[chosenIdx];
    if (targetId < 0) {
        // User picked "+ New assembly..." — prompt for name and create.
        bool ok2 = false;
        const QString name = QInputDialog::getText(
            this, "New Assembly",
            "Assembly name:", QLineEdit::Normal, "Assembly", &ok2).trimmed();
        if (!ok2 || name.isEmpty()) return;
        Assembly a;
        a.setName(name);
        a.setMark(m_project.suggestMarkForName(name));
        a.setPageId(m_currentPageId);
        a.setQty(1);
        targetId = m_project.addAssembly(a);
        if (targetId <= 0) {
            QMessageBox::warning(this, "Could not create assembly",
                m_project.lastError());
            return;
        }
    }

    // Apply the reparenting to every selected item.
    for (int id : itemIds) {
        TakeoffItem* it = m_project.findTakeoffItem(id);
        if (!it) continue;
        it->setAssemblyId(targetId);
        m_project.updateTakeoffItem(*it);
    }

    updateStatusBar(QString("Moved %1 item(s).").arg(itemIds.size()));
    setModified(true);
    refreshAllViewsAfterMutation();
}

void MainWindow::onDimensionSuggested(const DimensionSuggestion& suggestion)
{
    // Display dimension suggestion in status bar
    QString feetInches;
    int totalInches = static_cast<int>(suggestion.lengthInches);
    int feet = totalInches / 12;
    int inches = totalInches % 12;
    if (feet > 0) {
        feetInches = QString("%1'-%2\" (%3 in)").arg(feet).arg(inches).arg(suggestion.lengthInches, 0, 'f', 1);
    } else {
        feetInches = QString("%1\"").arg(suggestion.lengthInches, 0, 'f', 1);
    }
    
    updateStatusBar(QString("📐 Dimension found: %1 from \"%2\"")
        .arg(feetInches)
        .arg(suggestion.sourceText));
}

void MainWindow::onToolCancelled()
{
    CrashHandler::setLastAction("MainWindow::onToolCancelled");
    if (m_noneToolAction) {
        m_noneToolAction->setChecked(true);
    }
    if (m_blueprintView) {
        m_blueprintView->setTool(Tool::None);
    }
    updateStatusBar("Tool cancelled. Pan mode.");
}

// ============================================================================
// Pages Panel Slots
// ============================================================================

void MainWindow::onPageSelected(const QString& pageId)
{
    // LOGGING: Track page switch timing for debugging
    static qint64 lastSwitchTime = 0;
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    qDebug() << "[PageSwitch] START pageId:" << pageId
             << "from:" << m_currentPageId
             << "delta_ms:" << (now - lastSwitchTime);
    lastSwitchTime = now;

    // Refresh nav indicator + zoom label after the switch lands. Run on the
    // event loop so updates fire after loadCurrentPage() reshapes the scene.
    QPointer<MainWindow> self(this);
    QTimer::singleShot(0, this, [self]() {
        if (!self) return;
        self->updatePageIndicator();
        self->updateZoomLabel();
    });
    
    CrashHandler::setLastAction(QString("MainWindow::onPageSelected pageId=%1").arg(pageId));
    
    // SAFETY: Prevent concurrent page switches - if one is in progress, ignore this call
    if (m_pageSwitchInProgress) {
        qDebug() << "[PageSwitch] BLOCKED - already in progress, ignoring:" << pageId;
        return;
    }
    
    // Safety check
    if (pageId.isEmpty()) {
        qWarning() << "[PageSwitch] WARN - empty pageId";
        return;
    }
    
    if (pageId == m_currentPageId) {
        qDebug() << "[PageSwitch] SKIP - same page";
        return;
    }

    // Block highlight/nav work during page switch to avoid re-entrant scene operations
    m_pageSwitchInProgress = true;
    m_opState.pageLoadInProgress = true;
    m_opState.currentOperation = QString("Loading page: %1").arg(pageId);
    m_pageSwitchTargetId = pageId;
    if (m_highlightDebounceTimer) {
        m_highlightDebounceTimer->stop();
    }
    
    // SAFETY: Use scope guard to ensure flag is reset even on exceptions
    // (C++ doesn't have finally, so we'll catch and reset)
    try {
        // Save calibration from current view to the previous page
        if (!m_currentPageId.isEmpty()) {
            Page* prevPage = m_project.findPage(m_currentPageId);
            if (prevPage) {
                if (m_blueprintView) {
                    prevPage->calibration() = m_blueprintView->calibration();
                }
                m_project.updatePage(*prevPage);
            }
        }
        
        m_currentPageId = pageId;
        m_selectedItemId = -1;
        
        // Update text search dock with current page for "Current Page" searches
        if (m_textSearchDock) {
            m_textSearchDock->setCurrentPageId(pageId);
        }
        
        // Update Trade Lens dock with current PDF info
        if (m_tradeLensDock) {
            Page* selectedPage = m_project.findPage(pageId);
            if (selectedPage && selectedPage->type() == Page::Pdf) {
                int pageCount = 0;
                for (const Page& p : m_project.pages()) {
                    if (p.sourcePath() == selectedPage->sourcePath()) {
                        pageCount++;
                    }
                }
                m_tradeLensDock->setPdfInfo(selectedPage->sourcePath(), pageCount);
            } else {
                m_tradeLensDock->clear();
            }
        }
        
        // Clear any search highlight (keep cache for navigation)
        CrashHandler::setLastAction("onPageSelected: clearHighlight");
        if (m_blueprintView) {
            m_blueprintView->clearHighlight();
        }
        CrashHandler::setLastAction("onPageSelected: clearTextHighlights");
        if (m_blueprintView) {
            m_blueprintView->clearTextHighlights();
        }
        
        // Load the new page
        CrashHandler::setLastAction("onPageSelected: loadCurrentPage");
        loadCurrentPage();
        CrashHandler::setLastAction("onPageSelected: loadCurrentPage done");

        // Restore zoom AFTER the page has loaded (displayPixmap/fitInView resets it during load)
        CrashHandler::setLastAction("onPageSelected: restore zoom");
        if (m_hasSavedZoomForSwitch && m_blueprintView) {
            if (m_pageSwitchSavedZoom > 0.2) {
                m_blueprintView->resetTransform();
                m_blueprintView->scale(m_pageSwitchSavedZoom, m_pageSwitchSavedZoom);
            }
            m_hasSavedZoomForSwitch = false;
        }
        
        // Update items panel for this page
        CrashHandler::setLastAction("onPageSelected: updateItemsPanelForPage");
        try {
            updateItemsPanelForPage();
        } catch (...) {
            qWarning() << "[MainWindow] Exception in updateItemsPanelForPage";
        }
        
        // Clear selection
        CrashHandler::setLastAction("onPageSelected: clear selection");
        try {
            if (m_propertiesDock) {
                m_propertiesDock->clearSelection();
            }
            updateDeleteActionState();
            if (m_deletePageAction) {
                m_deletePageAction->setEnabled(!m_currentPageId.isEmpty());
            }
            if (m_rotateClockwiseAction) {
                m_rotateClockwiseAction->setEnabled(!m_currentPageId.isEmpty());
            }
            if (m_rotateCounterClockwiseAction) {
                m_rotateCounterClockwiseAction->setEnabled(!m_currentPageId.isEmpty());
            }
        } catch (...) {
            qWarning() << "[MainWindow] Exception clearing selection";
        }
        
        // Update quote summary - defer to avoid calling during graphics scene cleanup
        // Use a slot instead of lambda to avoid capturing 'this' which might become invalid
        CrashHandler::setLastAction("onPageSelected: before scheduling updateQuoteSummary");
        try {
            CrashHandler::setLastAction("onPageSelected: scheduling updateQuoteSummary");
            // SAFETY: Check if MainWindow is still valid before scheduling
            if (m_quoteDock) {
                scheduleQuoteSummaryUpdate(0);
            }
            CrashHandler::setLastAction("onPageSelected: after scheduling updateQuoteSummary");
        } catch (const std::exception& e) {
            qWarning() << "[MainWindow] Exception scheduling updateQuoteSummary:" << e.what();
            CrashHandler::setContext("schedule_updateQuoteSummary_exception", e.what());
        } catch (...) {
            qWarning() << "[MainWindow] Unknown exception scheduling updateQuoteSummary";
            CrashHandler::setContext("schedule_updateQuoteSummary_exception", "unknown");
        }
        
        // Reset to pan mode
        CrashHandler::setLastAction("onPageSelected: reset to pan mode");
        try {
            if (m_noneToolAction) {
                m_noneToolAction->setChecked(true);
            }
            if (m_blueprintView) {
                m_blueprintView->setTool(Tool::None);
            }
        } catch (...) {
            qWarning() << "[MainWindow] Exception resetting to pan mode";
        }
        
        // SAFETY: Status bar update temporarily disabled due to crashes
        // The status bar update is non-critical and can be safely skipped
        // TODO: Investigate root cause - likely race condition with page object lifecycle
        // For now, we'll skip the update to prevent crashes
        CrashHandler::setLastAction("onPageSelected: status bar update skipped (disabled for stability)");

        // Page switch complete; if a search highlight is pending for this page, apply it now.
        CrashHandler::setLastAction("onPageSelected: resetting pageSwitchInProgress flag");
        try {
            qDebug() << "[PageSwitch] COMPLETE pageId:" << m_currentPageId;
            m_pageSwitchInProgress = false;
            m_opState.pageLoadInProgress = false;
            m_opState.currentOperation.clear();
        } catch (...) {
            qWarning() << "[PageSwitch] Exception resetting pageSwitchInProgress flag";
        }
        
        CrashHandler::setLastAction("onPageSelected: checking highlight debounce timer");
        try {
            if (m_highlightDebounceTimer && !m_pendingSearchQuery.isEmpty() && m_pendingPageId == m_currentPageId) {
                CrashHandler::setLastAction("onPageSelected: starting highlight debounce timer");
                m_highlightDebounceTimer->setInterval(80);
                m_highlightDebounceTimer->start();
            }
        } catch (...) {
            qWarning() << "[MainWindow] Exception handling highlight debounce timer";
        }
        CrashHandler::setLastAction("onPageSelected: complete");
        saveUiState();   // remember the sheet you're on for next reopen
    } catch (const std::exception& e) {
        // SAFETY: Reset flags even on exception
        m_pageSwitchInProgress = false;
        m_opState.pageLoadInProgress = false;
        m_opState.currentOperation.clear();
        qWarning() << "[MainWindow] Exception in onPageSelected:" << e.what();
        CrashHandler::setContext("onPageSelected_exception", e.what());
    } catch (...) {
        // SAFETY: Reset flags even on unknown exception
        m_pageSwitchInProgress = false;
        m_opState.pageLoadInProgress = false;
        m_opState.currentOperation.clear();
        qWarning() << "[MainWindow] Unknown exception in onPageSelected";
        CrashHandler::setContext("onPageSelected_exception", "unknown");
    }
}

void MainWindow::onPageDeleteRequested(const QString& pageId)
{
    Page* page = m_project.findPage(pageId);
    if (!page) {
        return;
    }
    
    // Confirm deletion
    int itemCount = m_project.takeoffItemsForPage(pageId).size();
    QString message;
    if (itemCount > 0) {
        message = QString("Delete page '%1' and its %2 item(s)?")
            .arg(page->listDisplayString())
            .arg(itemCount);
    } else {
        message = QString("Delete page '%1'?").arg(page->listDisplayString());
    }
    
    QMessageBox::StandardButton ret = QMessageBox::question(
        this, "Delete Page", message,
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    
    if (ret != QMessageBox::Yes) {
        return;
    }
    
    // Remove from UI
    m_pagesPanel->removePage(pageId);
    
    // Remove from caches
    m_renderedPageCache.remove(pageId);
    m_detectedLinesCache.remove(pageId);
    
    // Clear view if this was the current page
    if (m_currentPageId == pageId) {
        m_blueprintView->clearImage();
        m_itemsPanel->clearMeasurements();
        m_currentPageId.clear();
        m_deletePageAction->setEnabled(false);
    }
    
    // Remove from project
    m_project.removePage(pageId);
    
    updateQuoteSummary();
    
    // Select another page if available
    if (m_project.pages().size() > 0) {
        m_pagesPanel->selectPage(m_project.pages().first().id());
    } else {
        m_deletePageAction->setEnabled(false);
    }
    
    updateStatusBar("Page deleted.");
}

void MainWindow::onUndoStackCleanChanged(bool clean)
{
    Q_UNUSED(clean);
    // Project auto-saves with SQLite, so we don't track dirty state the same way
}

// ============================================================================
// Properties Dock Slots
// ============================================================================

QList<int> MainWindow::propertyEditTargets(int primaryId) const
{
    if (m_itemsPanel) {
        const QList<int> sel = m_itemsPanel->selectedMeasurementIds();
        if (sel.size() > 1 && sel.contains(primaryId)) return sel;
    }
    return { primaryId };
}

void MainWindow::onDesignationChanged(int itemId, const QString& oldVal, const QString& newVal,
                                       int oldShapeId, int newShapeId)
{
    const QList<int> targets = propertyEditTargets(itemId);
    const auto shape = m_project.getShapeByDesignation(newVal);
    const int resolvedShapeId = shape.id;

    const bool multi = targets.size() > 1;
    if (multi) m_undoStack->beginMacro(QString("Set designation on %1 items").arg(targets.size()));
    bool changedAny = false;
    for (int id : targets) {
        TakeoffItem* item = m_project.findTakeoffItem(id);
        if (!item) continue;
        const QString itemOld = item->designation();   // per-item old value (for correct undo)
        if (itemOld == newVal && item->shapeId() == resolvedShapeId) continue;
        item->setDesignation(newVal);
        item->setShapeId(resolvedShapeId);
        m_project.updateTakeoffItem(*item);
        updateItemDisplay(id);
        m_undoStack->push(new SetTakeoffItemFieldCommand(
            this, id, TakeoffItemField::Designation, itemOld, newVal));
        changedAny = true;
    }
    if (multi) m_undoStack->endMacro();

    updatePropertiesPanel();
    updateQuoteSummary();

    // Remember this designation as the active shape so the next line auto-tags
    // with the same value — and into its per-type slot so the Line vs Area tools
    // each keep their own last designation.
    if (!newVal.isEmpty()) {
        m_lastUsedDesignation = newVal;
        rememberShapeByType(newVal);
        if (m_itemsPanel) m_itemsPanel->setActiveShape(newVal);
        saveUiState();
    }
    if (changedAny) setModified(true);
}

void MainWindow::onNotesChanged(int itemId, const QString& oldVal, const QString& newVal)
{
    const QList<int> targets = propertyEditTargets(itemId);
    const bool multi = targets.size() > 1;
    if (multi) m_undoStack->beginMacro(QString("Set notes on %1 items").arg(targets.size()));
    bool changedAny = false;
    for (int id : targets) {
        TakeoffItem* item = m_project.findTakeoffItem(id);
        if (!item) continue;
        const QString itemOld = item->notes();
        if (itemOld == newVal) continue;
        item->setNotes(newVal);
        m_project.updateTakeoffItem(*item);
        m_undoStack->push(new SetTakeoffItemFieldCommand(
            this, id, TakeoffItemField::Notes, itemOld, newVal));
        changedAny = true;
    }
    if (multi) m_undoStack->endMacro();
    if (changedAny) setModified(true);
}

void MainWindow::onQtyChanged(int itemId, int oldVal, int newVal)
{
    const QList<int> targets = propertyEditTargets(itemId);
    const bool multi = targets.size() > 1;
    if (multi) m_undoStack->beginMacro(QString("Set qty on %1 items").arg(targets.size()));
    bool changedAny = false;
    for (int id : targets) {
        TakeoffItem* item = m_project.findTakeoffItem(id);
        if (!item) continue;
        const int itemOld = item->qty();
        if (itemOld == newVal) continue;
        item->setQty(newVal);
        m_project.updateTakeoffItem(*item);
        updateItemDisplay(id);
        m_undoStack->push(new SetTakeoffItemFieldCommand(
            this, id, TakeoffItemField::Qty, itemOld, newVal));
        changedAny = true;
    }
    if (multi) m_undoStack->endMacro();
    updatePropertiesPanel();
    updateQuoteSummary();
    if (changedAny) setModified(true);
}

void MainWindow::onPickShapeRequested(int itemId)
{
    TakeoffItem* item = m_project.findTakeoffItem(itemId);
    if (!item) return;

    // Check if shapes are imported
    if (!m_project.hasShapes()) {
        QMessageBox::StandardButton ret = QMessageBox::question(
            this, "No Shapes Imported",
            "No AISC shapes have been imported yet.\n\n"
            "Would you like to import shapes from a CSV file now?",
            QMessageBox::Yes | QMessageBox::No);
        
        if (ret == QMessageBox::Yes) {
            onImportShapes();
        }
        
        if (!m_project.hasShapes()) {
            return;
        }
    }

    // Open shape picker dialog
    ShapePickerDialog dialog(m_project.database(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    int newShapeId = dialog.selectedShapeId();
    QString newDesignation = dialog.selectedShapeLabel();
    
    if (newShapeId < 0) {
        return;
    }

    // Store old values for undo
    QString oldDesignation = item->designation();

    // Update item
    item->setDesignation(newDesignation);
    item->setShapeId(newShapeId);
    m_project.updateTakeoffItem(*item);
    
    // Update UI
    updateItemDisplay(itemId);
    updatePropertiesPanel();
    updateQuoteSummary();

    m_undoStack->push(new SetTakeoffItemFieldCommand(
        this, itemId, TakeoffItemField::Designation, oldDesignation, newDesignation));
}

void MainWindow::onSuggestFromNearbyTextRequested(int itemId)
{
    TakeoffItem* item = m_project.findTakeoffItem(itemId);
    if (!item) return;

    // Get the current page
    QString pageId = item->pageId();
    const Page* page = nullptr;
    for (const Page& p : m_project.pages()) {
        if (p.id() == pageId) {
            page = &p;
            break;
        }
    }
    
    if (!page || page->type() != Page::Pdf) {
        QMessageBox::information(this, "Not Available", 
            "Material suggestions are only available for PDF pages.");
        return;
    }

    // Compute bounding box of the measurement (already in PIXELS)
    QVector<QPointF> points = item->points();
    if (points.isEmpty()) return;

    double minX = points[0].x(), maxX = points[0].x();
    double minY = points[0].y(), maxY = points[0].y();
    for (const QPointF& p : points) {
        minX = qMin(minX, p.x());
        maxX = qMax(maxX, p.x());
        minY = qMin(minY, p.y());
        maxY = qMax(maxY, p.y());
    }

    // Get full page text using PdfBackend (PDFium)
    PdfBackend& backend = PdfBackend::instance();
    if (!backend.isOpen() || backend.currentPath() != page->sourcePath()) {
        if (!backend.openPdf(page->sourcePath())) {
            QMessageBox::warning(this, "PDF Error", 
                QString("Could not open PDF file: %1").arg(page->sourcePath()));
            return;
        }
    }
    
    if (page->pdfPageIndex() >= backend.pageCount()) {
        QMessageBox::warning(this, "Page Error", "Invalid page index.");
        return;
    }
    
    // Extract all text from the page
    QString pageText = backend.extractFullText(page->pdfPageIndex()).toUpper();
    
    if (pageText.isEmpty()) {
        QMessageBox::information(this, "No Text Found", 
            "No embedded text was found on this PDF page.\n\n"
            "The PDF may be scanned/image-based without a text layer.");
        return;
    }
    
    // Define regex patterns for steel callouts
    QRegularExpression wBeam("W\\s*\\d+\\s*[Xx]\\s*\\d+(\\.\\d+)?", QRegularExpression::CaseInsensitiveOption);
    QRegularExpression channel("C\\s*\\d+\\s*[Xx]\\s*\\d+(\\.\\d+)?", QRegularExpression::CaseInsensitiveOption);
    QRegularExpression angle("L\\s*\\d+\\s*[Xx]\\s*\\d+\\s*[Xx]\\s*[\\d/\\.]+", QRegularExpression::CaseInsensitiveOption);
    QRegularExpression hss("HSS\\s*\\d+\\s*[Xx]\\s*\\d+\\s*[Xx]\\s*[\\d\\./]+", QRegularExpression::CaseInsensitiveOption);
    QRegularExpression pipe("PIPE\\s*\\d+(\\.\\d+)?", QRegularExpression::CaseInsensitiveOption);
    QRegularExpression wt("WT\\s*\\d+\\s*[Xx]\\s*\\d+(\\.\\d+)?", QRegularExpression::CaseInsensitiveOption);
    QRegularExpression mc("MC\\s*\\d+\\s*[Xx]\\s*\\d+(\\.\\d+)?", QRegularExpression::CaseInsensitiveOption);
    
    QStringList candidates;
    QSet<QString> seen;
    
    // Search the full page text for all patterns
    QList<QRegularExpression*> patterns = {&wBeam, &channel, &angle, &hss, &pipe, &wt, &mc};
    for (QRegularExpression* pattern : patterns) {
        QRegularExpressionMatchIterator it = pattern->globalMatch(pageText);
        while (it.hasNext()) {
            QRegularExpressionMatch match = it.next();
            QString found = match.captured(0).toUpper();
            // Clean up: remove extra spaces
            found = found.simplified().replace(" ", "");
            if (!seen.contains(found)) {
                seen.insert(found);
                candidates.append(found);
            }
        }
    }

    if (candidates.isEmpty()) {
        // Show a snippet of the page text for debugging
        QString snippet = pageText.left(200);
        if (pageText.length() > 200) snippet += "...";
        
        QMessageBox::information(this, "No Callouts Found", 
            QString("No steel shape callouts (W, C, L, HSS, etc.) were found on this page.\n\n"
                    "Page text sample:\n%1").arg(snippet));
        return;
    }

    // Rank candidates by proximity to the measurement
    // Build measurement bounding box
    QRectF measurementBbox(minX, minY, maxX - minX, maxY - minY);
    
    // Helper lambda to calculate minimum distance between two rects
    auto rectDistance = [](const QRectF& a, const QRectF& b) -> double {
        // If rects overlap, distance is 0
        if (a.intersects(b)) return 0.0;
        
        // Calculate distance between closest edges
        double dx = 0, dy = 0;
        if (a.right() < b.left()) dx = b.left() - a.right();
        else if (b.right() < a.left()) dx = a.left() - b.right();
        
        if (a.bottom() < b.top()) dy = b.top() - a.bottom();
        else if (b.bottom() < a.top()) dy = a.top() - b.bottom();
        
        return std::sqrt(dx * dx + dy * dy);
    };
    
    // Structure for ranked candidates
    struct RankedCandidate {
        QString text;
        double distance;
    };
    QVector<RankedCandidate> ranked;
    
    // Find location of each candidate and calculate distance to measurement
    // NOTE: Using PdfBackend (PDFium) for consistent coordinates
    // (backend variable is already in scope from text extraction above)
    
    for (const QString& candidate : candidates) {
        QVector<QRectF> rects = backend.findText(page->pdfPageIndex(), candidate);
        
        // Find minimum distance to measurement bbox
        double minDist = std::numeric_limits<double>::max();
        for (const QRectF& rect : rects) {
            double dist = rectDistance(measurementBbox, rect);
            minDist = qMin(minDist, dist);
        }
        
        // If no rects found, put it at the end
        if (rects.isEmpty()) {
            minDist = std::numeric_limits<double>::max();
        }
        
        ranked.append({candidate, minDist});
    }
    
    // Sort by distance (closest first)
    std::sort(ranked.begin(), ranked.end(), 
        [](const RankedCandidate& a, const RankedCandidate& b) { 
            return a.distance < b.distance; 
        });
    
    // Rebuild candidates list in sorted order
    candidates.clear();
    for (const RankedCandidate& rc : ranked) {
        candidates.append(rc.text);
    }

    // Limit to top 10
    if (candidates.size() > 10) {
        candidates = candidates.mid(0, 10);
    }
    
    // Show dropdown with closest option pre-selected
    bool ok;
    QString selected = QInputDialog::getItem(this, "Select Shape",
        QString("Found %1 steel callout(s). Closest to measurement shown first:").arg(candidates.size()),
        candidates, 0, false, &ok);
    
    if (!ok || selected.isEmpty()) return;

    // Set the designation
    QString oldDesignation = item->designation();
    item->setDesignation(selected);
    
    // Try to find matching shape in database
    ProjectDatabase::Shape shape = m_project.database()->getShapeByDesignation(selected);
    if (shape.id > 0) {
        item->setShapeId(shape.id);
    }
    
    m_project.updateTakeoffItem(*item);
    
    // Update UI
    updateItemDisplay(itemId);
    updatePropertiesPanel();
    updateQuoteSummary();

    m_undoStack->push(new SetTakeoffItemFieldCommand(
        this, itemId, TakeoffItemField::Designation, oldDesignation, selected));
}

void MainWindow::onLengthSourceChanged(int itemId, LengthSource oldSource, LengthSource newSource)
{
    TakeoffItem* item = m_project.findTakeoffItem(itemId);
    if (!item) return;

    item->setLengthSource(newSource);
    m_project.updateTakeoffItem(*item);
    
    // Update displays
    updatePropertiesPanel();
    updateQuoteSummary();
    
    // Push undo command
    m_undoStack->push(new SetLengthSourceCommand(this, itemId, oldSource, newSource));
    
    QString sourceName = (newSource == LengthSource::OCR) ? "OCR" : "Measured";
    updateStatusBar(QString("Length source changed to: %1").arg(sourceName));
}

void MainWindow::onHighlightOcrBboxRequested(int itemId, const QRectF& bboxPx)
{
    Q_UNUSED(itemId);
    
    if (bboxPx.isValid() && !bboxPx.isEmpty()) {
        // Highlight the OCR bounding box on the blueprint view
        QVector<QRectF> boxes;
        boxes.append(bboxPx);
        m_blueprintView->setTextHighlightAtIndex(boxes, 0, "#FF9800", true);  // Orange highlight
        
        updateStatusBar("Highlighting OCR dimension location");
    }
}

void MainWindow::onCorrectOcrRequested(int itemId, double measuredLengthIn, double systemInches,
                                        const QString& systemText, double confidence, const QRectF& searchRegion)
{
    // Get the item and page info
    TakeoffItem* item = m_project.findTakeoffItem(itemId);
    if (!item) {
        QMessageBox::warning(this, "Error", "Could not find the measurement item.");
        return;
    }
    
    const Page* page = nullptr;
    for (const Page& p : m_project.pages()) {
        if (p.id() == item->pageId()) {
            page = &p;
            break;
        }
    }
    
    // Create and show the correction dialog
    OcrCorrectionDialog dialog(this);
    dialog.setMeasurementInfo(itemId, page ? page->sourcePath() : "", measuredLengthIn, searchRegion);
    dialog.setSystemResult(systemInches, systemText, confidence);
    
    // TODO: Pass all candidates to the dialog for visualization
    // For now we just pass the system result
    QVector<OcrCorrectionDialog::Candidate> candidates;
    if (systemInches > 0) {
        OcrCorrectionDialog::Candidate c;
        c.patternText = systemText;
        c.parsedInches = systemInches;
        c.bboxPx = item->ocrLengthBboxPx();
        c.distance = 0;
        c.priority = 1;
        c.score = 100;
        c.inRegion = true;
        candidates.append(c);
    }
    dialog.setCandidates(candidates);
    
    // Connect highlight signal
    connect(&dialog, &OcrCorrectionDialog::highlightCandidate, this, [this](const QRectF& bbox) {
        if (bbox.isValid()) {
            QVector<QRectF> boxes;
            boxes.append(bbox);
            m_blueprintView->setTextHighlightAtIndex(boxes, 0, "#FF9800", true);
        }
    });
    
    if (dialog.exec() == QDialog::Accepted) {
        // Save the correction to database
        ProjectDatabase::OcrCorrection correction;
        correction.timestamp = QDateTime::currentSecsSinceEpoch();
        correction.measurementId = itemId;
        correction.pageSource = page ? page->sourcePath() : "";
        correction.measuredLengthIn = measuredLengthIn;
        correction.searchRegionX = searchRegion.x();
        correction.searchRegionY = searchRegion.y();
        correction.searchRegionW = searchRegion.width();
        correction.searchRegionH = searchRegion.height();
        correction.systemInches = systemInches;
        correction.systemText = systemText;
        correction.systemConfidence = confidence;
        correction.allCandidatesJson = dialog.candidatesJson();
        correction.correctInches = dialog.correctInches();
        correction.correctText = dialog.correctText();
        correction.errorType = dialog.errorType();
        correction.userNotes = dialog.userNotes();
        
        int correctionId = m_project.database()->saveOcrCorrection(correction);
        if (correctionId > 0) {
            updateStatusBar(QString("OCR correction saved (ID: %1). Thank you!").arg(correctionId));
        } else {
            updateStatusBar("Failed to save OCR correction.");
        }
    }
}

// ============================================================================
// Quote Dock Slots
// ============================================================================

void MainWindow::onMaterialPriceChanged(double pricePerLb)
{
    if (m_project.isOpen()) {
        m_project.setMaterialPricePerLb(pricePerLb);
        updatePropertiesPanel();
        setModified(true);
    }
}

void MainWindow::onCurrentPageOnlyChanged(bool currentPageOnly)
{
    Q_UNUSED(currentPageOnly);
    updateQuoteSummary();
}

// ============================================================================
// Internal Methods
// ============================================================================

void MainWindow::detectAndApplyOcrDimension(TakeoffItem& item)
{
    // =========================================================================
    // DIMENSION DETECTION - USING CACHED DIMENSIONS (FAST!)
    // =========================================================================
    
    // Find the current page
    const Page* page = nullptr;
    for (const Page& p : m_project.pages()) {
        if (p.id() == item.pageId()) {
            page = &p;
            break;
        }
    }
    
    if (!page || page->type() != Page::Pdf) {
        return;
    }
    
    // Get the measurement center point
    QVector<QPointF> points = item.points();
    if (points.isEmpty()) return;
    
    double minX = points[0].x(), maxX = points[0].x();
    double minY = points[0].y(), maxY = points[0].y();
    for (const QPointF& p : points) {
        minX = qMin(minX, p.x());
        maxX = qMax(maxX, p.x());
        minY = qMin(minY, p.y());
        maxY = qMax(maxY, p.y());
    }
    double measureCenterX = (minX + maxX) / 2.0;
    double measureCenterY = (minY + maxY) / 2.0;
    
    // Get cached dimensions from database (instant!)
    QVector<ProjectDatabase::CachedDimension> dims = 
        m_project.database()->getCachedDimensions(page->sourcePath(), page->pdfPageIndex());
    
    if (dims.isEmpty()) {
        // Cache not ready yet - trigger caching and try once with fallback
        cacheDimensionsForPage(page->sourcePath(), page->pdfPageIndex());
        dims = m_project.database()->getCachedDimensions(page->sourcePath(), page->pdfPageIndex());
        
        if (dims.isEmpty()) {
            return;  // No dimensions on this page
        }
    }
    
    // Find the closest dimension to measurement center
    double bestDistance = std::numeric_limits<double>::max();
    const ProjectDatabase::CachedDimension* best = nullptr;
    
    for (const ProjectDatabase::CachedDimension& dim : dims) {
        double dimCenterX = dim.x_px + dim.w_px / 2.0;
        double dimCenterY = dim.y_px + dim.h_px / 2.0;
        double dist = std::sqrt(std::pow(dimCenterX - measureCenterX, 2) + 
                                std::pow(dimCenterY - measureCenterY, 2));
        
        if (dist < bestDistance) {
            bestDistance = dist;
            best = &dim;
        }
    }
    
    if (!best) return;
    
    // Store results on item
    item.setMeasuredLengthIn(item.lengthInches());  // Preserve calibrated length
    item.setOcrLengthIn(best->totalInches);
    item.setOcrLengthText(QString("%1' %2\"").arg(best->feet).arg(best->inches));
    item.setOcrLengthBboxPx(QRectF(best->x_px, best->y_px, best->w_px, best->h_px));
    item.setOcrConfidence(0.95);  // High confidence - direct PDF text
    item.setOcrTokensUsed(QStringList() << best->text);
    item.setDetectionBackend("PDF_TEXT");
    
    // Auto-select if close enough (< 100px from measurement center)
    if (bestDistance < 100.0) {
        item.setLengthSource(LengthSource::OCR);
    }
}

void MainWindow::cacheDimensionsForPage(const QString& sourcePath, int pageIndex)
{
    // NOTE: This function is now called on the main thread (via QTimer::singleShot)
    // Using PdfBackend (PDFium) for all PDF operations
    
    // Check if already cached
    if (m_project.database()->hasCachedDimensions(sourcePath, pageIndex)) {
        qDebug() << "[DIM-CACHE] Already cached for page" << pageIndex;
        return;
    }
        
    qDebug() << "[DIM-CACHE] Extracting dimensions for page" << pageIndex << "...";
    
    // Use PdfBackend (PDFium) for text extraction
    PdfBackend& backend = PdfBackend::instance();
    if (!backend.isOpen() || backend.currentPath() != sourcePath) {
        if (!backend.openPdf(sourcePath)) {
            qDebug() << "[DIM-CACHE] Failed to load PDF";
            return;
        }
    }
    
    QString fullText = backend.extractFullText(pageIndex);
    if (fullText.isEmpty()) {
        qDebug() << "[DIM-CACHE] No text on page";
        // Store empty cache to indicate we've checked this page
        m_project.database()->storeCachedDimensions(sourcePath, pageIndex, {});
        return;
    }
    
    // Same regex patterns as detectAndApplyOcrDimension
    QVector<QRegularExpression> patterns;
    patterns.append(QRegularExpression(QString::fromUtf8(R"((\d{1,3})['′'`´]\s*-?\s*(\d{1,2})["″""])")));
    patterns.append(QRegularExpression(QString::fromUtf8(R"((\d{1,3})['′'`´]\s*-\s*(\d{1,2}))")));
    patterns.append(QRegularExpression(R"((\d{1,3})\s*ft\.?\s*(\d{1,2})\s*in)"));
    
    QSet<QString> seenPatterns;
    QVector<ProjectDatabase::CachedDimension> dims;
    
    for (const QRegularExpression& pattern : patterns) {
        QRegularExpressionMatchIterator it = pattern.globalMatch(fullText);
        while (it.hasNext()) {
            QRegularExpressionMatch match = it.next();
            QString matchText = match.captured(0);
            
            if (seenPatterns.contains(matchText)) continue;
            seenPatterns.insert(matchText);
            
            int feet = match.captured(1).toInt();
            int inches = match.captured(2).toInt();
            
            // Validate: feet 1-300, inches 0-11
            if (feet < 1 || feet > 300 || inches < 0 || inches > 11) continue;
            
            // Find all positions using PdfBackend (PDFium)
            QVector<QRectF> rects = backend.findText(pageIndex, matchText);
                
            for (const QRectF& rect : rects) {
                if (!rect.isValid() || rect.width() <= 0) continue;
                
                ProjectDatabase::CachedDimension dim;
                dim.text = matchText;
                dim.feet = feet;
                dim.inches = inches;
                dim.totalInches = feet * 12.0 + inches;
                dim.x_px = rect.x();
                dim.y_px = rect.y();
                dim.w_px = rect.width();
                dim.h_px = rect.height();
                dims.append(dim);
            }
        }
    }
    
    qDebug() << "[DIM-CACHE] Found" << dims.size() << "dimension positions, caching...";
    m_project.database()->storeCachedDimensions(sourcePath, pageIndex, dims);
}

void MainWindow::addTakeoffItemInternal(TakeoffItem& item)
{
    // Safety check: ensure database is available
    if (!m_project.database() || !m_project.database()->isOpen()) {
        qWarning() << "addTakeoffItemInternal: Database not available";
        return;
    }

    // Auto-attach to whichever assembly is active in the items panel. 0 means
    // standalone (no assembly).
    if (m_itemsPanel && item.assemblyId() == 0) {
        item.setAssemblyId(m_itemsPanel->activeAssemblyId());
    }

    int newId = m_project.addTakeoffItem(item);
    
    if (newId < 0) {
        qWarning() << "addTakeoffItemInternal: Failed to add item to database";
        return;
    }
    
    // Only add to panel if it's for the current page
    if (item.pageId() == m_currentPageId) {
        // Convert to Measurement for display (temporary compatibility)
        Measurement m;
        m.setId(newId);
        m.setPageId(item.pageId());
        m.setType(item.kind() == TakeoffItem::Line ? MeasurementType::Line
            : item.kind() == TakeoffItem::Area ? MeasurementType::Area
            : item.kind() == TakeoffItem::Count ? MeasurementType::Count
            : MeasurementType::Polyline);
        m.setPoints(item.points());
        m.setLengthInches(item.lengthInches());
        m.setSize(item.designation());
        
        if (m_itemsPanel) {
            m_itemsPanel->addMeasurement(m);
        }
        if (m_blueprintView) {
            m_blueprintView->addMeasurement(m);
            if (!item.points().isEmpty()) {
                m_blueprintView->setMeasurementLabel(
                    newId, item.designation(), item.lengthInches(),
                    item.points().first());
            }
        }
    }

    updateQuoteSummary();
}

void MainWindow::removeTakeoffItemInternal(int itemId)
{
    const TakeoffItem* item = m_project.findTakeoffItem(itemId);
    bool isCurrentPage = (item && item->pageId() == m_currentPageId);
    
    m_project.removeTakeoffItem(itemId);
    
    if (isCurrentPage) {
        m_itemsPanel->removeMeasurement(itemId);
        m_blueprintView->removeMeasurement(itemId);
    }

    if (m_selectedItemId == itemId) {
        m_selectedItemId = -1;
        m_propertiesDock->clearSelection();
    }

    updateQuoteSummary();
    updateDeleteActionState();
}

void MainWindow::setTakeoffItemFieldInternal(int itemId, TakeoffItemField field, const QVariant& value)
{
    TakeoffItem* item = m_project.findTakeoffItem(itemId);
    if (!item) return;

    switch (field) {
        case TakeoffItemField::Designation: {
            QString designation = value.toString();
            item->setDesignation(designation);
            // Also update shape ID
            auto shape = m_project.getShapeByDesignation(designation);
            item->setShapeId(shape.id);
            break;
        }
        case TakeoffItemField::Notes:
            item->setNotes(value.toString());
            break;
        case TakeoffItemField::ShapeId:
            item->setShapeId(value.toInt());
            break;
        case TakeoffItemField::LengthSource:
            item->setLengthSource(static_cast<LengthSource>(value.toInt()));
            break;
        case TakeoffItemField::Qty:
            item->setQty(value.toInt());
            break;
    }

    m_project.updateTakeoffItem(*item);

    // Update properties panel if this is the selected item
    if (m_selectedItemId == itemId) {
        m_propertiesDock->updateFromItem(item);
    }

    updateQuoteSummary();
}

void MainWindow::updateDeleteActionState()
{
    if (!m_deleteAction) return;
    const bool hasPanelSelection =
        m_itemsPanel && m_itemsPanel->selectedMeasurementId() >= 0;
    const bool hasQuoteSelection =
        m_quoteDock && !m_quoteDock->selectedRowItemIds().isEmpty();
    m_deleteAction->setEnabled(hasPanelSelection || hasQuoteSelection);
    if (m_quickAssignAction) {
        m_quickAssignAction->setEnabled(hasPanelSelection);
    }
}

void MainWindow::refreshAllViewsAfterMutation()
{
    // Tree rebuilds from project state (assemblies + items + designations).
    if (m_itemsPanel) {
        m_itemsPanel->refreshTree();
    }
    // Quote summary re-aggregates from the snapshot.
    updateQuoteSummary();
    // Properties panel may have been pointing at a now-deleted item.
    if (m_selectedItemId >= 0 && !m_project.findTakeoffItem(m_selectedItemId)) {
        m_selectedItemId = -1;
        if (m_propertiesDock) m_propertiesDock->clearSelection();
    }
    updateDeleteActionState();
}

void MainWindow::updateStatusBar(const QString& message)
{
    // SAFETY: Check if status bar exists before accessing
    QStatusBar* sb = statusBar();
    if (sb) {
        try {
            sb->showMessage(message);
        } catch (...) {
            // Silently fail - status bar update is not critical
            qDebug() << "[MainWindow] Exception in updateStatusBar";
        }
    }
}

void MainWindow::updateWindowTitle()
{
    QString title = "Blueprint Takeoff";

    if (m_project.isOpen()) {
        QFileInfo fi(m_project.filePath());
        const QString modMark = m_modified ? "*" : "";
        title = QString("%1%2 - %3").arg(modMark, fi.fileName(), title);
    }

    setWindowTitle(title);
}

void MainWindow::setModified(bool modified)
{
    if (m_modified == modified) return;
    m_modified = modified;
    updateWindowTitle();
}

bool MainWindow::maybeSave()
{
    // SQLite auto-saves the underlying data, but the (B) doc-app model uses
    // Save as the explicit "this is my bid version" commit point. Prompt the
    // user when there are uncommitted changes.
    if (!m_modified) return true;
    if (!m_project.isOpen()) return true;

    const QMessageBox::StandardButton choice = QMessageBox::question(
        this,
        "Unsaved Changes",
        "You have unsaved changes in this project.\n\nSave before continuing?",
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save);

    if (choice == QMessageBox::Cancel) return false;
    if (choice == QMessageBox::Save) {
        onSaveProject();
        return !m_modified;  // Save succeeded if flag cleared
    }
    // Discard: drop the dirty flag and proceed
    setModified(false);
    return true;
}

void MainWindow::onSaveProject()
{
    if (!m_project.isOpen()) return;

    // The SQLite project DB auto-commits each write, so "Save" is the user's
    // explicit checkpoint. Flush WAL to the main DB file so the file on disk
    // is a self-contained snapshot at this moment.
    bool flushed = true;
    if (m_project.database()) {
        flushed = m_project.database()->checkpointWal();
    }

    if (!flushed) {
        QMessageBox::warning(this, "Save Failed",
            "Could not flush the project to disk. Your changes are still in the journal.");
        return;
    }

    setModified(false);
    statusBar()->showMessage(
        QString("Saved %1").arg(QFileInfo(m_project.filePath()).fileName()),
        3000);
}

// ============================================================================
// Page Navigation
// ============================================================================

void MainWindow::onPrevPage()
{
    if (!m_project.isOpen() || m_currentPageId.isEmpty()) return;
    const QVector<Page>& pages = m_project.pages();
    if (pages.isEmpty()) return;
    int idx = -1;
    for (int i = 0; i < pages.size(); ++i) {
        if (pages[i].id() == m_currentPageId) { idx = i; break; }
    }
    if (idx > 0) {
        onPageSelected(pages[idx - 1].id());
        if (m_pagesPanel) m_pagesPanel->selectPage(pages[idx - 1].id());
    }
}

void MainWindow::onNextPage()
{
    if (!m_project.isOpen() || m_currentPageId.isEmpty()) return;
    const QVector<Page>& pages = m_project.pages();
    if (pages.isEmpty()) return;
    int idx = -1;
    for (int i = 0; i < pages.size(); ++i) {
        if (pages[i].id() == m_currentPageId) { idx = i; break; }
    }
    if (idx >= 0 && idx < pages.size() - 1) {
        onPageSelected(pages[idx + 1].id());
        if (m_pagesPanel) m_pagesPanel->selectPage(pages[idx + 1].id());
    }
}

void MainWindow::updatePageIndicator()
{
    if (!m_pageIndicatorLabel) return;
    if (!m_project.isOpen() || m_currentPageId.isEmpty()) {
        m_pageIndicatorLabel->setText("— / —");
        if (m_prevPageAction) m_prevPageAction->setEnabled(false);
        if (m_nextPageAction) m_nextPageAction->setEnabled(false);
        return;
    }
    const QVector<Page>& pages = m_project.pages();
    int idx = -1;
    for (int i = 0; i < pages.size(); ++i) {
        if (pages[i].id() == m_currentPageId) { idx = i; break; }
    }
    if (idx < 0) {
        m_pageIndicatorLabel->setText(QString("— / %1").arg(pages.size()));
        if (m_prevPageAction) m_prevPageAction->setEnabled(false);
        if (m_nextPageAction) m_nextPageAction->setEnabled(false);
        return;
    }
    m_pageIndicatorLabel->setText(QString("%1 / %2").arg(idx + 1).arg(pages.size()));
    if (m_prevPageAction) m_prevPageAction->setEnabled(idx > 0);
    if (m_nextPageAction) m_nextPageAction->setEnabled(idx < pages.size() - 1);
}

// ============================================================================
// Zoom
// ============================================================================

void MainWindow::onZoomIn()
{
    if (!m_blueprintView) return;
    m_blueprintView->scale(1.25, 1.25);
    updateZoomLabel();
}

void MainWindow::onZoomOut()
{
    if (!m_blueprintView) return;
    m_blueprintView->scale(1.0 / 1.25, 1.0 / 1.25);
    updateZoomLabel();
}

void MainWindow::onZoom100()
{
    if (!m_blueprintView) return;
    m_blueprintView->resetTransform();
    updateZoomLabel();
}

void MainWindow::onFitWidth()
{
    if (!m_blueprintView) return;
    const QRectF scene = m_blueprintView->sceneRect();
    if (scene.isEmpty()) return;
    const QSize viewport = m_blueprintView->viewport()->size();
    const double scaleX = (viewport.width() - 4.0) / scene.width();
    if (scaleX <= 0.0 || !std::isfinite(scaleX)) return;
    m_blueprintView->resetTransform();
    m_blueprintView->scale(scaleX, scaleX);
    m_blueprintView->centerOn(scene.center().x(), m_blueprintView->mapToScene(0, 0).y());
    updateZoomLabel();
}

void MainWindow::onFitPage()
{
    if (!m_blueprintView) return;
    const QRectF scene = m_blueprintView->sceneRect();
    if (scene.isEmpty()) return;
    m_blueprintView->fitInView(scene, Qt::KeepAspectRatio);
    updateZoomLabel();
}

void MainWindow::updateZoomLabel()
{
    if (!m_zoomLabel || !m_blueprintView) return;
    const double z = m_blueprintView->transform().m11();
    m_zoomLabel->setText(QString("%1%").arg(qRound(z * 100)));
}

// ============================================================================
// Find / Search
// ============================================================================

void MainWindow::onFindText()
{
    if (!m_textSearchDock) return;
    m_textSearchDock->show();
    m_textSearchDock->raise();
    m_textSearchDock->setFocus();
}

void MainWindow::onSaveProjectAs()
{
    if (!m_project.isOpen()) return;

    const QString suggested = m_project.filePath();
    QString newPath = QFileDialog::getSaveFileName(
        this,
        "Save Project As",
        suggested,
        Project::FILE_FILTER);

    if (newPath.isEmpty()) return;
    if (!newPath.endsWith(Project::FILE_EXTENSION)) {
        newPath += Project::FILE_EXTENSION;
    }
    if (QFileInfo(newPath).absoluteFilePath() ==
        QFileInfo(m_project.filePath()).absoluteFilePath()) {
        // Saving over the current file = plain Save
        onSaveProject();
        return;
    }

    // Flush WAL first so the source file is consistent before we copy it.
    if (m_project.database()) {
        m_project.database()->checkpointWal();
    }

    const QString sourcePath = m_project.filePath();

    // Close before copying so the file is not write-locked on Windows.
    clearProject();

    if (QFile::exists(newPath) && !QFile::remove(newPath)) {
        QMessageBox::critical(this, "Save As Failed",
            QString("Could not overwrite the target file:\n%1").arg(newPath));
        // Reopen the original so the user is not left in a closed state.
        m_project.open(sourcePath);
        updateWindowTitle();
        return;
    }
    if (!QFile::copy(sourcePath, newPath)) {
        QMessageBox::critical(this, "Save As Failed",
            QString("Could not write the new project file:\n%1").arg(newPath));
        m_project.open(sourcePath);
        updateWindowTitle();
        return;
    }

    if (!m_project.open(newPath)) {
        QMessageBox::critical(this, "Save As Failed",
            QString("The new file was written but could not be reopened:\n%1\n%2")
                .arg(newPath, m_project.lastError()));
        return;
    }

    // Re-wire docks against the new database connection.
    m_textSearchDock->setDatabase(m_project.database());
    m_bookmarksPanel->setDatabase(m_project.database());
    m_tradeLensDock->setDatabase(m_project.database());

    setModified(false);
    updateWindowTitle();
    statusBar()->showMessage(
        QString("Saved as %1").arg(QFileInfo(newPath).fileName()),
        3000);
}

void MainWindow::clearProject()
{
    m_project.close();
    m_currentPageId.clear();
    m_undoStack->clear();
    m_pagesPanel->clearPages();
    m_blueprintView->clearImage();
    m_itemsPanel->clearMeasurements();
    m_propertiesDock->clearSelection();
    m_propertiesDock->setDesignationList(QStringList());
    m_textSearchDock->clearResults();
    m_textSearchDock->setDatabase(nullptr);
    m_bookmarksPanel->clear();
    m_bookmarksPanel->setDatabase(nullptr);
    m_tradeLensDock->clear();
    m_tradeLensDock->setDatabase(nullptr);
    m_renderedPageCache.clear();  // Clear rendered page cache
    m_pixmapCache.clear();        // Clear pixmap cache
    m_detectedLinesCache.clear(); // Clear detected lines cache
    m_cachedPageTextStatus.clear();
    m_scannedPromptShownPages.clear();
    m_cachedSuppressScannedPrompt = false;
    m_selectedItemId = -1;
    m_deleteAction->setEnabled(false);
    m_deletePageAction->setEnabled(false);
    m_rotateClockwiseAction->setEnabled(false);
    m_rotateCounterClockwiseAction->setEnabled(false);
    m_addImagePageAction->setEnabled(false);
    m_addPdfAction->setEnabled(false);
    m_importShapesAction->setEnabled(false);
    m_extractPdfTextAction->setEnabled(false);
    m_runBenchmarkAction->setEnabled(false);
    if (m_saveProjectAction) m_saveProjectAction->setEnabled(false);
    if (m_saveProjectAsAction) m_saveProjectAsAction->setEnabled(false);
    m_modified = false;
    updateWindowTitle();
    updateQuoteSummary();
    
    // Reset to pan mode
    m_noneToolAction->setChecked(true);
    m_blueprintView->setTool(Tool::None);
}

void MainWindow::scheduleQuoteSummaryUpdate(int delayMs)
{
    // Increment generation token to invalidate any pending stale updates
    const quint64 gen = m_quoteUpdateGen.fetchAndAddAcquire(1) + 1;
    
    // Capture QPointer for safe callback
    QPointer<MainWindow> self(this);
    
    // Log scheduling with thread ID
    qDebug() << "[QuoteSummary] Scheduling update gen=" << gen 
             << " delay=" << delayMs << "ms"
             << " thread=" << QThread::currentThreadId();
    
    // Schedule with generation token check
    QTimer::singleShot(delayMs, this, [self, gen]() {
        // Check if object still exists
        if (!self) {
            qDebug() << "[QuoteSummary] Stale update skipped: MainWindow deleted, gen=" << gen;
            return;
        }
        
        // Check if this update is still current
        const quint64 currentGen = self->m_quoteUpdateGen.loadAcquire();
        if (gen != currentGen) {
            qDebug() << "[QuoteSummary] Stale update skipped: gen=" << gen 
                     << " current=" << currentGen
                     << " thread=" << QThread::currentThreadId();
            return;
        }
        
        // Verify GUI thread
        Q_ASSERT(QThread::currentThread() == qApp->thread());
        
        qDebug() << "[QuoteSummary] Executing update gen=" << gen
                 << " thread=" << QThread::currentThreadId();
        
        self->onDeferredUpdateQuoteSummary();
    });
}

void MainWindow::onDeferredUpdateQuoteSummary()
{
    // THREAD AFFINITY: Must run on GUI thread
    Q_ASSERT(QThread::currentThread() == qApp->thread());
    
    // SAFETY: This slot is called via QTimer::singleShot, so we need to check if MainWindow still exists
    // Also prevent re-entrant calls during rapid page switching
    static bool s_inProgress = false;
    if (s_inProgress) {
        qDebug() << "[MainWindow] onDeferredUpdateQuoteSummary: already in progress, skipping";
        return;
    }
    s_inProgress = true;
    
    CrashHandler::setLastAction("onDeferredUpdateQuoteSummary: start");
    try {
        CrashHandler::setLastAction("onDeferredUpdateQuoteSummary: checking quoteDock");
        if (!m_quoteDock) {
            CrashHandler::setLastAction("onDeferredUpdateQuoteSummary: quoteDock is null, returning");
            s_inProgress = false;
            return;
        }
        
        // CRASH FIX: Skip quote summary update if text extraction is in progress
        // This prevents race conditions where project data is accessed while being modified
        // We'll update it automatically when text extraction finishes
        if (m_textPipeline && m_textPipeline->isProcessing()) {
            qDebug() << "[MainWindow] onDeferredUpdateQuoteSummary: text extraction in progress, skipping (will update when done)";
            CrashHandler::setLastAction("onDeferredUpdateQuoteSummary: text extraction in progress, skipping");
            s_inProgress = false;
            return;  // Don't schedule retry - will be called when extraction finishes
        }
        
        // Additional safety: Check if project is in a valid state
        if (!m_project.isOpen()) {
            qDebug() << "[MainWindow] onDeferredUpdateQuoteSummary: project not open, skipping";
            CrashHandler::setLastAction("onDeferredUpdateQuoteSummary: project not open, skipping");
            s_inProgress = false;
            return;
        }
        
        CrashHandler::setLastAction("onDeferredUpdateQuoteSummary: calling updateQuoteSummary");
        updateQuoteSummary();
        CrashHandler::setLastAction("onDeferredUpdateQuoteSummary: complete");
    } catch (const std::exception& e) {
        CrashHandler::setLastAction(QString("onDeferredUpdateQuoteSummary: exception - %1").arg(e.what()));
        qWarning() << "[MainWindow] Exception in onDeferredUpdateQuoteSummary:" << e.what();
    } catch (...) {
        CrashHandler::setLastAction("onDeferredUpdateQuoteSummary: unknown exception");
        qWarning() << "[MainWindow] Unknown exception in onDeferredUpdateQuoteSummary";
    }
    s_inProgress = false;
}

void MainWindow::updateQuoteSummary()
{
    CrashHandler::setLastAction("updateQuoteSummary: start");
    // SAFETY: Check if dock exists before accessing
    if (!m_quoteDock) {
        CrashHandler::setLastAction("updateQuoteSummary: quoteDock is null, returning");
        return;
    }
    
    try {
        CrashHandler::setLastAction("updateQuoteSummary: calling updateFromProject");
        // Push the live price book + assembly instances so the quote table
        // renders zoo-panel rows alongside steel groups.
        m_quoteDock->setPriceBook(m_priceBook);
        m_quoteDock->setAssemblies(m_project.assemblies());
        m_quoteDock->updateFromProject(&m_project);
        CrashHandler::setLastAction("updateQuoteSummary: complete");
    } catch (const std::exception& e) {
        CrashHandler::setLastAction(QString("updateQuoteSummary: exception - %1").arg(e.what()));
        qWarning() << "[MainWindow] Exception in updateQuoteSummary:" << e.what();
        CrashHandler::setContext("exception", e.what());
    } catch (...) {
        CrashHandler::setLastAction("updateQuoteSummary: unknown exception");
        qWarning() << "[MainWindow] Unknown exception in updateQuoteSummary";
        CrashHandler::setContext("exception", "unknown");
    }
}

void MainWindow::updatePropertiesPanel()
{
    // Safety check
    if (!m_propertiesDock) {
        return;
    }
    
    if (m_selectedItemId >= 0) {
        const TakeoffItem* item = m_project.findTakeoffItem(m_selectedItemId);
        if (item) {
            m_propertiesDock->setTakeoffItem(item, m_selectedItemId);
            
            // Update computed values
            double wLbPerFt = 0.0;
            if (item->shapeId() > 0) {
                auto shape = m_project.getShape(item->shapeId());
                wLbPerFt = shape.wLbPerFt;
            }
            m_propertiesDock->updateComputedValues(wLbPerFt, m_project.materialPricePerLb());
        } else {
            m_propertiesDock->clearSelection();
        }
    } else {
        m_propertiesDock->clearSelection();
    }
}

void MainWindow::loadCurrentPage()
{
    // SAFETY: Critical invariants for page loading
    Q_ASSERT(m_blueprintView && "BlueprintView must exist");
    Q_ASSERT(m_opState.pageLoadInProgress && "Should be in page load state");
    
    if (m_currentPageId.isEmpty()) {
        m_blueprintView->clearImage();
        return;
    }
    
    Page* page = m_project.findPage(m_currentPageId);
    if (!page) {
        m_blueprintView->clearImage();
        return;
    }

    // Scanned PDF check (non-blocking for TEXT_OK pages; prompts only if NEEDS_OCR)
    maybePromptScannedPdfPage(*page);

    // Tell the view which PDF/page is about to load so BlueprintView's
    // snap line-detection can use the vector path extractor (FPDFPath_*)
    // for vector PDFs, falling back to the raster detector for scanned
    // pages or raster Image pages.
    if (page->type() == Page::Pdf) {
        m_blueprintView->setCurrentPdfSource(page->sourcePath(),
                                             page->pdfPageIndex(),
                                             150);
    } else {
        m_blueprintView->setCurrentPdfSource(QString(), -1, 150);
    }

    bool loaded = false;

    if (page->type() == Page::Image) {
        loaded = m_blueprintView->loadImage(page->sourcePath());
        if (!loaded) {
            QMessageBox::warning(this, "Image Not Found",
                QString("Could not load image: %1\nThe image file may have been moved or deleted.")
                .arg(page->sourcePath()));
        }
    } else if (page->type() == Page::Pdf) {
        QElapsedTimer pageTimer;
        pageTimer.start();
        
        // Check memory cache first
        bool hasImageCache = m_renderedPageCache.contains(m_currentPageId);
        bool hasLinesCache = m_detectedLinesCache.contains(m_currentPageId);
        
        // If not in memory, try database cache
        if (!hasImageCache && m_project.database() && 
            m_project.database()->hasPageCache(m_currentPageId)) {
            QImage dbImage = m_project.database()->getPageCache(m_currentPageId);
            if (!dbImage.isNull()) {
                m_renderedPageCache.insert(m_currentPageId, dbImage);
                hasImageCache = true;
                qDebug() << "[CACHE] Loaded image from DB for" << m_currentPageId;
            }
        }
        
        if (!hasLinesCache && m_project.database() && 
            m_project.database()->hasPageLines(m_currentPageId)) {
            QVector<ProjectDatabase::CachedLine> cachedLines = 
                m_project.database()->getPageLines(m_currentPageId);
            
            QVector<DetectedLine> lines;
            for (const ProjectDatabase::CachedLine& cl : cachedLines) {
                DetectedLine dl;
                dl.start = QPointF(cl.x1, cl.y1);
                dl.end = QPointF(cl.x2, cl.y2);
                dl.isHorizontal = cl.isHorizontal;
                dl.isVertical = !cl.isHorizontal;
                dl.length = QLineF(dl.start, dl.end).length();
                lines.append(dl);
            }
            m_detectedLinesCache.insert(m_currentPageId, lines);
            hasLinesCache = true;
            qDebug() << "[CACHE] Loaded" << lines.size() << "lines from DB for" << m_currentPageId;
        }
        
        // Check if we need to apply manual rotation override
        PdfBackend& backend = PdfBackend::instance();
        int rotationOverride = 0;
        if (!backend.isOrientationDetectionEnabled() && 
            backend.hasOrientationOverride(page->pdfPageIndex())) {
            rotationOverride = backend.getOrientationOverride(page->pdfPageIndex());
        }
        
        // OPTIMIZATION: Check pixmap cache first (fastest - no conversion needed)
        // But only use pixmap cache if rotation matches (pixmap cache stores rotated version)
        if (rotationOverride == 0 && m_pixmapCache.contains(m_currentPageId)) {
            const QPixmap& cachedPixmap = m_pixmapCache[m_currentPageId];
            if (!cachedPixmap.isNull()) {
                qDebug() << "[CACHE] Pixmap HIT for" << m_currentPageId;
                CrashHandler::setLastAction("loadCurrentPage: before loadFromPixmap (pixmap cached)");
                loaded = m_blueprintView->loadFromPixmap(cachedPixmap, hasLinesCache);
                CrashHandler::setLastAction("loadCurrentPage: after loadFromPixmap (pixmap cached)");
                qDebug() << "[PERF] Pixmap cache load took" << pageTimer.elapsed() << "ms";
            }
        }
        
        // Fall back to image cache (needs QImage→QPixmap conversion).
        // PdfBackend::renderPage owns all rotation logic — cached images are
        // already pre-rotated, so we do NOT apply rotation here. (Whenever a
        // rotation override changes, the rotate path invalidates this cache.)
        if (!loaded && hasImageCache) {
            QImage cachedImage = m_renderedPageCache[m_currentPageId];
            if (!cachedImage.isNull()) {
                qDebug() << "[CACHE] Image HIT for" << m_currentPageId;

                CrashHandler::setLastAction("loadCurrentPage: before loadFromImage (image cached)");
                loaded = m_blueprintView->loadFromImage(cachedImage, hasLinesCache);
                CrashHandler::setLastAction("loadCurrentPage: after loadFromImage (image cached)");

                if (loaded && m_blueprintView->currentPixmap()) {
                    m_pixmapCache.insert(m_currentPageId, *m_blueprintView->currentPixmap());
                    qDebug() << "[CACHE] Stored pixmap for" << m_currentPageId;
                }
                qDebug() << "[PERF] Image cache load took" << pageTimer.elapsed() << "ms";
            }
        }
        
        // Both caches miss - render the page using PDFium via PdfBackend
        if (!loaded) {
            qDebug() << "[CACHE] Full MISS - rendering page" << m_currentPageId << "via PdfBackend";
            
            PdfBackend& backend = PdfBackend::instance();
            if (!backend.isOpen() || backend.currentPath() != page->sourcePath()) {
                if (!backend.openPdf(page->sourcePath())) {
                    QMessageBox::warning(this, "PDF Not Found",
                        QString("Could not open PDF: %1\n%2")
                        .arg(page->sourcePath(), backend.lastError()));
                    return;
                }
            }
            
            // PdfBackend::renderPage owns all rotation: auto-detect when
            // m_orientationEnabled, otherwise manual override or PDF metadata.
            // The returned image is already in its final orientation, so we
            // cache and display it as-is.
            QImage image = backend.renderPage(page->pdfPageIndex());
            if (image.isNull()) {
                QMessageBox::warning(this, "Render Error",
                    QString("Could not render PDF page: %1").arg(backend.lastError()));
            } else {
                m_renderedPageCache.insert(m_currentPageId, image);
                if (m_project.database()) {
                    m_project.database()->savePageCache(m_currentPageId, image);
                }
                loaded = m_blueprintView->loadFromImage(image, false);

                if (loaded && m_blueprintView->currentPixmap()) {
                    m_pixmapCache.insert(m_currentPageId, *m_blueprintView->currentPixmap());
                }
            }
        }
        
        // Apply cached lines if available
        if (loaded && hasLinesCache) {
            qDebug() << "[TRACK] before setDetectedPdfLines";
            CrashHandler::setLastAction("loadCurrentPage: before setDetectedPdfLines");
            m_blueprintView->setDetectedPdfLines(m_detectedLinesCache[m_currentPageId]);
            qDebug() << "[TRACK] after setDetectedPdfLines";
            CrashHandler::setLastAction("loadCurrentPage: after setDetectedPdfLines");
        }
        qDebug() << "[TRACK] exiting PDF block";
    }
    
    qDebug() << "[TRACK] after PDF block";
    CrashHandler::setLastAction("loadCurrentPage: after PDF block, before calibration");
    
    if (loaded) {
        // Restore calibration for this page
        qDebug() << "[TRACK] setting calibration";
        CrashHandler::setLastAction("loadCurrentPage: setting calibration");
        m_blueprintView->setCalibration(page->calibration());
        
        // Restore items for this page (as Measurement for display)
        qDebug() << "[TRACK] restoring items";
        CrashHandler::setLastAction("loadCurrentPage: restoring items");
        int maxId = 0;
        QVector<TakeoffItem> pageItems = m_project.takeoffItemsForPage(m_currentPageId);
        for (const TakeoffItem& item : pageItems) {
            Measurement m;
            m.setId(item.id());
            m.setPageId(item.pageId());
            m.setType(item.kind() == TakeoffItem::Line ? MeasurementType::Line
            : item.kind() == TakeoffItem::Area ? MeasurementType::Area
            : item.kind() == TakeoffItem::Count ? MeasurementType::Count
            : MeasurementType::Polyline);
            m.setPoints(item.points());
            m.setLengthInches(item.lengthInches());
            m.setSize(item.designation());
            
            m_blueprintView->addMeasurement(m);
            if (!item.points().isEmpty()) {
                m_blueprintView->setMeasurementLabel(
                    item.id(), item.designation(), item.lengthInches(),
                    item.points().first());
            }
            if (item.id() > maxId) {
                maxId = item.id();
            }
        }
        
        // Find the max ID across all items
        for (const TakeoffItem& item : m_project.takeoffItems()) {
            if (item.id() > maxId) {
                maxId = item.id();
            }
        }
        m_blueprintView->setNextMeasurementId(maxId + 1);
        
        // Load text annotations for this page
        qDebug() << "[TRACK] loading text annotations";
        m_blueprintView->clearTextAnnotations();
        QVector<TextAnnotation> annotations = m_project.database()->getTextAnnotationsForPage(m_currentPageId);
        for (const TextAnnotation& annotation : annotations) {
            m_blueprintView->addTextAnnotation(annotation);
        }
        qDebug() << "[TRACK] loaded" << annotations.size() << "text annotations";
        
        // Load OCR text boxes for dimension suggestions (PDF pages only)
        qDebug() << "[TRACK] loading OCR text boxes";
        if (page->type() == Page::Pdf) {
            QFileInfo fileInfo(page->sourcePath());
            if (fileInfo.exists()) {
                const int dpi = 150;  // Standard render DPI
                QVector<ProjectDatabase::TextBox> textBoxes = 
                    m_project.database()->getTextBoxes(
                        page->sourcePath(), 
                        fileInfo.lastModified().toSecsSinceEpoch(),
                        page->pdfPageIndex(), 
                        dpi);
                qDebug() << "[TRACK] got" << textBoxes.size() << "text boxes";
                
                // Transform text box coordinates to match image rotation
                // When orientation detection is disabled, we apply manual override OR PDF metadata rotation
                PdfBackend& backend = PdfBackend::instance();
                if (!backend.isOrientationDetectionEnabled()) {
                    int rotation = backend.getEffectiveRotation(page->pdfPageIndex());
                    
                    if (rotation != 0 && !textBoxes.isEmpty()) {
                        // Get RAW page dimensions directly from PDF (not from cache)
                        double rawWidth = 0, rawHeight = 0;
                        if (backend.getRawPageSize(page->pdfPageIndex(), dpi, rawWidth, rawHeight)) {
                            QSizeF originalSize(rawWidth, rawHeight);
                            
                            qDebug() << "[OVERLAY] Transforming" << textBoxes.size() 
                                     << "text boxes by" << rotation << "degrees"
                                     << "rawSize:" << originalSize;
                            
                            for (ProjectDatabase::TextBox& box : textBoxes) {
                                QRectF rect(box.x_px, box.y_px, box.w_px, box.h_px);
                                QRectF rotated = PageOrientationNormalizer::rotateRect(
                                    rect, originalSize, rotation);
                                box.x_px = rotated.x();
                                box.y_px = rotated.y();
                                box.w_px = rotated.width();
                                box.h_px = rotated.height();
                            }
                        } else {
                            qWarning() << "[OVERLAY] Failed to get raw page size for transformation";
                        }
                    }
                }
                
                m_blueprintView->setOcrTextBoxes(textBoxes);
                qDebug() << "[TRACK] set OCR text boxes";
                
                // Cache dimensions asynchronously on main thread (not background thread)
                // This avoids thread-safety issues with PDFium document access
                QString sourcePath = page->sourcePath();
                int pageIdx = page->pdfPageIndex();
                qDebug() << "[TRACK] scheduling cacheDimensionsForPage";
                QTimer::singleShot(0, this, [this, sourcePath, pageIdx]() {
                    qDebug() << "[TRACK] cacheDimensionsForPage timer fired";
                    cacheDimensionsForPage(sourcePath, pageIdx);
                    qDebug() << "[TRACK] cacheDimensionsForPage complete";
                });
            }
        }
        qDebug() << "[TRACK] loadCurrentPage ending";
    }
    qDebug() << "[TRACK] loadCurrentPage done";
}

void MainWindow::updateItemsPanelForPage()
{
    m_itemsPanel->clearMeasurements();
    
    if (m_currentPageId.isEmpty()) {
        return;
    }
    
    QVector<TakeoffItem> pageItems = m_project.takeoffItemsForPage(m_currentPageId);
    for (const TakeoffItem& item : pageItems) {
        // Convert to Measurement for display
        Measurement m;
        m.setId(item.id());
        m.setPageId(item.pageId());
        m.setType(item.kind() == TakeoffItem::Line ? MeasurementType::Line
            : item.kind() == TakeoffItem::Area ? MeasurementType::Area
            : item.kind() == TakeoffItem::Count ? MeasurementType::Count
            : MeasurementType::Polyline);
        m.setPoints(item.points());
        m.setLengthInches(item.lengthInches());
        m.setSize(item.designation());
        
        m_itemsPanel->addMeasurement(m);
    }
}

void MainWindow::refreshDesignationAutocomplete()
{
    if (m_project.isOpen()) {
        m_propertiesDock->setDesignationList(m_project.allDesignations());
        if (m_itemsPanel) m_itemsPanel->setAvailableDesignations(m_project.allDesignations());
    }
}

// Helper function for updating item display
void MainWindow::updateItemDisplay(int itemId)
{
    const TakeoffItem* item = m_project.findTakeoffItem(itemId);
    if (!item) {
        return;
    }

    // Convert to Measurement for display
    Measurement m;
    m.setId(item->id());
    m.setPageId(item->pageId());
    m.setType(item->kind() == TakeoffItem::Line ? MeasurementType::Line
        : item->kind() == TakeoffItem::Area ? MeasurementType::Area
        : item->kind() == TakeoffItem::Count ? MeasurementType::Count
        : MeasurementType::Polyline);
    m.setPoints(item->points());
    m.setLengthInches(item->lengthInches());
    m.setSize(item->designation());

    // The tree row reflects the item regardless of which page is on screen — the
    // tree can list items from any sheet, so a designation/qty change to an
    // off-page item must still refresh its row.
    m_itemsPanel->updateMeasurement(m);

    // Canvas visuals only exist for the page currently displayed; skip them for
    // items that live on another sheet (their graphics aren't loaded).
    if (m_blueprintView && item->pageId() == m_currentPageId) {
        m_blueprintView->setMeasurementAssigned(item->id(), !item->designation().isEmpty());
        if (!item->points().isEmpty()) {
            m_blueprintView->setMeasurementLabel(
                item->id(), item->designation(), item->lengthInches(),
                item->points().first());
        }
    }
}

void MainWindow::autoImportDefaultShapes()
{
    const bool alreadyHadShapes = m_project.hasShapes();

    if (!alreadyHadShapes) {
        // Import AISC linear shapes from bundled resource
        int imported = m_project.importShapesFromCsv(":/data/aisc-shapes-v15-US.csv");
        if (imported > 0) {
            statusBar()->showMessage(QString("Loaded %1 AISC shapes").arg(imported), 3000);
        }
    }

    // Always ensure area materials (mesh + plate) are present. Insert is
    // idempotent via INSERT OR REPLACE on the designation.
    seedAreaMaterials();

    // Refresh the autocomplete consumers with the merged list.
    m_propertiesDock->setDesignationList(m_project.allDesignations());
    if (m_itemsPanel) m_itemsPanel->setAvailableDesignations(m_project.allDesignations());
}

void MainWindow::seedAreaMaterials()
{
    auto* db = m_project.database();
    if (!db || !db->isOpen()) return;

    // Mesh: priced directly per sqft. Rates pulled from the price book to
    // stay in sync with assemblies.
    struct MeshSeed { QString designation; double ratePerSqft; };
    const MeshSeed meshes[] = {
        { "2x2_0.25_woven_galv", 2.50 },  // CW1: 2x2x1/4 woven crimped (intercrimp) galv
        { "2x2_12ga_galv",  3.50 },
        { "2x4_12ga_galv",  3.20 },
        { "1x1_14ga_galv",  4.20 },
        { "1x1_14ga_ss316", 12.00 },
        { "chainlink_9ga",  1.20 },
        { "chainlink_6ga",  1.60 },
    };
    for (const MeshSeed& m : meshes) {
        // Prefer live price-book rate if set, else fall back to defaults.
        double rate = m.ratePerSqft;
        const PriceBookItem pbi = m_priceBook.findByCode(m.designation);
        if (pbi.type() == PriceBookItem::Type::MeshByArea && pbi.rate() > 0) {
            rate = pbi.rate();
        }
        db->insertAreaShape(m.designation, "MESH", 0.0, rate);
    }

    // Plate steel: lb/sqft based on steel density (0.2836 lb/in^3) x thickness.
    // Cost = area_sqft * lb_per_sqft * global $/lb.
    struct PlateSeed { QString designation; double thicknessIn; };
    const PlateSeed plates[] = {
        { "PL 1/8",  0.125 },
        { "PL 3/16", 0.1875 },
        { "PL 1/4",  0.25 },
        { "PL 3/8",  0.375 },
        { "PL 1/2",  0.5 },
        { "PL 5/8",  0.625 },
        { "PL 3/4",  0.75 },
        { "PL 1",    1.0 },
    };
    const double steelDensityLbPerCuIn = 0.2836;
    for (const PlateSeed& p : plates) {
        const double lbPerSqIn = steelDensityLbPerCuIn * p.thicknessIn;
        const double lbPerSqft = lbPerSqIn * 144.0;
        db->insertAreaShape(p.designation, "PLATE", lbPerSqft, 0.0);
    }

    // Count item types (EA tally — shapeType COUNT). The Shape box is editable so
    // users can type their own; these are common fab count items to start from.
    static const char* const counts[] = {
        "BOLT", "ANCHOR BOLT", "NUT", "WASHER", "PAD EYE", "CLIP",
        "HANGER", "HINGE", "LATCH", "STIFFENER", "HOLE", "DOOR"
    };
    for (const char* c : counts) {
        db->insertAreaShape(QString::fromLatin1(c), "COUNT", 0.0, 0.0);
    }
}

// ============================================================================
// Tools Menu Slots
// ============================================================================

void MainWindow::onSnapToggled(bool enabled)
{
    m_blueprintView->setSnapEnabled(enabled);
    if (enabled) {
        updateStatusBar("Snap enabled - hover near PDF lines to snap");
    } else {
        updateStatusBar("Snap disabled");
    }
}

void MainWindow::onExtractPdfText()
{
    if (!m_project.isOpen()) {
        QMessageBox::warning(this, "No Project", 
            "Please open or create a project first.");
        return;
    }

    // Trigger extraction for all PDF pages using new pipeline
    m_textPipeline->processProject(m_project.database(), m_project.pages());
}

void MainWindow::onExtractionStarted(int totalPages)
{
    if (totalPages > 0) {
        m_extractionStatusLabel->setText(QString("Extracting text... (0/%1)").arg(totalPages));
        m_extractionStatusLabel->setVisible(true);
    }
}

void MainWindow::onPageExtracted(int currentPage, int totalPages, const QString& pageId)
{
    Q_UNUSED(pageId)
    m_extractionStatusLabel->setText(QString("Extracting text... (%1/%2)").arg(currentPage).arg(totalPages));
    
    // Update search dock if it's open (results will improve as extraction progresses)
    if (m_textSearchDock->isVisible()) {
        // Trigger a refresh if there's an active search
        // (The search will automatically include newly extracted text)
    }
}

void MainWindow::onExtractionFinished(int totalExtracted)
{
    m_extractionStatusLabel->setVisible(false);
    
    if (totalExtracted > 0) {
        statusBar()->showMessage(QString("Extracted text from %1 PDF page(s)").arg(totalExtracted), 3000);
    }
}

void MainWindow::onExtractionError(const QString& errorMessage)
{
    m_extractionStatusLabel->setVisible(false);
    statusBar()->showMessage(QString("Extraction error: %1").arg(errorMessage), 5000);
}

void MainWindow::onTextSearchPageRequested(const QString& pageId, const QString& searchQuery,
                                           const QString& highlightColor, int localIndex)
{
    if (searchQuery.isEmpty()) {
        return;
    }
    
    // Store pending values for debounced execution
    m_pendingPageId = pageId;
    m_pendingSearchQuery = searchQuery;
    m_pendingHighlightColor = highlightColor;
    m_pendingLocalIndex = localIndex;
    m_currentHighlightQuery = searchQuery;
    
    // Check if we need to switch pages
    bool needsPageSwitch = (pageId != m_currentPageId);
    
    if (needsPageSwitch) {
        // Save current zoom level BEFORE switching pages (restore AFTER loadCurrentPage)
        double savedZoom = m_blueprintView ? m_blueprintView->transform().m11() : 1.0;
        perfLog(QString("[PERF] Page switch - saving zoom: %1").arg(savedZoom));
        m_pageSwitchSavedZoom = savedZoom;
        m_hasSavedZoomForSwitch = (savedZoom > 0.2);
        // NOTE: Do NOT set m_pageSwitchInProgress here - onPageSelected will set it
        // Setting it here would block onPageSelected from running!
        m_pageSwitchTargetId = pageId;
        
        // Need to switch pages first
        if (m_pagesPanel) {
            m_pagesPanel->selectPage(pageId);
        }
        
        // Use longer delay for page switch + debounce
        m_highlightDebounceTimer->setInterval(150);
    } else {
        // Same page - 50ms debounce
        m_highlightDebounceTimer->setInterval(50);
    }
    
    // Start/restart debounce timer (cancels any pending operation)
    m_highlightDebounceTimer->start();
}

void MainWindow::applyPendingHighlight()
{
    QElapsedTimer timer;
    timer.start();
    
    // Prevent re-entrant calls
    if (m_applyingHighlights) {
        perfLog("[PERF] BLOCKED - already applying");
        return;
    }

    // Don't apply highlights while a page is switching/loading.
    if (m_pageSwitchInProgress || m_opState.isBusy()) {
        perfLog("[PERF] BLOCKED - operation in progress: " + 
                (m_opState.currentOperation.isEmpty() ? "page switch" : m_opState.currentOperation));
        if (m_highlightDebounceTimer) {
            m_highlightDebounceTimer->setInterval(80);
            m_highlightDebounceTimer->start();
        }
        return;
    }
    // Only apply when we're on the correct page
    if (!m_pendingPageId.isEmpty() && m_pendingPageId != m_currentPageId) {
        perfLog("[PERF] BLOCKED - pendingPageId != currentPageId");
        if (m_highlightDebounceTimer) {
            m_highlightDebounceTimer->setInterval(80);
            m_highlightDebounceTimer->start();
        }
        return;
    }
    
    // Check if we have a valid pending search
    if (m_pendingSearchQuery.isEmpty() || m_pendingLocalIndex < 0) {
        perfLog("[PERF] No valid pending search");
        return;
    }
    
    m_applyingHighlights = true;
    
    Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        m_applyingHighlights = false;
        return;
    }
    
    // Build cache key for this page+query combination
    QString cacheKey = m_currentPageId + "|" + m_pendingSearchQuery;
    
    // Clear cache if query changed
    if (m_pendingSearchQuery != m_cachedSearchQuery) {
        m_findTextRectsCache.clear();
        m_cachedSearchQuery = m_pendingSearchQuery;
    }
    
    // Check cache first, only call findTextRects if needed
    QVector<QRectF> rects;
    bool cacheHit = false;
    
    if (m_findTextRectsCache.contains(cacheKey)) {
        rects = m_findTextRectsCache[cacheKey];
        cacheHit = true;
    } else {
        // Cache miss - search using PdfBackend (PDFium)
        PdfBackend& backend = PdfBackend::instance();
        if (!backend.isOpen() || backend.currentPath() != page->sourcePath()) {
            backend.openPdf(page->sourcePath());
        }
        rects = backend.findText(page->pdfPageIndex(), m_pendingSearchQuery);
        m_findTextRectsCache[cacheKey] = rects;
    }
    
    perfLog(QString("[PERF] Cache:%1 findTextRects:%2 rects for '%3'")
            .arg(cacheHit ? "HIT" : "MISS").arg(rects.size()).arg(m_pendingSearchQuery));
    
    if (!rects.isEmpty() && m_blueprintView) {
        // Use the local index (how many results on THIS page came before this one)
        int safeIndex = qBound(0, m_pendingLocalIndex, rects.size() - 1);
        
        // Store the current highlight rect for potential bookmarking
        m_currentHighlightRect = rects[safeIndex];
        
        perfLog(QString("[PERF] Applying highlight: localIndex=%1, safeIndex=%2, rects=%3")
                .arg(m_pendingLocalIndex).arg(safeIndex).arg(rects.size()));
        
        // Highlight ALL matches on this page, but pan to the selected one
        m_blueprintView->setTextHighlightAtIndex(rects, safeIndex, m_pendingHighlightColor, true);
    } else {
        perfLog(QString("[PERF] No highlights: rects=%1 blueprintView=%2")
                .arg(rects.size()).arg(m_blueprintView ? "valid" : "null"));
    }
    
    perfLog(QString("[PERF] applyPendingHighlight total:%1ms").arg(timer.elapsed()));
    
    m_applyingHighlights = false;
}

void MainWindow::onRectCountsRequested(const QString& query, const QStringList& pageIds)
{
    QMap<QString, int> pageRectCounts;
    QMap<QString, int> pageIndices;
    
    // Use PdfBackend (PDFium) for text search
    PdfBackend& backend = PdfBackend::instance();
    
    for (const QString& pageId : pageIds) {
        Page* page = m_project.findPage(pageId);
        if (!page || page->type() != Page::Pdf) {
            continue;
        }
        
        // Ensure correct PDF is open
        if (!backend.isOpen() || backend.currentPath() != page->sourcePath()) {
            backend.openPdf(page->sourcePath());
        }
        
        // Use findText to get actual occurrence count
        QVector<QRectF> rects = backend.findText(page->pdfPageIndex(), query);
        
        pageRectCounts[pageId] = rects.size();
        pageIndices[pageId] = page->pdfPageIndex();
        
        // Also cache these results for later navigation
        QString cacheKey = pageId + "|" + query;
        m_findTextRectsCache[cacheKey] = rects;
    }
    
    // Update cached query
    m_cachedSearchQuery = query;
    
    // Send counts back to TextSearchDock
    m_textSearchDock->setPageRectCounts(query, pageRectCounts, pageIndices);
}

void MainWindow::onSaveCurrentHighlight()
{
    if (m_currentPageId.isEmpty() || m_currentHighlightRect.isEmpty()) {
        QMessageBox::information(this, "Save Bookmark", 
            "No highlight to save. Search for text first, then click Save.");
        return;
    }
    
    // Show save dialog
    SaveHighlightDialog dialog(this);
    dialog.setName(m_currentHighlightQuery);  // Default name to search query
    dialog.setCategories(m_project.database()->getHighlightCategories());
    
    if (dialog.exec() == QDialog::Accepted) {
        ProjectDatabase::SavedHighlight highlight;
        highlight.pageId = m_currentPageId;
        highlight.category = dialog.category();
        highlight.name = dialog.name();
        highlight.notes = dialog.notes();
        highlight.x = m_currentHighlightRect.x();
        highlight.y = m_currentHighlightRect.y();
        highlight.w = m_currentHighlightRect.width();
        highlight.h = m_currentHighlightRect.height();
        highlight.color = dialog.color();
        highlight.isTodo = dialog.isTodo();
        
        int id = m_project.database()->saveHighlight(highlight);
        if (id >= 0) {
            m_bookmarksPanel->refresh();
            updateStatusBar("Bookmark saved");
        } else {
            QMessageBox::warning(this, "Error", "Failed to save bookmark.");
        }
    }
}

void MainWindow::onBookmarkClicked(const QString& pageId, const QRectF& rect, const QString& color)
{
    // Switch to the page
    m_pagesPanel->selectPage(pageId);
    
    // Wait for page to load, then highlight and pan to the bookmark
    QTimer::singleShot(150, this, [this, rect, color]() {
        QVector<QRectF> rects;
        rects.append(rect);
        m_blueprintView->setTextHighlightAtIndex(rects, 0, color, true);
    });
}

void MainWindow::onAddBookmarkRequested()
{
    // Check if we have a current highlight to save
    if (m_currentHighlightRect.isEmpty()) {
        QMessageBox::information(this, "Add Bookmark", 
            "Search for text first to create a highlight, then save it as a bookmark.");
        return;
    }
    
    onSaveCurrentHighlight();
}

void MainWindow::onTradeLensFindingSelected(int pageIndex, QRectF bbox, QStringList topTerms)
{
    CrashHandler::setLastAction("onTradeLensFindingSelected: entry");
    
    // Find the page with this pageIndex
    QString targetPageId;
    QString sourcePath;
    for (const Page& page : m_project.pages()) {
        if (page.type() == Page::Pdf && page.pdfPageIndex() == pageIndex) {
            targetPageId = page.id();
            sourcePath = page.sourcePath();
            break;
        }
    }
    
    if (targetPageId.isEmpty()) {
        qWarning() << "TradeLens: Could not find page with index" << pageIndex;
        return;
    }
    
    // Use PdfBackend::findText() to get ACCURATE bounding box for highlighting
    // This is the same method used by the working text search
    // IMPORTANT: Only highlight if we can actually find the keyword in the PDF!
    QRectF accurateBbox;
    QString foundTerm;
    if (!topTerms.isEmpty() && !sourcePath.isEmpty()) {
        // Use PdfBackend (PDFium) for text search
        PdfBackend& backend = PdfBackend::instance();
        if (!backend.isOpen() || backend.currentPath() != sourcePath) {
            backend.openPdf(sourcePath);
        }
        
        // Try each top term until we find one with a match
        for (const QString& term : topTerms) {
            if (term.isEmpty()) continue;
            
            QVector<QRectF> rects = backend.findText(pageIndex, term);
            if (!rects.isEmpty()) {
                // Find the rect closest to the approximate bbox center
                QPointF targetCenter = bbox.center();
                double bestDist = std::numeric_limits<double>::max();
                
                for (const QRectF& rect : rects) {
                    double dx = rect.center().x() - targetCenter.x();
                    double dy = rect.center().y() - targetCenter.y();
                    double dist = std::sqrt(dx*dx + dy*dy);
                    if (dist < bestDist) {
                        bestDist = dist;
                        accurateBbox = rect;
                        foundTerm = term;
                    }
                }
                
                if (accurateBbox.isValid()) {
                    qDebug() << "[TradeLens] Found accurate bbox for" << term << "at" << accurateBbox;
                    break;
                }
            }
        }
    }
    
    // If we couldn't find ANY of the keywords on this page, it's a false positive
    if (!accurateBbox.isValid()) {
        qWarning() << "[TradeLens] FALSE POSITIVE: Keywords" << topTerms << "not found on page" << pageIndex;
        statusBar()->showMessage(QString("Could not find '%1' on this page - may be a false positive")
                                 .arg(topTerms.isEmpty() ? "keyword" : topTerms.first()), 5000);
        return;  // Don't navigate to a false positive
    }
    
    qDebug() << "[TradeLens] Verified finding:" << foundTerm << "at" << accurateBbox;
    
    // Check if we need to switch pages
    bool needPageSwitch = (targetPageId != m_currentPageId);
    
    if (needPageSwitch) {
        CrashHandler::setLastAction("onTradeLensFindingSelected: switching page");
        
        // Save current zoom for page switch
        if (m_blueprintView) {
            QTransform t = m_blueprintView->transform();
            m_pageSwitchSavedZoom = t.m11();
            m_hasSavedZoomForSwitch = true;
        }
        
        // Navigate to page - this is async, so defer the highlight
        m_pagesPanel->selectPage(targetPageId);
        
        // SAFETY: Defer highlight until after page loads completely
        // Store pending highlight info and apply it when page switch completes
        m_pendingTradeLensHighlight = accurateBbox;
        m_hasPendingTradeLensHighlight = true;
        
        // Apply after a delay, checking if page switch is complete
        QPointer<MainWindow> safeThis = this;
        QRectF savedBbox = accurateBbox;
        
        // Helper to apply highlight safely
        auto applyHighlight = [safeThis, savedBbox]() {
            if (!safeThis) return;
            
            // SAFETY: Skip if any blocking operation is in progress
            if (safeThis->m_opState.isBusy() || safeThis->m_pageSwitchInProgress) {
                qDebug() << "[TradeLens] Highlight skipped - operation in progress:" 
                         << safeThis->m_opState.currentOperation;
                return;
            }
            
            if (!safeThis->m_blueprintView || !safeThis->m_blueprintView->scene()) {
                qWarning() << "[TradeLens] Highlight skipped - view/scene null";
                return;
            }
            
            try {
                CrashHandler::setLastAction("onTradeLensFindingSelected: applying deferred highlight");
                safeThis->m_blueprintView->clearTradeLensHighlight();
                safeThis->m_blueprintView->setTradeLensHighlight(savedBbox);
                safeThis->m_blueprintView->zoomToBbox(savedBbox, 100.0);
                safeThis->m_hasPendingTradeLensHighlight = false;
                CrashHandler::setLastAction("onTradeLensFindingSelected: deferred highlight applied");
            } catch (const std::exception& e) {
                qCritical() << "[TradeLens] Highlight exception:" << e.what();
            } catch (...) {
                qCritical() << "[TradeLens] Highlight unknown exception";
            }
        };
        
        // Try after 500ms, then 1000ms, then 1500ms if page switch is still in progress
        QTimer::singleShot(500, this, [safeThis, savedBbox, applyHighlight]() {
            if (!safeThis) return;
            if (!safeThis->m_pageSwitchInProgress) {
                applyHighlight();
            } else {
                // Retry after another 500ms
                QTimer::singleShot(500, safeThis, [safeThis, savedBbox, applyHighlight]() {
                    if (!safeThis) return;
                    if (!safeThis->m_pageSwitchInProgress) {
                        applyHighlight();
                    } else {
                        // Final retry
                        QTimer::singleShot(500, safeThis, applyHighlight);
                    }
                });
            }
        });
    } else {
        // Same page - apply immediately
        CrashHandler::setLastAction("onTradeLensFindingSelected: immediate highlight");
        if (m_blueprintView) {
            m_blueprintView->clearTradeLensHighlight();
            m_blueprintView->setTradeLensHighlight(accurateBbox);
            m_blueprintView->zoomToBbox(accurateBbox, 100.0);
        }
    }
}

void MainWindow::onManageKeywordLists()
{
    KeywordListManager dialog(this);
    
    // Connect to refresh TradeLensDock when lists change
    connect(&dialog, &KeywordListManager::listsChanged, this, [this]() {
        if (m_tradeLensDock) {
            m_tradeLensDock->refreshKeywordLists();
        }
    });
    
    dialog.exec();
}

void MainWindow::onParametricModeling()
{
    // Create and show the parametric modeling window
    ParametricModelingWindow* modelingWindow = new ParametricModelingWindow(this);
    modelingWindow->setAttribute(Qt::WA_DeleteOnClose);
    modelingWindow->show();
}

void MainWindow::onTestHighlight()
{
    // Clear debug log first
    QFile::remove("highlight_debug.log");
    
    // Check if we have a PDF page loaded
    Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        QMessageBox::information(this, "Test Highlight", 
            "Please open a PDF first.\n\n"
            "Use File -> Add PDF to add a PDF to the project,\n"
            "then select it in the Pages panel.");
        return;
    }
    
    // Ask for search term
    bool ok;
    QString query = QInputDialog::getText(this, "Test Highlight",
        "Enter search term to test:\n(Try common words like 'the', 'and', 'PDF')",
        QLineEdit::Normal, "PDF", &ok);
    
    if (!ok || query.isEmpty()) {
        return;
    }
    
    // Run the search using PdfBackend (PDFium)
    statusBar()->showMessage(QString("Testing highlight for '%1'...").arg(query));
    
    PdfBackend& backend = PdfBackend::instance();
    if (!backend.isOpen() || backend.currentPath() != page->sourcePath()) {
        backend.openPdf(page->sourcePath());
    }
    QVector<QRectF> rects = backend.findText(page->pdfPageIndex(), query);
    
    if (rects.isEmpty()) {
        QMessageBox::warning(this, "Test Highlight",
            QString("No results found for '%1'.\n\n"
                "Possible reasons:\n"
                "- The PDF has no text layer (scanned image)\n"
                "- The search term doesn't exist on this page\n"
                "- Check highlight_debug.log for details").arg(query));
        statusBar()->showMessage("Test failed: no results", 5000);
        return;
    }
    
    // Show results
    QString resultMsg = QString("Found %1 match(es) for '%2':\n\n").arg(rects.size()).arg(query);
    for (int i = 0; i < qMin(rects.size(), 5); ++i) {
        resultMsg += QString("  %1: (%2, %3) size %4x%5\n")
            .arg(i + 1)
            .arg(rects[i].x(), 0, 'f', 1)
            .arg(rects[i].y(), 0, 'f', 1)
            .arg(rects[i].width(), 0, 'f', 1)
            .arg(rects[i].height(), 0, 'f', 1);
    }
    if (rects.size() > 5) {
        resultMsg += QString("  ... and %1 more\n").arg(rects.size() - 5);
    }
    resultMsg += "\nClick OK to draw highlights.";
    
    QMessageBox::information(this, "Test Highlight", resultMsg);
    
    // Draw the highlights
    m_blueprintView->setTextHighlights(rects);
    
    statusBar()->showMessage(QString("Drew %1 highlight(s). Check highlight_debug.log for details.").arg(rects.size()), 10000);
}

void MainWindow::onRunBenchmark()
{
    Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        QMessageBox::information(this, "Performance Benchmark", 
            "Please open a PDF first.\n\n"
            "Use File -> Add PDF to add a PDF to the project,\n"
            "then select it in the Pages panel.");
        return;
    }
    
    QString pdfPath = page->sourcePath();
    
    // Ask for iterations
    bool ok;
    int iterations = QInputDialog::getInt(this, "Performance Benchmark",
        "Number of iterations per test:", 10, 1, 100, 1, &ok);
    
    if (!ok) {
        return;
    }
    
    statusBar()->showMessage("Running performance benchmark...");
    QApplication::processEvents();
    
    // Run benchmark
    PerformanceBenchmark benchmark;
    PerformanceBenchmark::BenchmarkReport report = benchmark.runFullBenchmark(this, pdfPath, iterations);
    
    // Save report
    benchmark.saveReport(report, "benchmark_report.json");
    
    // Show results dialog
    QString resultMsg = QString("Performance Benchmark Complete\n\n"
        "Overall Score: %1 / 100\n\n"
        "Results:\n").arg(report.overallScore, 0, 'f', 1);
    
    for (const auto& result : report.results) {
        resultMsg += QString("  %1: avg %2 ms\n")
            .arg(result.operation, -25)
            .arg(result.avgMs, 0, 'f', 1);
    }
    
    if (!report.optimizationSuggestions.isEmpty()) {
        resultMsg += "\nSuggestions:\n";
        for (const QString& s : report.optimizationSuggestions) {
            resultMsg += QString("  • %1\n").arg(s);
        }
    }
    
    resultMsg += "\nReport saved to benchmark_report.json";
    
    QMessageBox::information(this, "Performance Benchmark", resultMsg);
    statusBar()->showMessage("Benchmark complete - report saved to benchmark_report.json", 5000);
}

void MainWindow::onEnableDebugLogging(bool enabled)
{
    DebugLogger::instance().setEnabled(enabled);
    if (enabled) {
        statusBar()->showMessage("Debug logging enabled - writing to debug.log", 3000);
        DEBUG_LOG("MAIN", "Debug logging enabled by user");
    } else {
        statusBar()->showMessage("Debug logging disabled", 3000);
    }
}

void MainWindow::onClearDebugLog()
{
    DebugLogger::instance().clear();
    statusBar()->showMessage("Debug log cleared", 3000);
}

void MainWindow::onRunZoomTest()
{
    if (!m_zoomTestHarness) {
        QMessageBox::warning(this, "Zoom Test", "Test harness not initialized.");
        return;
    }
    
    // Enable logging for the test
    bool wasEnabled = DebugLogger::instance().isEnabled();
    DebugLogger::instance().setEnabled(true);
    DebugLogger::instance().clear();
    
    DEBUG_LOG("MAIN", "Starting zoom test suite from menu");
    
    // Run all tests
    QVector<ZoomTestHarness::TestResult> results = m_zoomTestHarness->runAllTests();
    
    // Generate and show report
    QString report = m_zoomTestHarness->generateReport(results);
    m_zoomTestHarness->writeReportToFile(results, "zoom_test_report.txt");
    
    // Count results
    int passed = 0, failed = 0;
    for (const auto& r : results) {
        if (r.passed) passed++;
        else failed++;
    }
    
    // Show summary
    QString summary = QString("Zoom Test Results\n\n"
                             "Passed: %1\n"
                             "Failed: %2\n\n"
                             "Full report saved to: zoom_test_report.txt\n"
                             "Debug log saved to: debug.log")
                      .arg(passed).arg(failed);
    
    if (failed > 0) {
        QMessageBox::warning(this, "Zoom Test Results", summary + "\n\n" + report);
    } else {
        QMessageBox::information(this, "Zoom Test Results", summary);
    }
    
    // Restore logging state
    if (!wasEnabled) {
        DebugLogger::instance().setEnabled(false);
    }
    
    statusBar()->showMessage(QString("Zoom tests completed: %1 passed, %2 failed").arg(passed).arg(failed), 5000);
}

// =============================================================================
// Test Control API (for UITestController)
// =============================================================================

bool MainWindow::loadPdfForTest(const QString& path)
{
    if (!QFile::exists(path)) {
        return false;
    }
    
    // Create new project if none exists
    if (!m_project.isOpen()) {
        QString dbPath = QDir::temp().filePath("test_project.takeoff.db");
        QFile::remove(dbPath);  // Clean start
        m_project.create(dbPath);
        
        // Initialize docks with database
        if (m_textSearchDock) m_textSearchDock->setDatabase(m_project.database());
        if (m_bookmarksPanel) m_bookmarksPanel->setDatabase(m_project.database());
        if (m_tradeLensDock) m_tradeLensDock->setDatabase(m_project.database());
    }
    
    // Add the PDF using PdfBackend (PDFium)
    QFileInfo fi(path);
    
    PdfBackend& backend = PdfBackend::instance();
    if (!backend.openPdf(path)) {
        return false;
    }
    
    int pdfPageCount = backend.pageCount();
    if (pdfPageCount == 0) {
        return false;
    }
    
    // Add ALL pages from the PDF
    QVector<Page> newPages;
    for (int i = 0; i < pdfPageCount; i++) {
        Page page;
        page.setId(QUuid::createUuid().toString(QUuid::WithoutBraces));
        page.setType(Page::Pdf);
        page.setSourcePath(path);
        page.setPdfPageIndex(i);
        page.setPdfTotalPages(pdfPageCount);
        page.setDisplayName(QString("%1 (p.%2/%3)").arg(fi.fileName()).arg(i + 1).arg(pdfPageCount));
        
        m_project.addPage(page);
        m_pagesPanel->addPage(page);
        newPages.append(page);
    }
    
    // Select first page
    if (!newPages.isEmpty()) {
        m_pagesPanel->selectPage(newPages.first().id());
    }
    
    // Wait for page to load
    QApplication::processEvents();
    
    // Trigger text extraction for all new pages
    m_textPipeline->processPages(m_project.database(), newPages);
    
    return true;
}

int MainWindow::performSearchForTest(const QString& query)
{
    if (!m_textSearchDock || query.isEmpty()) {
        return 0;
    }
    
    // Access the search edit and trigger search
    // We need to find the line edit and set text, then trigger search
    QLineEdit* searchEdit = m_textSearchDock->findChild<QLineEdit*>();
    if (searchEdit) {
        searchEdit->setText(query);
        searchEdit->returnPressed();  // Trigger search
        
        // Wait for search to complete
        QApplication::processEvents();
        QThread::msleep(200);
        QApplication::processEvents();
        
        // Count results
        QListWidget* resultsList = m_textSearchDock->findChild<QListWidget*>();
        if (resultsList) {
            return resultsList->count();
        }
    }
    
    return 0;
}

bool MainWindow::clickSearchResultForTest(int index)
{
    if (!m_textSearchDock) {
        return false;
    }
    
    QListWidget* resultsList = m_textSearchDock->findChild<QListWidget*>();
    if (!resultsList || index < 0 || index >= resultsList->count()) {
        return false;
    }
    
    // Select and click the item
    resultsList->setCurrentRow(index);
    QListWidgetItem* item = resultsList->item(index);
    if (item) {
        emit resultsList->itemClicked(item);
        
        // Wait for zoom animation
        QApplication::processEvents();
        QThread::msleep(300);
        QApplication::processEvents();
        
        return true;
    }
    
    return false;
}

int MainWindow::getPageCountForTest() const
{
    return m_project.pages().size();
}

PageOrientationResult MainWindow::getCurrentPageOrientationForTest() const
{
    if (m_currentPageId.isEmpty()) {
        return PageOrientationResult();
    }
    
    const Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        return PageOrientationResult();
    }
    
    return PdfBackend::instance().getPageOrientation(page->pdfPageIndex());
}

bool MainWindow::rotateCurrentPageClockwiseForTest()
{
    if (m_currentPageId.isEmpty()) {
        return false;
    }
    
    const Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        return false;
    }
    
    PdfBackend::instance().rotatePageClockwise(page->pdfPageIndex());
    
    // Reload page to apply rotation
    loadCurrentPage();
    QApplication::processEvents();
    
    return true;
}

bool MainWindow::rotateCurrentPageCounterClockwiseForTest()
{
    if (m_currentPageId.isEmpty()) {
        return false;
    }
    
    const Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        return false;
    }
    
    PdfBackend::instance().rotatePageCounterClockwise(page->pdfPageIndex());
    
    // Reload page to apply rotation
    loadCurrentPage();
    QApplication::processEvents();
    
    return true;
}

QSizeF MainWindow::getCurrentPageSizeForTest() const
{
    if (m_currentPageId.isEmpty()) {
        return QSizeF();
    }
    
    const Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        return QSizeF();
    }
    
    return PdfBackend::instance().pageSizePx(page->pdfPageIndex());
}

QImage MainWindow::getCurrentPageRenderedImageForTest() const
{
    if (m_currentPageId.isEmpty()) {
        return QImage();
    }
    
    const Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        return QImage();
    }
    
    return PdfBackend::instance().renderPage(page->pdfPageIndex());
}

bool MainWindow::selectPageForTest(int index)
{
    const auto& pages = m_project.pages();
    if (index < 0 || index >= pages.size()) {
        return false;
    }
    
    // Simulate clicking on the page in the list
    QString pageId = pages[index].id();
    onPageSelected(pageId);
    return true;
}

void MainWindow::clearPageCacheForTest(int pageIndex)
{
    const auto& pages = m_project.pages();
    if (pageIndex < 0 || pageIndex >= pages.size()) {
        return;
    }
    
    QString pageId = pages[pageIndex].id();
    m_renderedPageCache.remove(pageId);
    
    if (m_project.database()) {
        m_project.database()->deletePageCache(pageId);
    }
}

void MainWindow::triggerTradeLensScanForTest()
{
    if (m_tradeLensDock) {
        // Trigger the scan button programmatically
        m_tradeLensDock->startScan();
    }
}

int MainWindow::getTradeLensFindingsCountForTest() const
{
    if (!m_tradeLensDock) return 0;
    
    // Access the findings table
    QTableWidget* table = m_tradeLensDock->findChild<QTableWidget*>();
    if (table) {
        return table->rowCount();
    }
    return 0;
}

bool MainWindow::clickTradeLensFindingForTest(int index)
{
    if (!m_tradeLensDock) return false;
    
    QTableWidget* table = m_tradeLensDock->findChild<QTableWidget*>();
    if (!table || index < 0 || index >= table->rowCount()) {
        return false;
    }
    
    // Simulate clicking the row
    table->selectRow(index);
    emit table->cellClicked(index, 0);
    return true;
}

QRectF MainWindow::getVisibleSceneRect() const
{
    if (!m_blueprintView) {
        return QRectF();
    }
    
    return m_blueprintView->mapToScene(m_blueprintView->viewport()->rect()).boundingRect();
}

double MainWindow::getCurrentZoomLevel() const
{
    if (!m_blueprintView) {
        return 1.0;
    }
    
    return m_blueprintView->transform().m11();
}

QVector<QRectF> MainWindow::getCurrentHighlights() const
{
    if (!m_blueprintView) {
        return QVector<QRectF>();
    }
    
    return m_blueprintView->getTextHighlightRects();
}

void MainWindow::onEnableDuplicateDiagnostics(bool enabled)
{
    DuplicateDiagnostics::instance().setEnabled(enabled);
    if (enabled) {
        DuplicateDiagnostics::instance().clear();
        statusBar()->showMessage(
            QString("Duplicate diagnostics enabled - logging to %1")
            .arg(DuplicateDiagnostics::instance().logFilePath()), 5000);
        DIAG_LOG("MAIN", "=== DUPLICATE DIAGNOSTICS ENABLED ===");
    } else {
        statusBar()->showMessage("Duplicate diagnostics disabled", 3000);
    }
}

void MainWindow::onGenerateDuplicateReport()
{
    // Check if we have a project open
    if (!m_project.isOpen()) {
        QMessageBox::warning(this, "No Project", "Please open a project first.");
        return;
    }
    
    // Ask for search term
    bool ok;
    QString query = QInputDialog::getText(this, "Generate Duplicate Report",
        "Enter search term to analyze:",
        QLineEdit::Normal, "beam", &ok);
    
    if (!ok || query.isEmpty()) {
        return;
    }
    
    statusBar()->showMessage(QString("Generating duplicate report for '%1'...").arg(query));
    QApplication::processEvents();
    
    // Enable diagnostics temporarily
    bool wasEnabled = DuplicateDiagnostics::instance().isEnabled();
    DuplicateDiagnostics::instance().setEnabled(true);
    DuplicateDiagnostics::instance().clear();
    
    DIAG_LOG("REPORT", QString("=== DUPLICATE REPORT FOR '%1' ===").arg(query));
    
    // Search the database directly
    QVector<ProjectDatabase::TextSearchResult> results = 
        m_project.database()->searchTextBoxes(query, 1000);  // Get up to 1000 results
    
    DIAG_LOG("REPORT", QString("Database returned %1 results").arg(results.size()));
    
    // Build detailed report
    QString report;
    QTextStream stream(&report);
    
    stream << "=== DUPLICATE SEARCH RESULTS REPORT ===\n";
    stream << "Search term: " << query << "\n";
    stream << "Total results from DB: " << results.size() << "\n\n";
    
    // Group by page
    QMap<QString, QVector<ProjectDatabase::TextSearchResult>> byPage;
    for (const auto& r : results) {
        byPage[r.pageId].append(r);
    }
    
    stream << "Results by page:\n";
    for (auto it = byPage.begin(); it != byPage.end(); ++it) {
        stream << QString("  Page %1: %2 results\n").arg(it.key()).arg(it.value().size());
    }
    stream << "\n";
    
    // Find duplicates (identical or very close coordinates)
    QVector<QPair<int, int>> duplicatePairs;
    for (int i = 0; i < results.size(); ++i) {
        for (int j = i + 1; j < results.size(); ++j) {
            // Same page check
            if (results[i].pageId != results[j].pageId) continue;
            
            double dx = qAbs(results[i].x - results[j].x);
            double dy = qAbs(results[i].y - results[j].y);
            
            if (dx < 50 && dy < 50) {
                duplicatePairs.append(qMakePair(i, j));
            }
        }
    }
    
    stream << "=== DUPLICATE ANALYSIS ===\n";
    stream << QString("Found %1 duplicate pairs (within 50px)\n\n").arg(duplicatePairs.size());
    
    for (const auto& pair : duplicatePairs) {
        const auto& r1 = results[pair.first];
        const auto& r2 = results[pair.second];
        stream << QString("DUPLICATE PAIR:\n");
        stream << QString("  [%1] text='%2' x=%3 y=%4 page=%5\n")
            .arg(pair.first).arg(r1.snippet).arg(r1.x, 0, 'f', 1).arg(r1.y, 0, 'f', 1).arg(r1.pageId);
        stream << QString("  [%2] text='%3' x=%4 y=%5 page=%6\n")
            .arg(pair.second).arg(r2.snippet).arg(r2.x, 0, 'f', 1).arg(r2.y, 0, 'f', 1).arg(r2.pageId);
        stream << QString("  Distance: dx=%1 dy=%2\n\n")
            .arg(qAbs(r1.x - r2.x), 0, 'f', 1).arg(qAbs(r1.y - r2.y), 0, 'f', 1);
    }
    
    stream << "\n=== ALL RESULTS (first 50) ===\n";
    for (int i = 0; i < qMin(results.size(), 50); ++i) {
        const auto& r = results[i];
        stream << QString("[%1] page=%2 text='%3' x=%4 y=%5 w=%6 h=%7\n")
            .arg(i, 2)
            .arg(r.pageId.left(8))
            .arg(r.snippet)
            .arg(r.x, 0, 'f', 1)
            .arg(r.y, 0, 'f', 1)
            .arg(r.w, 0, 'f', 1)
            .arg(r.h, 0, 'f', 1);
    }
    
    if (results.size() > 50) {
        stream << QString("... and %1 more results\n").arg(results.size() - 50);
    }
    
    // Write to file
    QString reportPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation) 
                        + "/duplicate_report.txt";
    QFile file(reportPath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&file);
        out << report;
        file.close();
    }
    
    DIAG_LOG("REPORT", report);
    
    // Restore diagnostics state
    if (!wasEnabled) {
        DuplicateDiagnostics::instance().setEnabled(false);
    }
    
    // Show summary
    QString summary = QString(
        "Duplicate Report Generated\n\n"
        "Search term: %1\n"
        "Total results: %2\n"
        "Duplicate pairs found: %3\n\n"
        "Report saved to:\n%4\n\n"
        "View the report?")
        .arg(query)
        .arg(results.size())
        .arg(duplicatePairs.size())
        .arg(reportPath);
    
    if (QMessageBox::question(this, "Duplicate Report", summary,
                             QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
        // Open in notepad
        QProcess::startDetached("notepad.exe", QStringList() << reportPath);
    }
    
    statusBar()->showMessage(QString("Report generated: %1 results, %2 duplicates")
                            .arg(results.size()).arg(duplicatePairs.size()), 5000);
}

void MainWindow::onShowEmbeddedTextOverlay(bool enabled)
{
    if (!m_blueprintView) return;
    
    // Simply toggle the overlay - text boxes are already loaded via setOcrTextBoxes()
    // which uses PDFium coordinates (same as search highlights)
    m_blueprintView->setShowEmbeddedTextOverlay(enabled);
    
    if (enabled) {
        statusBar()->showMessage("Text overlay enabled (using PDFium coordinates)", 2000);
    } else {
        statusBar()->showMessage("Text overlay hidden", 2000);
    }
}

// ============================================================================
// View Menu - Orientation Controls
// ============================================================================

void MainWindow::onRotatePageClockwise()
{
    if (!m_project.isOpen() || m_currentPageId.isEmpty()) return;
    
    // Get current page info
    const Page* page = m_project.findPage(m_currentPageId);
    if (!page) return;
    
    if (page->type() != Page::Pdf) {
        statusBar()->showMessage("Rotation is only available for PDF pages", 3000);
        return;
    }
    
    // Apply rotation
    PdfBackend::instance().rotatePageClockwise(page->pdfPageIndex());

    // Invalidate all caches for this page so the next render picks up the
    // new override. PdfBackend::renderPage stores rotation in the image
    // itself, so any stale cache would show the prior orientation.
    m_renderedPageCache.remove(m_currentPageId);
    m_pixmapCache.remove(m_currentPageId);
    if (m_project.database()) {
        m_project.database()->deletePageCache(m_currentPageId);
    }

    loadCurrentPage();
    setModified(true);
    statusBar()->showMessage("Page rotated 90° clockwise", 2000);
}

void MainWindow::onRotatePageCounterClockwise()
{
    if (!m_project.isOpen() || m_currentPageId.isEmpty()) return;
    
    const Page* page = m_project.findPage(m_currentPageId);
    if (!page) return;
    
    if (page->type() != Page::Pdf) {
        statusBar()->showMessage("Rotation is only available for PDF pages", 3000);
        return;
    }
    
    PdfBackend::instance().rotatePageCounterClockwise(page->pdfPageIndex());

    // Invalidate all caches for this page so the next render picks up the
    // new override. PdfBackend::renderPage stores rotation in the image
    // itself, so any stale cache would show the prior orientation.
    m_renderedPageCache.remove(m_currentPageId);
    m_pixmapCache.remove(m_currentPageId);
    if (m_project.database()) {
        m_project.database()->deletePageCache(m_currentPageId);
    }

    loadCurrentPage();
    setModified(true);
    statusBar()->showMessage("Page rotated 90° counter-clockwise", 2000);
}

void MainWindow::onShowOrientationDebug(bool enabled)
{
    if (!m_project.isOpen() || m_currentPageId.isEmpty()) {
        if (enabled) {
            statusBar()->showMessage("Open a project to view orientation debug info", 3000);
        }
        return;
    }
    
    const Page* page = m_project.findPage(m_currentPageId);
    if (!page || page->type() != Page::Pdf) {
        if (enabled) {
            statusBar()->showMessage("Orientation debug is only available for PDF pages", 3000);
        }
        return;
    }
    
    PageOrientationResult orient = PdfBackend::instance().getPageOrientation(page->pdfPageIndex());
    
    if (enabled) {
        QString debugMsg = QString("Orientation: Metadata=%1° Heuristic=%2° (conf=%3) Final=%4° Method=%5 Confidence=%6")
            .arg(orient.metadataRotation)
            .arg(orient.heuristicRotation)
            .arg(orient.heuristicConfidence, 0, 'f', 2)
            .arg(orient.finalRotation)
            .arg(orient.method)
            .arg(orient.confidence, 0, 'f', 2);
        
        if (orient.metadataOverridden) {
            debugMsg += " [Metadata Overridden]";
        }
        
        if (!orient.mainRoiRect.isEmpty()) {
            debugMsg += QString(" ROI=[%1,%2 %3x%4]")
                .arg(orient.mainRoiRect.x(), 0, 'f', 0)
                .arg(orient.mainRoiRect.y(), 0, 'f', 0)
                .arg(orient.mainRoiRect.width(), 0, 'f', 0)
                .arg(orient.mainRoiRect.height(), 0, 'f', 0);
        }
        
        statusBar()->showMessage(debugMsg, 10000);
        qDebug() << "[ORIENTATION DEBUG]" << debugMsg;
        
        // Set ROI overlay in BlueprintView
        m_blueprintView->setOrientationROI(orient.mainRoiRect, orient);
    } else {
        m_blueprintView->clearOrientationROI();
    }
}

void MainWindow::onEnableOrientationDetection(bool enabled)
{
    PdfBackend::instance().setOrientationDetectionEnabled(enabled);

    if (m_project.isOpen() && !m_currentPageId.isEmpty()) {
        // Toggling auto-detection changes the rotation applied by
        // PdfBackend::renderPage. Invalidate ALL rendered/pixmap caches and
        // the DB cache for every page so the new rotation takes effect.
        PdfBackend::instance().clearOrientationCache();
        m_renderedPageCache.clear();
        m_pixmapCache.clear();
        if (m_project.database()) {
            for (const Page& p : m_project.pages()) {
                m_project.database()->deletePageCache(p.id());
            }
        }
        loadCurrentPage();
    }
    
    statusBar()->showMessage(
        enabled ? "Orientation detection enabled" : "Orientation detection disabled", 
        2000);
}

void MainWindow::onClearPageCache()
{
    // Clear all caches
    m_renderedPageCache.clear();
    m_pixmapCache.clear();  // Also clear pixmap cache
    PdfBackend::instance().clearOrientationCache();
    
    // Clear database cache for all pages
    if (m_project.isOpen() && m_project.database()) {
        for (const Page& page : m_project.pages()) {
            m_project.database()->deletePageCache(page.id());
        }
    }
    
    statusBar()->showMessage("Page cache cleared", 2000);
    
    // Reload current page with fresh render
    if (!m_currentPageId.isEmpty()) {
        loadCurrentPage();
    }
}

void MainWindow::onReextractEmbeddedText()
{
    if (!m_project.isOpen() || m_currentPageId.isEmpty() || !m_project.database()) {
        statusBar()->showMessage("No project or page open", 3000);
        return;
    }
    
    const Page* currentPage = nullptr;
    for (const Page& p : m_project.pages()) {
        if (p.id() == m_currentPageId) {
            currentPage = &p;
            break;
        }
    }
    
    if (!currentPage || currentPage->type() != Page::Pdf) {
        statusBar()->showMessage("Current page is not a PDF", 3000);
        return;
    }
    
    if (!PdfiumTextExtractor::isAvailable()) {
        statusBar()->showMessage("PDFium not available", 3000);
        return;
    }
    
    QFileInfo fileInfo(currentPage->sourcePath());
    qint64 sourceMtime = fileInfo.lastModified().toSecsSinceEpoch();
    const int dpi = 150;
    
    // Delete existing cached data
    qDebug() << "[REEXTRACT] Clearing cached embedded text for page" << currentPage->pdfPageIndex();
    m_project.database()->deleteEmbeddedRuns(currentPage->sourcePath(), sourceMtime, 
                                              currentPage->pdfPageIndex(), dpi);
    
    statusBar()->showMessage("Re-extracting embedded text with PDFium...");
    QApplication::processEvents();
    
    // Extract fresh
    PdfiumTextExtractor extractor;
    QVector<TextRun> runs;
    
    if (extractor.extractTextRuns(currentPage->sourcePath(), currentPage->pdfPageIndex(), dpi, runs)) {
        QVector<ProjectDatabase::EmbeddedTextRun> dbRuns;
        for (const TextRun& run : runs) {
            ProjectDatabase::EmbeddedTextRun dbRun;
            dbRun.text = run.text;
            dbRun.rawText = run.rawText;
            dbRun.x_px = run.bboxPx.x();
            dbRun.y_px = run.bboxPx.y();
            dbRun.w_px = run.bboxPx.width();
            dbRun.h_px = run.bboxPx.height();
            dbRuns.append(dbRun);
            
            // Log dimension-like runs
            if (run.text.contains('\'') || run.text.contains('"') || run.text.contains('-')) {
                qDebug() << "[REEXTRACT] Dimension-like run:" << run.text 
                         << "raw:" << run.rawText << "at" << run.bboxPx;
            }
        }
        
        m_project.database()->storeEmbeddedRuns(
            currentPage->sourcePath(), sourceMtime, currentPage->pdfPageIndex(), dpi, dbRuns);
        m_project.database()->storeEmbeddedStatus(
            currentPage->sourcePath(), sourceMtime, currentPage->pdfPageIndex(), dpi,
            dbRuns.isEmpty() ? ProjectDatabase::EmbeddedStatus::Empty 
                             : ProjectDatabase::EmbeddedStatus::Ok);
        
        // Update overlay if visible
        if (m_showEmbeddedTextOverlayAction && m_showEmbeddedTextOverlayAction->isChecked()) {
            m_blueprintView->setEmbeddedTextRuns(dbRuns);
        }
        
        statusBar()->showMessage(QString("Re-extracted %1 text runs with PDFium (gap threshold: 20px)").arg(dbRuns.size()), 5000);
    } else {
        m_project.database()->storeEmbeddedStatus(
            currentPage->sourcePath(), sourceMtime, currentPage->pdfPageIndex(), dpi,
            ProjectDatabase::EmbeddedStatus::Failed);
        statusBar()->showMessage("PDFium extraction failed: " + extractor.lastError(), 5000);
    }
}

// =============================================================================
// Debug Token Overlay Slots
// =============================================================================

/**
 * @brief Convert PDFium SplitReason to display string.
 */
static QString splitReasonToString(SplitReason reason) {
    switch (reason) {
        case SplitReason::AngleMismatch: return "AngleMismatch";
        case SplitReason::LargeGap: return "LargeGap";
        case SplitReason::JitterJump: return "JitterJump";
        case SplitReason::AreaExpansion: return "AreaExpansion";
        case SplitReason::LineBreak: return "LineBreak";
        default: return "";
    }
}

void MainWindow::onShowTextTokens(bool enabled)
{
    if (!m_blueprintView) return;
    
    m_blueprintView->setShowTextTokens(enabled);
    
    // Load tokens if enabling
    if (enabled) {
        // Show inspector dock
        m_tokenInspectorDock->show();
        
        // Build TokenInfo list using PDFium for character-level segmentation
        QVector<TokenInfo> tokens;
        
        // Get current page info
        const Page* currentPage = nullptr;
        for (const Page& p : m_project.pages()) {
            if (p.id() == m_currentPageId) {
                currentPage = &p;
                break;
            }
        }
        
        if (currentPage && currentPage->type() == Page::Pdf) {
            const int dpi = 150;
            
            // Extract using PDFium for full segmentation info
            PdfiumTextExtractor extractor;
            QVector<TextRun> runs;
            
            if (extractor.extractTextRuns(currentPage->sourcePath(), 
                                          currentPage->pdfPageIndex(), dpi, runs)) {
                                          
                // Get page size for bounds checking
                double pageWidthPx = 0, pageHeightPx = 0;
                extractor.getPageSize(currentPage->sourcePath(), 
                                      currentPage->pdfPageIndex(), dpi, 
                                      pageWidthPx, pageHeightPx);
                
                int dimCandidates = 0, outOfBounds = 0;
                double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
                
                for (int i = 0; i < runs.size(); ++i) {
                    const TextRun& run = runs[i];
                    TokenInfo info;
                    info.tokenId = i;
                    info.text = run.text;
                    info.rawText = run.rawText;
                    info.normalizedText = run.text;
                    info.bbox = run.bboxPx;
                    info.angle = run.angle;
                    
                    // Track bbox statistics
                    minX = qMin(minX, run.bboxPx.left());
                    maxX = qMax(maxX, run.bboxPx.right());
                    minY = qMin(minY, run.bboxPx.top());
                    maxY = qMax(maxY, run.bboxPx.bottom());
                    
                    if (run.bboxPx.right() > pageWidthPx + 10 || 
                        run.bboxPx.bottom() > pageHeightPx + 10) {
                        outOfBounds++;
                    }
                    
                    // Compute quality metrics
                    info.length = run.text.length();
                    auto metrics = DimensionSuggester::computeQualityMetrics(run.text);
                    info.digitCount = metrics.digitCount;
                    info.dashCount = metrics.dashCount;
                    info.repeatedCharRuns = metrics.repeatedCharRuns;
                    info.hasLetters = metrics.hasLetters;
                    info.hasQuotes = metrics.hasQuotes;
                    
                    info.charCount = run.charCount;
                    info.medianCharWidth = run.medianCharWidth;
                    info.medianCharHeight = run.medianCharHeight;
                    info.splitReason = splitReasonToString(run.splitReason);
                    
                    // Check if dimension
                    QString patternName;
                    QualityGateResult quality;
                    if (DimensionSuggester::parseWithQuality(run.text, info.parsedInches, 
                                                             patternName, quality)) {
                        info.isDimension = true;
                        info.matchedPattern = patternName;
                        dimCandidates++;
                    } else {
                        info.isDimension = false;
                        info.rejectionReason = quality.rejectionReason;
                    }
                    
                    tokens.append(info);
                }
                
                qDebug() << "[TOKEN OVERLAY] PDFium:" << tokens.size() << "tokens"
                         << "dims=" << dimCandidates;
                qDebug() << "[TOKEN OVERLAY] Page:" << pageWidthPx << "x" << pageHeightPx << "px";
                qDebug() << "[TOKEN OVERLAY] Bbox range: X[" << minX << ".." << maxX << "]"
                         << "Y[" << minY << ".." << maxY << "]"
                         << "out-of-bounds:" << outOfBounds;
                         
                if (outOfBounds > 0) {
                    qWarning() << "[TOKEN OVERLAY] WARNING:" << outOfBounds 
                               << "tokens have coords outside page bounds!";
                }
            } else {
                qWarning() << "[TOKEN OVERLAY] PDFium extraction failed:" << extractor.lastError();
            }
        }
        
        m_blueprintView->setDebugTokens(tokens);
        statusBar()->showMessage(QString("Token overlay: %1 tokens loaded").arg(tokens.size()), 3000);
    } else {
        m_blueprintView->setDebugTokens(QVector<TokenInfo>());
    }
}

void MainWindow::onShowPathOverlay(bool enabled)
{
    if (!m_blueprintView) return;
    
    m_blueprintView->setShowPathOverlay(enabled);
    
    if (enabled) {
        // Extract and classify paths for current page
        const Page* currentPage = nullptr;
        for (const Page& p : m_project.pages()) {
            if (p.id() == m_currentPageId) {
                currentPage = &p;
                break;
            }
        }
        
        if (currentPage && currentPage->type() == Page::Pdf) {
            const int dpi = 150;
            
            // Render page to image
            PdfiumTextExtractor extractor;
            QImage pageImage;
            
            if (extractor.renderPageToImage(currentPage->sourcePath(),
                                            currentPage->pdfPageIndex(), dpi, pageImage)) {
                // Detect lines
                PdfLineDetector detector;
                detector.setMinLineLength(50);
                detector.setDarknessThreshold(100);
                QVector<DetectedLine> lines = detector.detectLines(pageImage);
                
                // Convert to PathPrimitive
                QVector<PathPrimitive> paths;
                paths.reserve(lines.size());
                for (int i = 0; i < lines.size(); ++i) {
                    PathPrimitive path;
                    path.id = i;
                    path.start = lines[i].start;
                    path.end = lines[i].end;
                    path.length = lines[i].length;
                    path.isHorizontal = lines[i].isHorizontal;
                    path.isVertical = lines[i].isVertical;
                    
                    // Calculate angle
                    double dx = path.end.x() - path.start.x();
                    double dy = path.end.y() - path.start.y();
                    path.angle = std::atan2(dy, dx);
                    
                    // Calculate bbox
                    path.bbox = QRectF(
                        qMin(path.start.x(), path.end.x()),
                        qMin(path.start.y(), path.end.y()),
                        std::abs(dx),
                        std::abs(dy));
                    
                    path.type = "line";
                    paths.append(path);
                }
                
                // Get page dimensions
                double pageWidth = 0, pageHeight = 0;
                extractor.getPageSize(currentPage->sourcePath(),
                                      currentPage->pdfPageIndex(), dpi,
                                      pageWidth, pageHeight);
                
                // Get dimension token info for classification
                QVector<QRectF> dimBboxes;
                QVector<double> dimAngles;
                QVector<QRectF> allTextBboxes;
                
                QVector<TextRun> runs;
                if (extractor.extractTextRuns(currentPage->sourcePath(),
                                              currentPage->pdfPageIndex(), dpi, runs)) {
                    for (const TextRun& run : runs) {
                        allTextBboxes.append(run.bboxPx);
                        
                        double inches = 0.0;
                        if (DimensionSuggester::parseToInches(run.text, inches)) {
                            dimBboxes.append(run.bboxPx);
                            dimAngles.append(run.angle);
                        }
                    }
                }
                
                // Classify paths
                LineClassifier classifier;
                classifier.setPageSize(pageWidth, pageHeight);
                classifier.setDimensionTokens(dimBboxes, dimAngles);
                classifier.setTextTokens(allTextBboxes);
                classifier.classifyAll(paths);
                
                // Log classification stats
                int objectCount = 0, borderCount = 0, hatchCount = 0;
                int dimLineCount = 0, extLineCount = 0, leaderCount = 0;
                for (const auto& p : paths) {
                    switch (p.lineType) {
                        case LineType::OBJECT: objectCount++; break;
                        case LineType::BORDER: borderCount++; break;
                        case LineType::HATCH: hatchCount++; break;
                        case LineType::DIMENSION_LINE: dimLineCount++; break;
                        case LineType::EXTENSION_LINE: extLineCount++; break;
                        case LineType::LEADER: leaderCount++; break;
                        default: break;
                    }
                }
                
                qDebug() << "[PATH OVERLAY] Classification:"
                         << "OBJECT=" << objectCount
                         << "BORDER=" << borderCount
                         << "HATCH=" << hatchCount
                         << "DIM=" << dimLineCount
                         << "EXT=" << extLineCount
                         << "LEADER=" << leaderCount;
                
                m_blueprintView->setPathPrimitives(paths);
                statusBar()->showMessage(
                    QString("Path overlay: %1 paths (%2 object, %3 border, %4 hatch)")
                        .arg(paths.size()).arg(objectCount).arg(borderCount).arg(hatchCount),
                    3000);
            } else {
                statusBar()->showMessage("Could not render page for path detection", 3000);
            }
        }
    } else {
        m_blueprintView->setPathPrimitives(QVector<PathPrimitive>());
    }
}

void MainWindow::onShowVectorDimensions(bool enabled)
{
    if (!m_blueprintView) return;
    
    m_blueprintView->setShowVectorDimensions(enabled);
    
    if (enabled) {
        // Detect and classify paths, then run vector dimension detection
        const Page* currentPage = nullptr;
        for (const Page& p : m_project.pages()) {
            if (p.id() == m_currentPageId) {
                currentPage = &p;
                break;
            }
        }
        
        if (currentPage && currentPage->type() == Page::Pdf) {
            const int dpi = 150;
            
            // Render page to image
            PdfiumTextExtractor extractor;
            QImage pageImage;
            
            if (extractor.renderPageToImage(currentPage->sourcePath(),
                                            currentPage->pdfPageIndex(), dpi, pageImage)) {
                // Detect lines
                PdfLineDetector detector;
                detector.setMinLineLength(50);
                detector.setDarknessThreshold(100);
                QVector<DetectedLine> lines = detector.detectLines(pageImage);
                
                // Convert to PathPrimitive
                QVector<PathPrimitive> paths;
                paths.reserve(lines.size());
                for (int i = 0; i < lines.size(); ++i) {
                    PathPrimitive path;
                    path.id = i;
                    path.start = lines[i].start;
                    path.end = lines[i].end;
                    path.length = lines[i].length;
                    path.isHorizontal = lines[i].isHorizontal;
                    path.isVertical = lines[i].isVertical;
                    
                    double dx = path.end.x() - path.start.x();
                    double dy = path.end.y() - path.start.y();
                    path.angle = std::atan2(dy, dx);
                    
                    path.bbox = QRectF(
                        qMin(path.start.x(), path.end.x()),
                        qMin(path.start.y(), path.end.y()),
                        std::abs(dx),
                        std::abs(dy));
                    
                    path.type = "line";
                    paths.append(path);
                }
                
                // Get page dimensions
                double pageWidth = 0, pageHeight = 0;
                extractor.getPageSize(currentPage->sourcePath(),
                                      currentPage->pdfPageIndex(), dpi,
                                      pageWidth, pageHeight);
                
                // Get dimension token info for classification
                QVector<QRectF> dimBboxes;
                QVector<double> dimAngles;
                QVector<QRectF> allTextBboxes;
                
                QVector<TextRun> runs;
                if (extractor.extractTextRuns(currentPage->sourcePath(),
                                              currentPage->pdfPageIndex(), dpi, runs)) {
                    for (const TextRun& run : runs) {
                        allTextBboxes.append(run.bboxPx);
                        
                        double inches = 0.0;
                        if (DimensionSuggester::parseToInches(run.text, inches)) {
                            dimBboxes.append(run.bboxPx);
                            dimAngles.append(run.angle);
                        }
                    }
                }
                
                // Classify paths
                LineClassifier classifier;
                classifier.setPageSize(pageWidth, pageHeight);
                classifier.setDimensionTokens(dimBboxes, dimAngles);
                classifier.setTextTokens(allTextBboxes);
                classifier.classifyAll(paths);
                
                // Now run vector dimension detection
                VectorDimensionDetector vectorDetector;
                vectorDetector.setPixelsPerInch(dpi);  // Use rendering DPI
                
                QVector<DimensionSystem> systems = vectorDetector.detectDimensionSystems(paths);
                
                VectorDimensionDetector::DetectionStats stats = vectorDetector.lastStats();
                qDebug() << "[VECTOR DIM] Detected" << systems.size() << "dimension systems"
                         << "from" << stats.dimensionLines << "dim lines and"
                         << stats.extensionLines << "ext lines";
                
                // Store systems for later access (review dialog)
                m_vectorDimensionSystemsCache[currentPage->id()] = systems;
                m_currentPdfPath = currentPage->sourcePath();
                
                m_blueprintView->setVectorDimensionSystems(systems);
                
                // Connect click signal if not already connected
                static bool connected = false;
                if (!connected) {
                    connect(m_blueprintView, &BlueprintView::vectorDimensionClicked,
                            this, &MainWindow::onVectorDimensionClicked);
                    connected = true;
                }
                
                statusBar()->showMessage(
                    QString("Vector dimension overlay: %1 systems detected (from %2 paths) - Click to review")
                        .arg(systems.size()).arg(paths.size()),
                    3000);
            } else {
                statusBar()->showMessage("Could not render page for vector dimension detection", 3000);
            }
        }
    } else {
        m_blueprintView->setVectorDimensionSystems(QVector<DimensionSystem>());
    }
}

void MainWindow::onVectorDimensionClicked(const QString& vectorDimId)
{
    // Find the dimension system with this ID
    const DimensionSystem* foundSystem = nullptr;
    int pageIndex = 0;
    
    for (auto it = m_vectorDimensionSystemsCache.begin(); it != m_vectorDimensionSystemsCache.end(); ++it) {
        for (const DimensionSystem& sys : it.value()) {
            if (sys.vectorDimId == vectorDimId) {
                foundSystem = &sys;
                pageIndex = sys.pageIndex;
                break;
            }
        }
        if (foundSystem) break;
    }
    
    if (!foundSystem) {
        statusBar()->showMessage("Vector dimension not found: " + vectorDimId.left(12), 3000);
        return;
    }
    
    // Create review dialog
    QDialog dialog(this);
    dialog.setWindowTitle("Vector Dimension Review");
    dialog.setMinimumWidth(400);
    
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    
    // Info group
    QGroupBox* infoGroup = new QGroupBox("Dimension Information");
    QFormLayout* formLayout = new QFormLayout(infoGroup);
    
    formLayout->addRow("ID:", new QLabel(vectorDimId));
    formLayout->addRow("Page:", new QLabel(QString::number(pageIndex)));
    formLayout->addRow("Span (px):", new QLabel(QString::number(foundSystem->spanPixels, 'f', 1)));
    formLayout->addRow("Span (in):", new QLabel(QString::number(foundSystem->spanInches, 'f', 2)));
    formLayout->addRow("Confidence:", new QLabel(QString("%1%").arg(foundSystem->confidence * 100, 0, 'f', 1)));
    formLayout->addRow("Type:", new QLabel(inferredDimTypeToString(foundSystem->type)));
    formLayout->addRow("Orientation:", new QLabel(foundSystem->orientationBucket()));
    
    QString status = foundSystem->manualOverride 
        ? (foundSystem->approved ? "✓ APPROVED" : (foundSystem->rejected ? "✗ REJECTED" : "PENDING"))
        : "PENDING REVIEW";
    QLabel* statusLabel = new QLabel(status);
    if (foundSystem->approved) statusLabel->setStyleSheet("color: green; font-weight: bold;");
    else if (foundSystem->rejected) statusLabel->setStyleSheet("color: red; font-weight: bold;");
    formLayout->addRow("Status:", statusLabel);
    
    layout->addWidget(infoGroup);
    
    // Buttons
    QHBoxLayout* buttonLayout = new QHBoxLayout();
    
    QPushButton* approveBtn = new QPushButton("✅ Approve");
    approveBtn->setStyleSheet("background-color: #4CAF50; color: white; padding: 8px 16px;");
    
    QPushButton* rejectBtn = new QPushButton("❌ Reject");
    rejectBtn->setStyleSheet("background-color: #f44336; color: white; padding: 8px 16px;");
    
    QPushButton* cancelBtn = new QPushButton("Cancel");
    cancelBtn->setStyleSheet("padding: 8px 16px;");
    
    buttonLayout->addWidget(approveBtn);
    buttonLayout->addWidget(rejectBtn);
    buttonLayout->addStretch();
    buttonLayout->addWidget(cancelBtn);
    
    layout->addLayout(buttonLayout);
    
    // Dataset path
    QString datasetPath = "vector_dimension_labels.jsonl";
    
    // Connect buttons
    connect(approveBtn, &QPushButton::clicked, [&]() {
        VectorDimensionLabel label;
        label.pdfPath = m_currentPdfPath;
        label.pageIndex = pageIndex;
        label.vectorDimId = vectorDimId;
        label.inferredInches = foundSystem->spanInches;
        label.confidence = foundSystem->confidence;
        label.approve = true;
        label.timestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
        
        if (VectorDimensionLabelManager::appendLabel(datasetPath, label)) {
            statusBar()->showMessage("✓ Vector dimension APPROVED: " + vectorDimId.left(12), 3000);
            dialog.accept();
        } else {
            QMessageBox::warning(this, "Error", "Could not write to " + datasetPath);
        }
    });
    
    connect(rejectBtn, &QPushButton::clicked, [&]() {
        VectorDimensionLabel label;
        label.pdfPath = m_currentPdfPath;
        label.pageIndex = pageIndex;
        label.vectorDimId = vectorDimId;
        label.inferredInches = foundSystem->spanInches;
        label.confidence = foundSystem->confidence;
        label.approve = false;
        label.timestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
        
        if (VectorDimensionLabelManager::appendLabel(datasetPath, label)) {
            statusBar()->showMessage("✗ Vector dimension REJECTED: " + vectorDimId.left(12), 3000);
            dialog.accept();
        } else {
            QMessageBox::warning(this, "Error", "Could not write to " + datasetPath);
        }
    });
    
    connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);
    
    dialog.exec();
}

void MainWindow::onShowRailRuns(bool enabled)
{
    if (!m_blueprintView) return;
    
    m_blueprintView->setShowRailRuns(enabled);
    
    if (enabled) {
        // Get current page
        const Page* currentPage = nullptr;
        for (const Page& p : m_project.pages()) {
            if (p.id() == m_currentPageId) {
                currentPage = &p;
                break;
            }
        }
        
        if (currentPage && currentPage->type() == Page::Pdf) {
            const int dpi = 150;
            
            // Check cache first
            if (m_railRunsCache.contains(currentPage->id())) {
                m_blueprintView->setRailRuns(m_railRunsCache[currentPage->id()]);
                statusBar()->showMessage(
                    QString("Rail runs overlay: %1 runs (cached)")
                        .arg(m_railRunsCache[currentPage->id()].size()),
                    3000);
                return;
            }
            
            // Render page to image
            PdfiumTextExtractor extractor;
            QImage pageImage;
            
            if (extractor.renderPageToImage(currentPage->sourcePath(),
                                            currentPage->pdfPageIndex(), dpi, pageImage)) {
                // Detect lines
                PdfLineDetector detector;
                detector.setMinLineLength(50);
                detector.setDarknessThreshold(100);
                QVector<DetectedLine> lines = detector.detectLines(pageImage);
                
                // Convert to PathPrimitive
                QVector<PathPrimitive> paths;
                paths.reserve(lines.size());
                for (int i = 0; i < lines.size(); ++i) {
                    PathPrimitive path;
                    path.id = i;
                    path.start = lines[i].start;
                    path.end = lines[i].end;
                    path.length = lines[i].length;
                    path.isHorizontal = lines[i].isHorizontal;
                    path.isVertical = lines[i].isVertical;
                    
                    double dx = path.end.x() - path.start.x();
                    double dy = path.end.y() - path.start.y();
                    path.angle = std::atan2(dy, dx);
                    
                    path.bbox = QRectF(
                        qMin(path.start.x(), path.end.x()),
                        qMin(path.start.y(), path.end.y()),
                        std::abs(dx),
                        std::abs(dy));
                    
                    path.type = "line";
                    paths.append(path);
                }
                
                // Get page dimensions
                double pageWidth = 0, pageHeight = 0;
                extractor.getPageSize(currentPage->sourcePath(),
                                      currentPage->pdfPageIndex(), dpi,
                                      pageWidth, pageHeight);
                
                // Get dimension token info for classification
                QVector<QRectF> dimBboxes;
                QVector<double> dimAngles;
                QVector<QRectF> allTextBboxes;
                
                QVector<TextRun> runs;
                if (extractor.extractTextRuns(currentPage->sourcePath(),
                                              currentPage->pdfPageIndex(), dpi, runs)) {
                    for (const TextRun& run : runs) {
                        allTextBboxes.append(run.bboxPx);
                        
                        double inches = 0.0;
                        if (DimensionSuggester::parseToInches(run.text, inches)) {
                            dimBboxes.append(run.bboxPx);
                            dimAngles.append(run.angle);
                        }
                    }
                }
                
                // Classify paths
                LineClassifier classifier;
                classifier.setPageSize(pageWidth, pageHeight);
                classifier.setDimensionTokens(dimBboxes, dimAngles);
                classifier.setTextTokens(allTextBboxes);
                classifier.classifyAll(paths);
                
                // Build rail graph and construct runs
                RailRunConstructor runConstructor;
                RailRunParams runParams;
                runParams.mergeAngleRad = 0.10;
                runParams.mergeGapPx = 8.0;
                runParams.endpointSnapPx = 2.0;
                runParams.pixelsPerInch = dpi;
                runConstructor.setParams(runParams);
                
                runConstructor.buildGraph(paths, currentPage->pdfPageIndex());
                QVector<RailRun> railRuns = runConstructor.constructRuns();
                
                // Cache the runs
                m_railRunsCache[currentPage->id()] = railRuns;
                
                // Set runs in view
                m_blueprintView->setRailRuns(railRuns);
                
                RailRunConstructor::ConstructionStats stats = runConstructor.lastStats();
                qDebug() << "[RAIL RUNS] Built" << stats.runsDetected << "runs from"
                         << stats.objectPaths << "object paths (of" << paths.size() << "total)";
                qDebug() << "[RAIL RUNS] Nodes:" << stats.nodesCreated 
                         << "Edges:" << stats.edgesCreated
                         << "Corners:" << stats.cornersDetected
                         << "Returns:" << stats.returnsDetected;
                
                statusBar()->showMessage(
                    QString("Rail runs overlay: %1 runs, %2 corners, %3 returns (from %4 object segments)")
                        .arg(railRuns.size())
                        .arg(stats.cornersDetected)
                        .arg(stats.returnsDetected)
                        .arg(stats.objectPaths),
                    3000);
            } else {
                statusBar()->showMessage("Could not render page for rail run detection", 3000);
            }
        }
    } else {
        m_blueprintView->setRailRuns(QVector<RailRun>());
    }
}

void MainWindow::onShowDimensionTokens(bool enabled)
{
    if (!m_blueprintView) return;
    
    m_blueprintView->setShowDimensionTokens(enabled);
    
    // Also ensure tokens are loaded
    if (enabled && !m_showTextTokensAction->isChecked()) {
        onShowTextTokens(true);  // This will load the tokens
        m_showTextTokensAction->setChecked(false);  // But keep text tokens off
        m_blueprintView->setShowTextTokens(false);
    }
    
    if (enabled) {
        m_tokenInspectorDock->show();
        statusBar()->showMessage("Dimension tokens overlay enabled", 2000);
    }
}

void MainWindow::onShowDimensionLinks(bool enabled)
{
    if (!m_blueprintView) return;
    
    m_blueprintView->setShowDimensionLinks(enabled);
    
    if (enabled) {
        statusBar()->showMessage("Dimension links overlay enabled - click a dimension to see candidates", 3000);
    }
}

void MainWindow::onShowSplitBoundaries(bool enabled)
{
    if (!m_blueprintView) return;
    
    m_blueprintView->setShowSplitBoundaries(enabled);
    
    if (enabled) {
        statusBar()->showMessage("Split boundary markers enabled (magenta=angle, cyan=gap, orange=jitter, red=area)", 3000);
    }
}

void MainWindow::onDebugTokenClicked(int tokenId)
{
    qDebug() << "[DEBUG] Token clicked:" << tokenId;
    
    // Show inspector dock if hidden
    m_tokenInspectorDock->show();
    
    // Update selected token in view
    m_blueprintView->setSelectedTokenId(tokenId);
    
    // Get current page info
    const Page* currentPage = nullptr;
    for (const Page& p : m_project.pages()) {
        if (p.id() == m_currentPageId) {
            currentPage = &p;
            break;
        }
    }
    
    if (!currentPage || currentPage->type() != Page::Pdf || !m_project.database()) return;
    
    QFileInfo fileInfo(currentPage->sourcePath());
    if (!fileInfo.exists()) return;
    
    const int dpi = 150;
    QVector<ProjectDatabase::TextBox> boxes = 
        m_project.database()->getTextBoxes(
            currentPage->sourcePath(),
            fileInfo.lastModified().toSecsSinceEpoch(),
            currentPage->pdfPageIndex(),
            dpi);
    
    if (tokenId < 0 || tokenId >= boxes.size()) return;
    
    const ProjectDatabase::TextBox& box = boxes[tokenId];
    
    TokenInfo info;
    info.tokenId = tokenId;
    info.text = box.text;
    info.rawText = box.text;
    info.normalizedText = box.text;
    info.bbox = QRectF(box.x_px, box.y_px, box.w_px, box.h_px);
    info.angle = 0.0;  // TODO: Add angle to TextBox struct
    
    // Compute quality metrics
    info.length = box.text.length();
    auto metrics = DimensionSuggester::computeQualityMetrics(box.text);
    info.digitCount = metrics.digitCount;
    info.dashCount = metrics.dashCount;
    info.repeatedCharRuns = metrics.repeatedCharRuns;
    info.hasLetters = metrics.hasLetters;
    info.hasQuotes = metrics.hasQuotes;
    
    // Segmentation info (estimated from cached data)
    info.charCount = box.text.length();
    info.medianCharWidth = box.w_px / qMax(1, info.charCount);
    info.medianCharHeight = box.h_px;
    info.splitReason = "";  // Not available from cache
    
    // Check if dimension
    QString patternName;
    QualityGateResult quality;
    if (DimensionSuggester::parseWithQuality(box.text, info.parsedInches, 
                                             patternName, quality)) {
        info.isDimension = true;
        info.matchedPattern = patternName;
    } else {
        info.isDimension = false;
        info.rejectionReason = quality.rejectionReason;
    }
    
    m_tokenInspectorDock->showToken(info);
    
    // If it's a dimension, show link candidates
    if (info.isDimension && m_showDimensionLinksAction->isChecked()) {
        // Generate candidates (simplified - use nearby tokens)
        QVector<CandidateInfo> candidates;
        QPointF dimCenter = info.bbox.center();
        
        for (int i = 0; i < boxes.size(); ++i) {
            if (i == tokenId) continue;
            
            const ProjectDatabase::TextBox& candBox = boxes[i];
            QRectF candBbox(candBox.x_px, candBox.y_px, candBox.w_px, candBox.h_px);
            QPointF candCenter = candBbox.center();
            
            double dist = QLineF(dimCenter, candCenter).length();
            if (dist < 300) {  // Within 300 pixels
                CandidateInfo cand;
                cand.candidateId = i;
                cand.type = "text";
                cand.text = candBox.text;
                cand.bbox = candBbox;
                cand.distance = dist;
                cand.score = 1.0 - (dist / 300.0);  // Simple distance-based score
                candidates.append(cand);
            }
        }
        
        // Sort by score
        std::sort(candidates.begin(), candidates.end(),
                  [](const CandidateInfo& a, const CandidateInfo& b) {
                      return a.score > b.score;
                  });
        
        // Keep top 10
        if (candidates.size() > 10) {
            candidates.resize(10);
        }
        
        m_tokenInspectorDock->showCandidates(candidates);
        m_blueprintView->setDimensionLinkCandidates(candidates);
    }
}

void MainWindow::onInspectorCandidateClicked(int candidateId, const QString& type)
{
    Q_UNUSED(type);
    
    qDebug() << "[DEBUG] Candidate clicked:" << candidateId << type;
    
    // Get current page info
    const Page* currentPage = nullptr;
    for (const Page& p : m_project.pages()) {
        if (p.id() == m_currentPageId) {
            currentPage = &p;
            break;
        }
    }
    
    if (!currentPage || currentPage->type() != Page::Pdf || !m_project.database()) return;
    
    QFileInfo fileInfo(currentPage->sourcePath());
    if (!fileInfo.exists()) return;
    
    const int dpi = 150;
    QVector<ProjectDatabase::TextBox> boxes = 
        m_project.database()->getTextBoxes(
            currentPage->sourcePath(),
            fileInfo.lastModified().toSecsSinceEpoch(),
            currentPage->pdfPageIndex(),
            dpi);
    
    if (candidateId < 0 || candidateId >= boxes.size()) return;
    
    const ProjectDatabase::TextBox& box = boxes[candidateId];
    QRectF bbox(box.x_px, box.y_px, box.w_px, box.h_px);
    
    m_blueprintView->zoomToBbox(bbox, 100);
}

void MainWindow::preloadAllPdfPages()
{
    if (!m_project.isOpen() || !m_project.database()) {
        return;
    }

    // PRELOAD FROM DB ONLY. Do not bulk-render via PdfBackend::renderPage.
    //
    // With auto-orientation enabled by default, renderPage runs heavy ROI +
    // projection detection per page. Pre-rendering an entire multi-page plan
    // set in one shot (e.g. the 67 MB orangutan PDF) piled up gigabytes of
    // image buffers and crashed the process around page 4 in testing.
    // Pages now render lazily on first display via loadCurrentPage().
    int loadedFromDb = 0;
    int convertedToPixmap = 0;
    for (const Page& page : m_project.pages()) {
        if (page.type() != Page::Pdf) continue;
        if (m_renderedPageCache.contains(page.id())) continue;

        // Load from database cache if present (cheap — no rendering).
        if (m_project.database()->hasPageCache(page.id())) {
            QImage cachedImage = m_project.database()->getPageCache(page.id());
            if (!cachedImage.isNull()) {
                m_renderedPageCache.insert(page.id(), cachedImage);

                // Pre-convert to pixmap for instant page switching.
                QPixmap pixmap = QPixmap::fromImage(cachedImage, Qt::AutoColor | Qt::NoFormatConversion);
                if (!pixmap.isNull()) {
                    m_pixmapCache.insert(page.id(), pixmap);
                    convertedToPixmap++;
                }
                
                loadedFromDb++;
            }
        }
        
        // Also load lines from database
        if (!m_detectedLinesCache.contains(page.id()) && 
            m_project.database()->hasPageLines(page.id())) {
            QVector<ProjectDatabase::CachedLine> cachedLines = 
                m_project.database()->getPageLines(page.id());
            
            // Convert to DetectedLine
            QVector<DetectedLine> lines;
            for (const ProjectDatabase::CachedLine& cl : cachedLines) {
                DetectedLine dl;
                dl.start = QPointF(cl.x1, cl.y1);
                dl.end = QPointF(cl.x2, cl.y2);
                dl.isHorizontal = cl.isHorizontal;
                dl.isVertical = !cl.isHorizontal;
                dl.length = QLineF(dl.start, dl.end).length();
                lines.append(dl);
            }
            m_detectedLinesCache.insert(page.id(), lines);
        }
    }
    
    if (loadedFromDb > 0) {
        qDebug() << "[PRELOAD] Loaded" << loadedFromDb << "pages from database cache";
        qDebug() << "[PRELOAD] Pre-converted" << convertedToPixmap << "pages to pixmaps for instant switching";
    }
    
    // Collect remaining pages that need rendering
    QVector<Page> pdfPages;
    for (const Page& page : m_project.pages()) {
        if (page.type() == Page::Pdf && !m_renderedPageCache.contains(page.id())) {
            pdfPages.append(page);
        }
    }
    
    if (pdfPages.isEmpty()) {
        qDebug() << "[PRELOAD] All pages already cached (memory + DB)";
        return;
    }

    // EMERGENCY GUARD (2026-06-16): bulk-rendering every PDF page during
    // import/open crashes the process when combined with the new
    // auto-orientation default. Multi-page plan sets accumulate gigabytes
    // of pixel buffers + ROI-detection intermediates. Pages now render
    // lazily inside loadCurrentPage() on first display instead.
    qDebug() << "[PRELOAD] Skipping bulk render of" << pdfPages.size()
             << "PDF pages — render on demand.";
    return;
    
    // Show progress dialog - render + line detection
    int totalSteps = pdfPages.size() * 2;  // Render + lines for each page
    m_preloadProgress = new QProgressDialog("Loading PDF pages...", "Cancel", 0, totalSteps, this);
    m_preloadProgress->setWindowModality(Qt::WindowModal);
    m_preloadProgress->setMinimumDuration(0);  // Show immediately
    m_preloadProgress->setValue(0);
    
    m_preloadingPages = true;
    
    // Group pages by PDF file for efficient rendering
    QMap<QString, QVector<Page>> pagesByPdf;
    for (const Page& page : pdfPages) {
        pagesByPdf[page.sourcePath()].append(page);
    }
    
    int step = 0;
    
    // Phase 1: Render all pages using PdfBackend (PDFium) for consistent coordinates
    PdfBackend& backend = PdfBackend::instance();
    
    for (auto it = pagesByPdf.begin(); it != pagesByPdf.end(); ++it) {
        const QString& pdfPath = it.key();
        const QVector<Page>& pages = it.value();
        
        // Open the PDF
        if (!backend.isOpen() || backend.currentPath() != pdfPath) {
            if (!backend.openPdf(pdfPath)) {
                qWarning() << "[PRELOAD] Failed to open PDF:" << pdfPath;
                step += pages.size() * 2;
                m_preloadProgress->setValue(step);
                continue;
            }
        }
        
        // Render each page
        for (const Page& page : pages) {
            if (m_preloadProgress->wasCanceled()) {
                qDebug() << "[PRELOAD] Cancelled by user";
                break;
            }
            
            m_preloadProgress->setLabelText(QString("Rendering page %1 of %2...")
                .arg((step / 2) + 1).arg(pdfPages.size()));
            
            // NOTE: Using PdfBackend (PDFium) for consistent coordinates with text extraction
            QImage image = backend.renderPage(page.pdfPageIndex());
            
            if (!image.isNull()) {
                m_renderedPageCache.insert(page.id(), image);
                
                // OPTIMIZATION: Pre-convert to pixmap for instant page switching
                QPixmap pixmap = QPixmap::fromImage(image, Qt::AutoColor | Qt::NoFormatConversion);
                if (!pixmap.isNull()) {
                    m_pixmapCache.insert(page.id(), pixmap);
                }
                
                // Save to database for persistence
                if (m_project.database()) {
                    m_project.database()->savePageCache(page.id(), image);
                }
            }
            
            step++;
            m_preloadProgress->setValue(step);
            QApplication::processEvents();
        }
        
        if (m_preloadProgress->wasCanceled()) {
            break;
        }
    }
    
    // Phase 2: Detect lines for all pages (now much faster with stricter thresholds)
    // Collect pages that need line detection
    QVector<QPair<QString, QImage>> pagesToDetect;
    for (auto it = m_renderedPageCache.begin(); it != m_renderedPageCache.end(); ++it) {
        if (!m_detectedLinesCache.contains(it.key())) {
            pagesToDetect.append(qMakePair(it.key(), it.value()));
        }
    }
    
    backend.close();
    
    if (pagesToDetect.isEmpty()) {
        m_preloadingPages = false;
        delete m_preloadProgress;
        m_preloadProgress = nullptr;
        qDebug() << "[PRELOAD] Complete. All pages and lines were cached.";
        return;
    }
    
    // Update progress for line detection phase
    m_preloadProgress->setLabelText(QString("Detecting lines (0 of %1)...").arg(pagesToDetect.size()));
    m_preloadProgress->setMaximum(step + pagesToDetect.size());
    
    for (int i = 0; i < pagesToDetect.size(); ++i) {
        if (m_preloadProgress->wasCanceled()) {
            break;
        }
        
        const QString& pageId = pagesToDetect[i].first;
        const QImage& image = pagesToDetect[i].second;
        
        m_preloadProgress->setLabelText(QString("Detecting lines (%1 of %2)...")
            .arg(i + 1).arg(pagesToDetect.size()));
        
        // Run detection in background thread
        QFuture<QVector<DetectedLine>> future = QtConcurrent::run([image]() {
            PdfLineDetector detector;
            return detector.detectLines(image);
        });
        
        // Wait while keeping UI responsive
        while (!future.isFinished()) {
            QApplication::processEvents(QEventLoop::AllEvents, 50);
            if (m_preloadProgress->wasCanceled()) {
                break;
            }
        }
        
        if (m_preloadProgress->wasCanceled()) {
            break;
        }
        
        QVector<DetectedLine> lines = future.result();
        m_detectedLinesCache.insert(pageId, lines);
        
        // Save to database for persistence
        if (m_project.database()) {
            QVector<ProjectDatabase::CachedLine> cachedLines;
            for (const DetectedLine& line : lines) {
                ProjectDatabase::CachedLine cl;
                cl.x1 = line.start.x();
                cl.y1 = line.start.y();
                cl.x2 = line.end.x();
                cl.y2 = line.end.y();
                cl.isHorizontal = line.isHorizontal;
                cachedLines.append(cl);
            }
            m_project.database()->savePageLines(pageId, cachedLines);
        }
        
        step++;
        m_preloadProgress->setValue(step);
    }
    
    m_preloadingPages = false;
    delete m_preloadProgress;
    m_preloadProgress = nullptr;
    
    qDebug() << "[PRELOAD] Complete. Cached" << m_renderedPageCache.size() << "images and" 
             << m_detectedLinesCache.size() << "line sets.";
}

void MainWindow::onPreloadComplete()
{
    m_preloadingPages = false;
    statusBar()->showMessage("All pages loaded - switching is now instant", 3000);
}

// =========================================================================
// Additional Trade Lens Test Methods
// =========================================================================

bool MainWindow::startTradeLensScanForTest()
{
    CrashHandler::setLastAction("MainWindow::startTradeLensScanForTest");
    if (!m_tradeLensDock) {
        qWarning() << "[TEST] Trade Lens dock not available";
        return false;
    }
    
    // Check if we have pages loaded
    if (m_currentPageId.isEmpty()) {
        qWarning() << "[TEST] No page loaded for Trade Lens scan";
        return false;
    }
    
    qInfo() << "[TEST] Starting Trade Lens scan...";
    m_tradeLensDock->startScan();
    return true;
}

bool MainWindow::isTradeLensScanning() const
{
    if (!m_tradeLensDock) return false;
    return m_tradeLensDock->isScanning();
}

int MainWindow::getTradeLensFindingCount() const
{
    if (!m_tradeLensDock) return 0;
    
    QTableWidget* table = m_tradeLensDock->findChild<QTableWidget*>();
    if (table) {
        return table->rowCount();
    }
    return 0;
}

// ============================================================================
// Segmentation Tuning Dialog
// ============================================================================

void MainWindow::onShowSegmentationTuning()
{
    CrashHandler::setLastAction("MainWindow::onShowSegmentationTuning");
    
    // Create dialog
    QDialog dialog(this);
    dialog.setWindowTitle("Token Segmentation Tuning");
    dialog.setMinimumSize(450, 350);
    
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    
    // Get current params
    TokenSegmentationParams params = PdfiumTextExtractor::globalSegmentationParams();
    
    // Info label
    QLabel* infoLabel = new QLabel(
        "Adjust segmentation parameters to control how text characters are grouped into tokens.\n"
        "Lower values = more aggressive splitting (smaller tokens).\n"
        "Higher values = more merging (longer tokens).");
    infoLabel->setWordWrap(true);
    layout->addWidget(infoLabel);
    
    // Create form layout for sliders
    QFormLayout* formLayout = new QFormLayout();
    
    // Gap multiplier (1.0 - 5.0)
    QDoubleSpinBox* gapSpinBox = new QDoubleSpinBox();
    gapSpinBox->setRange(0.5, 10.0);
    gapSpinBox->setSingleStep(0.1);
    gapSpinBox->setValue(params.gapMultiplier);
    gapSpinBox->setToolTip("Split if gap > k × median_char_width. Lower = more splits.");
    formLayout->addRow("Gap Multiplier:", gapSpinBox);
    
    // Jitter multiplier (0.2 - 2.0)
    QDoubleSpinBox* jitterSpinBox = new QDoubleSpinBox();
    jitterSpinBox->setRange(0.1, 3.0);
    jitterSpinBox->setSingleStep(0.1);
    jitterSpinBox->setValue(params.jitterMultiplier);
    jitterSpinBox->setToolTip("Split if perpendicular offset > k × median_char_height. Lower = more splits.");
    formLayout->addRow("Jitter Multiplier:", jitterSpinBox);
    
    // Angle split (in degrees for clarity)
    QDoubleSpinBox* angleSpinBox = new QDoubleSpinBox();
    angleSpinBox->setRange(1.0, 45.0);
    angleSpinBox->setSingleStep(1.0);
    angleSpinBox->setValue(params.angleSplitRad * 180.0 / M_PI);  // Convert to degrees
    angleSpinBox->setSuffix("°");
    angleSpinBox->setToolTip("Split if angle difference exceeds this threshold.");
    formLayout->addRow("Angle Split Threshold:", angleSpinBox);
    
    // Area expansion max (0.1 - 1.0)
    QDoubleSpinBox* areaSpinBox = new QDoubleSpinBox();
    areaSpinBox->setRange(0.05, 2.0);
    areaSpinBox->setSingleStep(0.05);
    areaSpinBox->setValue(params.areaExpansionMax);
    areaSpinBox->setToolTip("Split if area would increase by more than this fraction.");
    formLayout->addRow("Area Expansion Max:", areaSpinBox);
    
    layout->addLayout(formLayout);
    
    // Current page info
    QLabel* pageLabel = new QLabel();
    if (!m_currentPageId.isEmpty()) {
        pageLabel->setText(QString("Current page: %1").arg(m_currentPageId));
    } else {
        pageLabel->setText("No page loaded");
    }
    layout->addWidget(pageLabel);
    
    // Status label for results
    QLabel* statusLabel = new QLabel("");
    statusLabel->setWordWrap(true);
    statusLabel->setStyleSheet("QLabel { color: #333; background: #f8f8f8; padding: 8px; border-radius: 4px; }");
    layout->addWidget(statusLabel);
    
    // Button box
    QHBoxLayout* buttonLayout = new QHBoxLayout();
    
    QPushButton* applyBtn = new QPushButton("Apply && Re-extract");
    applyBtn->setToolTip("Apply parameters and re-extract current page");
    applyBtn->setEnabled(!m_currentPageId.isEmpty());
    
    QPushButton* resetBtn = new QPushButton("Reset to Defaults");
    
    QPushButton* closeBtn = new QPushButton("Close");
    
    buttonLayout->addWidget(applyBtn);
    buttonLayout->addWidget(resetBtn);
    buttonLayout->addStretch();
    buttonLayout->addWidget(closeBtn);
    layout->addLayout(buttonLayout);
    
    // Connect reset button
    connect(resetBtn, &QPushButton::clicked, [&]() {
        TokenSegmentationParams defaults = TokenSegmentationParams::defaults();
        gapSpinBox->setValue(defaults.gapMultiplier);
        jitterSpinBox->setValue(defaults.jitterMultiplier);
        angleSpinBox->setValue(defaults.angleSplitRad * 180.0 / M_PI);
        areaSpinBox->setValue(defaults.areaExpansionMax);
    });
    
    // Connect apply button
    connect(applyBtn, &QPushButton::clicked, [&]() {
        // Update global params
        TokenSegmentationParams newParams;
        newParams.gapMultiplier = gapSpinBox->value();
        newParams.jitterMultiplier = jitterSpinBox->value();
        newParams.angleSplitRad = angleSpinBox->value() * M_PI / 180.0;  // Convert from degrees
        newParams.areaExpansionMax = areaSpinBox->value();
        
        PdfiumTextExtractor::setGlobalSegmentationParams(newParams);
        
        // Refresh overlay if enabled (toggle off then on to force re-extraction)
        bool didRefresh = false;
        if (m_showTextTokensAction && m_showTextTokensAction->isChecked()) {
            m_showTextTokensAction->setChecked(false);
            m_showTextTokensAction->setChecked(true);
            didRefresh = true;
        }
        if (m_showDimensionTokensAction && m_showDimensionTokensAction->isChecked()) {
            m_showDimensionTokensAction->setChecked(false);
            m_showDimensionTokensAction->setChecked(true);
            didRefresh = true;
        }
        
        QString msg = QString(
            "Parameters applied:\n"
            "  Gap: %1, Jitter: %2, Angle: %3°, Area: %4")
            .arg(newParams.gapMultiplier, 0, 'f', 2)
            .arg(newParams.jitterMultiplier, 0, 'f', 2)
            .arg(angleSpinBox->value(), 0, 'f', 1)
            .arg(newParams.areaExpansionMax, 0, 'f', 2);
        
        if (didRefresh) {
            msg += "\nOverlay refreshed with new parameters.";
        } else {
            msg += "\nEnable a token overlay to see the effect.";
        }
        statusLabel->setText(msg);
    });
    
    // Connect close button
    connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
    
    dialog.exec();
}
