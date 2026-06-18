#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QToolBar>
#include <QToolButton>
#include <QMenu>
#include <QStatusBar>
#include <QSplitter>
#include <QAction>
#include <QActionGroup>
#include <QUndoStack>
#include <QCloseEvent>
#include <QVariant>
#include <QElapsedTimer>
#include <QCache>
#include <QProgressDialog>
#include <QHash>
#include <QSet>
#include <QAtomicInteger>
#include <QPointer>

#include "BlueprintView.h"
#include "MeasurementPanel.h"
#include "PagesPanel.h"
#include "PropertiesDock.h"
#include "QuoteDock.h"
#include "../models/Project.h"
#include "../models/TakeoffItem.h"
#include "../models/PriceBook.h"
#include "../models/TextAnnotation.h"
#include "../core/PageOrientationNormalizer.h"
#include "UndoCommands.h"
#include "TextSearchDock.h"
#include "BookmarksPanel.h"
#include "TradeLensDock.h"
#include "SaveHighlightDialog.h"
#include "TokenInspectorDock.h"
#include "../core/PdfTextExtractionManager.h"

// Forward declaration
class ParametricModelingWindow;
#include "../core/PdfTextPipeline.h"
#include "../core/PdfLineDetector.h"
#include "../core/DebugLogger.h"
#include "../core/DuplicateDiagnostics.h"
#include "../core/RailRunConstructor.h"
#include "../test/ZoomTestHarness.h"

/**
 * @brief Main application window for the Blueprint Takeoff MVP.
 * 
 * Uses SQLite for project persistence (.takeoff.db files).
 * Manages pages, takeoff items, and quote calculations.
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow();

    // Internal methods used by undo commands
    void addTakeoffItemInternal(TakeoffItem& item);
    void removeTakeoffItemInternal(int itemId);
    void setTakeoffItemFieldInternal(int itemId, TakeoffItemField field, const QVariant& value);
    
    // OCR dimension detection helper
    void detectAndApplyOcrDimension(TakeoffItem& item);

protected:
    void closeEvent(QCloseEvent* event) override;

public slots:
    // Public test/debug slots (callable from command line)
    void onRunZoomTest();

public:
    // Test control API (for UITestController)
    bool loadPdfForTest(const QString& path);
    int performSearchForTest(const QString& query);
    bool clickSearchResultForTest(int index);
    int getPageCountForTest() const;
    
    // Rotation test API
    PageOrientationResult getCurrentPageOrientationForTest() const;
    bool rotateCurrentPageClockwiseForTest();
    bool rotateCurrentPageCounterClockwiseForTest();
    
    // Get rendered image for visual verification
    QImage getCurrentPageRenderedImageForTest() const;
    QSizeF getCurrentPageSizeForTest() const;
    bool selectPageForTest(int index);
    void clearPageCacheForTest(int pageIndex);
    void triggerTradeLensScanForTest();
    int getTradeLensFindingsCountForTest() const;
    bool clickTradeLensFindingForTest(int index);
    
    // Additional test methods for Trade Lens stress test
    bool startTradeLensScanForTest();
    bool isTradeLensScanning() const;
    int getTradeLensFindingCount() const;
    QString getCurrentPageId() const { return m_currentPageId; }
    QRectF getVisibleSceneRect() const;
    double getCurrentZoomLevel() const;
    QVector<QRectF> getCurrentHighlights() const;

private slots:
    // File menu
    void onNewProject();
    void onOpenProject();
    void onSaveProject();
    void onSaveProjectAs();
    void onAddImagePage();
    void onAddPdf();
    void onImportShapes();
    void onExit();
    
    // Edit menu
    void onUndo();
    void onRedo();
    void onDeleteItem();

    // Tool actions
    void onToolNone();
    void onToolCalibrate();
    void onToolLine();
    void onToolPolyline();
    void onToolArea();
    void onToolRectangle();
    void onToolText();
    void onToolCount();
    void onToolDeduct();

    // Text annotation slots
    void onTextAnnotationChanged(const TextAnnotation& annotation);
    void onTextAnnotationDeleted(int annotationId);

    // View signals
    void onCalibrationCompleted(double pixelsPerInch);
    void onMeasurementCompleted(const Measurement& measurement);
    void onLiveMeasurementChanged(double inches);
    void onItemSelected(int itemId);
    void onMeasurementClickedInView(int itemId, bool addToSelection);
    void onMeasurementContextMenu(int itemId, const QPoint& globalPos);
    void onCanvasContextMenu(const QPointF& scenePos, const QPoint& globalPos);
    void onToolCancelled();
    void onDimensionSuggested(const DimensionSuggestion& suggestion);

    // Deferred updates (called via QTimer::singleShot)
    void onDeferredUpdateQuoteSummary();
    
    // Pages panel signals
    void onPageSelected(const QString& pageId);
    void onPageDeleteRequested(const QString& pageId);
    void onDeletePage();

    // Navigation toolbar
    void onPrevPage();
    void onNextPage();

    // Zoom toolbar
    void onZoomIn();
    void onZoomOut();
    void onZoom100();
    void onFitWidth();
    void onFitPage();

    // Find / search
    void onFindText();

    // Undo stack
    void onUndoStackCleanChanged(bool clean);

    // Items panel bulk-action signals
    void onSetDesignationForSelected(const QList<int>& itemIds);
    void onDeleteSelected(const QList<int>& itemIds);

    // Assembly tree signals
    void onNewAssemblyRequested();
    void onActiveAssemblyChanged(int assemblyId);
    void onRenameAssemblyRequested(int assemblyId);
    void onSetAssemblyQtyRequested(int assemblyId);
    void onDeleteAssemblyRequested(int assemblyId);
    void onSetDesignationForAssemblyRequested(int assemblyId);
    void onHighlightAssemblyOnPdfRequested(int assemblyId);
    void onJumpToItemRequested(int itemId);
    void onMoveItemsToAssemblyRequested(const QList<int>& itemIds);
    void onActiveShapeChanged(const QString& designation);
    // Store `designation` into the per-type slot (area if MESH/PLATE, else linear)
    // so each tool can restore its own last shape on selection.
    void rememberShapeByType(const QString& designation);
    // Persist / restore the working state (active assembly, current page, per-tool
    // shapes) to the project file so reopening resumes where you left off.
    void saveUiState();
    void restoreUiState();
    void onItemsReparentedViaDrop(const QList<QPair<int, int>>& changes);

    // Properties dock signals
    void onDesignationChanged(int itemId, const QString& oldVal, const QString& newVal,
                             int oldShapeId, int newShapeId);
    void onNotesChanged(int itemId, const QString& oldVal, const QString& newVal);
    void onQtyChanged(int itemId, int oldVal, int newVal);
    // Which items a Properties-dock edit should apply to: the whole tree
    // multi-selection if the edited (dock) item is part of it, else just that
    // item. Lets "Update" fan a change out across every selected row.
    QList<int> propertyEditTargets(int primaryId) const;
    void onPickShapeRequested(int itemId);
    void onSuggestFromNearbyTextRequested(int itemId);
    void onLengthSourceChanged(int itemId, LengthSource oldSource, LengthSource newSource);
    void onHighlightOcrBboxRequested(int itemId, const QRectF& bboxPx);
    void onCorrectOcrRequested(int itemId, double measuredLengthIn, double systemInches,
                               const QString& systemText, double confidence, const QRectF& searchRegion);

    // Quote dock signals
    void onMaterialPriceChanged(double pricePerLb);
    void onCurrentPageOnlyChanged(bool currentPageOnly);

    // Tools menu
    void onSnapToggled(bool enabled);
    void onExtractPdfText();

    // Text search dock
    void onTextSearchPageRequested(const QString& pageId, const QString& searchQuery,
                                   const QString& highlightColor, int localIndex);
    void onSaveCurrentHighlight();
    void onRectCountsRequested(const QString& query, const QStringList& pageIds);

    // Bookmarks panel
    void onBookmarkClicked(const QString& pageId, const QRectF& rect, const QString& color);
    void onAddBookmarkRequested();

    // Trade Lens dock
    void onTradeLensFindingSelected(int pageIndex, QRectF bbox, QStringList topTerms);

    // Debounced highlight
    void applyPendingHighlight();

    // Extraction manager signals
    void onExtractionStarted(int totalPages);
    void onPageExtracted(int currentPage, int totalPages, const QString& pageId);
    void onExtractionFinished(int totalExtracted);
    void onExtractionError(const QString& errorMessage);
    
    // Tools menu slots
    void onManageKeywordLists();
    void onParametricModeling();
    
    // Test/debug slots
    void onTestHighlight();
    void onRunBenchmark();
    void onEnableDebugLogging(bool enabled);
    void onClearDebugLog();
    
    // Duplicate diagnostics slots
    void onEnableDuplicateDiagnostics(bool enabled);
    void onGenerateDuplicateReport();
    
    // Embedded text overlay slots
    void onShowEmbeddedTextOverlay(bool enabled);
    void onReextractEmbeddedText();
    
    // View menu slots (orientation)
    void onRotatePageClockwise();
    void onRotatePageCounterClockwise();
    void onShowOrientationDebug(bool enabled);
    void onEnableOrientationDetection(bool enabled);
    void onClearPageCache();
    
    // Debug token overlay slots
    void onShowTextTokens(bool enabled);
    void onShowPathOverlay(bool enabled);
    void onShowVectorDimensions(bool enabled);
    void onVectorDimensionClicked(const QString& vectorDimId);
    void onShowDimensionTokens(bool enabled);
    void onShowDimensionLinks(bool enabled);
    void onShowRailRuns(bool enabled);
    void onShowSplitBoundaries(bool enabled);
    void onDebugTokenClicked(int tokenId);
    void onInspectorCandidateClicked(int candidateId, const QString& type);
    
    // Segmentation tuning slot
    void onShowSegmentationTuning();

private:
    void setupUi();
    void createMenuBar();
    void createToolBar();
    void createStatusBar();
    void createCentralWidget();
    void createDockWidgets();
    void connectSignals();
    void updateStatusBar(const QString& message);
    void updateWindowTitle();
    bool maybeSave();
    void clearProject();
    void setModified(bool modified);
    bool isModified() const { return m_modified; }
    void updateQuoteSummary();
    void scheduleQuoteSummaryUpdate(int delayMs = 0);
    void updatePropertiesPanel();
    void autoImportDefaultShapes();
    void seedAreaMaterials();
    void loadCurrentPage();
    void updateItemsPanelForPage();
    void refreshDesignationAutocomplete();
    void updateItemDisplay(int itemId);

    // Re-evaluates whether m_deleteAction should be enabled based on BOTH
    // MeasurementPanel selection and QuoteDock row selection.
    void updateDeleteActionState();

    // Force every view that depends on project state to rebuild from canonical
    // data. Call this at the end of every destructive flow (delete item, delete
    // assembly, reparent, etc.) so a stale row never lingers anywhere.
    void refreshAllViewsAfterMutation();

    void extractTextFromAllPages();
    void cacheDimensionsForPage(const QString& sourcePath, int pageIndex);
    
    // Scanned PDF detection helpers
    void maybePromptScannedPdfPage(const Page& page);
    bool pageNeedsOcr(const Page& page) const;
    bool isScannedPromptSuppressedForProject() const;

    // UI Components
    BlueprintView* m_blueprintView;
    PagesPanel* m_pagesPanel;
    MeasurementPanel* m_itemsPanel;  // Renamed from measurementPanel
    BookmarksPanel* m_bookmarksPanel;
    PropertiesDock* m_propertiesDock;
    QuoteDock* m_quoteDock;
    TextSearchDock* m_textSearchDock;
    TradeLensDock* m_tradeLensDock;
    TokenInspectorDock* m_tokenInspectorDock;
    QSplitter* m_mainSplitter;
    QSplitter* m_leftSplitter;
    QToolBar* m_toolBar;

    // Toolbar nav + zoom + find
    QAction* m_prevPageAction = nullptr;
    QAction* m_nextPageAction = nullptr;
    QLabel* m_pageIndicatorLabel = nullptr;
    QAction* m_zoomInAction = nullptr;
    QAction* m_zoomOutAction = nullptr;
    QAction* m_zoom100Action = nullptr;
    QAction* m_fitWidthAction = nullptr;
    QAction* m_fitPageAction = nullptr;
    QAction* m_findTextAction = nullptr;
    QLabel* m_zoomLabel = nullptr;

    void updatePageIndicator();
    void updateZoomLabel();
    
    // Current highlight for saving
    QRectF m_currentHighlightRect;
    QString m_currentHighlightQuery;

    // Debounce timer for rapid navigation (prevents race conditions)
    QTimer* m_highlightDebounceTimer;
    QString m_pendingPageId;
    QString m_pendingSearchQuery;
    QString m_pendingHighlightColor;
    int m_pendingLocalIndex;
    bool m_applyingHighlights;  // Re-entrancy guard

    // =========================================================================
    // Operation State - Centralized tracking of async operations
    // =========================================================================
    // SAFETY: Check these flags before starting operations that could conflict
    // with ongoing async work (e.g., page loading, Trade Lens scanning, etc.)
    struct OperationState {
        bool pageLoadInProgress = false;      // Page is being loaded/switched
        bool tradeLensScanInProgress = false; // Trade Lens scan running
        bool textSearchInProgress = false;    // PDF text search running
        bool sceneModificationInProgress = false; // Scene items being added/removed
        QString currentOperation;             // Human-readable description
        
        // Check if ANY blocking operation is in progress
        bool isBusy() const {
            return pageLoadInProgress || tradeLensScanInProgress || 
                   textSearchInProgress || sceneModificationInProgress;
        }
        
        // Check if it's safe to modify the scene
        bool canModifyScene() const {
            return !pageLoadInProgress && !sceneModificationInProgress;
        }
    };
    OperationState m_opState;
    
    // Legacy aliases for compatibility (map to m_opState)
    bool m_pageSwitchInProgress = false;  // TODO: Remove after migration
    QString m_pageSwitchTargetId;
    double m_pageSwitchSavedZoom = 1.0;
    bool m_hasSavedZoomForSwitch = false;
    
    // Pending Trade Lens highlight (applied after page switch completes)
    QRectF m_pendingTradeLensHighlight;
    bool m_hasPendingTradeLensHighlight = false;

    // Cache for findTextRects results: key = "pageId|query"
    QMap<QString, QVector<QRectF>> m_findTextRectsCache;
    QString m_cachedSearchQuery;  // Clear cache when query changes
    
    // Rendered page cache (key=pageId) - keep all pages for instant switching
    QMap<QString, QImage> m_renderedPageCache;
    
    // Pixmap cache (key=pageId) - pre-converted pixmaps for fast display
    QMap<QString, QPixmap> m_pixmapCache;
    
    // Detected PDF lines cache (key=pageId) - lightweight, keep more
    QMap<QString, QVector<DetectedLine>> m_detectedLinesCache;
    
    // Vector dimension systems cache (key=pageId)
    QMap<QString, QVector<DimensionSystem>> m_vectorDimensionSystemsCache;
    QString m_currentPdfPath;  // For vector label generation
    
    // Rail runs cache (key=pageId)
    QMap<QString, QVector<RailRun>> m_railRunsCache;
    
    // Pre-loading state
    bool m_preloadingPages = false;
    QProgressDialog* m_preloadProgress = nullptr;
    void preloadAllPdfPages();
    void onPreloadComplete();

    // File menu actions
    QAction* m_newProjectAction;
    QAction* m_openProjectAction;
    QAction* m_saveProjectAction;
    QAction* m_saveProjectAsAction;
    QAction* m_addImagePageAction;
    QAction* m_addPdfAction;
    QAction* m_importShapesAction;
    QAction* m_exitAction;

    // Dirty-tracking for Save Trust (B model: explicit commit + auto-save underneath)
    bool m_modified = false;

    // Edit menu actions
    QAction* m_undoAction;
    QAction* m_redoAction;
    QAction* m_deleteAction;
    QAction* m_quickAssignAction;
    QAction* m_deletePageAction;

    // View menu actions
    QAction* m_rotateClockwiseAction;
    QAction* m_rotateCounterClockwiseAction;
    QAction* m_showOrientationDebugAction;
    QAction* m_enableOrientationDetectionAction;
    QAction* m_clearPageCacheAction;
    QAction* m_showDesignationLabelsAction;

    // Tools menu actions
    QAction* m_enableSnapAction;
    QAction* m_stickyToolAction;
    QAction* m_editPriceBookAction;

    // Tracks the last drawing tool the user picked (Line or Polyline). Used
    // by Sticky Tool mode to re-activate the same tool after a measurement.
    Tool m_lastDrawTool = Tool::None;

    // Last designation the user committed. Mirrored into the items panel's
    // active-shape combobox so the next line auto-tags.
    QString m_lastUsedDesignation;
    // Per-tool-type memory of the active designation, so switching between the
    // Line/Polyline tools (your angle) and the Area/Rectangle tools (your mesh)
    // restores each tool's own last designation instead of one shared value.
    QString m_lastLinearShape;
    QString m_lastAreaShape;
    QString m_lastCountShape;
    // Persisted working state (saved into the project file): which assembly/page
    // you were in and your per-tool shapes, so reopening resumes where you left
    // off. The flag suppresses saving while we're applying a restore.
    bool m_restoringUiState = false;

    // Permanent status bar widget: "Tool: Line | Drawing into: MeshPanel-1 | Shape: W12X26"
    QLabel* m_drawingContextLabel = nullptr;
    void updateDrawingContextLabel();

    // Live price book — edited via Tools → Edit Price Book... and used by
    // the assembly cost rollup for mesh/labor lookups.
    PriceBook m_priceBook;
    QAction* m_extractPdfTextAction;
    QAction* m_manageKeywordListsAction;
    QAction* m_parametricModelingAction;
    QAction* m_testHighlightAction;
    QAction* m_runBenchmarkAction;

    // Debug menu actions
    QAction* m_enableDebugLoggingAction;
    QAction* m_runZoomTestAction;
    QAction* m_clearDebugLogAction;
    QAction* m_enableDuplicateDiagAction;
    QAction* m_generateDuplicateReportAction;
    QAction* m_showEmbeddedTextOverlayAction;
    QAction* m_showTextTokensAction;
    QAction* m_showPathOverlayAction;
    QAction* m_showVectorDimensionsAction;
    QAction* m_showRailRunsAction;
    QAction* m_showDimensionTokensAction;
    QAction* m_showDimensionLinksAction;
    QAction* m_showSplitBoundariesAction;
    QAction* m_segmentationTuningAction;

    // Tool actions
    QAction* m_noneToolAction;
    QAction* m_calibrateAction;
    QAction* m_lineAction;
    QAction* m_polylineAction;
    QAction* m_areaAction;
    QAction* m_rectangleAction;
    QAction* m_textAction;  // Text annotation tool
    QAction* m_countAction = nullptr;  // Count tally tool
    QAction* m_deductAction = nullptr; // Area deduction/cutout tool
    QActionGroup* m_toolGroup;
    
    // Toolbar dropdown menus
    QMenu* m_measureMenu;
    QMenu* m_drawMenu;
    QToolButton* m_measureButton;
    QToolButton* m_drawButton;
    
    // Text style bar (floating toolbar for text editing)
    class TextStyleBar* m_textStyleBar;

    // Undo/Redo
    QUndoStack* m_undoStack;

    // Project data
    Project m_project;

    // Current page and item selection
    QString m_currentPageId;
    int m_selectedItemId;

    // PDF text extraction
    PdfTextExtractionManager* m_extractionManager;
    PdfTextPipeline* m_textPipeline;
    QLabel* m_extractionStatusLabel;
    
    // Quote summary update generation token (prevents stale queued callbacks)
    // Incremented each time we schedule an update; queued callbacks check if their token matches
    QAtomicInteger<quint64> m_quoteUpdateGen{0};
    
    // Per-page text status caching (from PdfTextPipeline::pageProcessed)
    QHash<QString, QString> m_cachedPageTextStatus; // pageId -> "TEXT_OK" | "NEEDS_OCR" | "FAILED" | "OCR_OK"
    QSet<QString> m_scannedPromptShownPages;        // pageIds prompted this session
    bool m_cachedSuppressScannedPrompt = false;     // loaded from project settings on open/create

    // Testing
    ZoomTestHarness* m_zoomTestHarness;
};

#endif // MAINWINDOW_H
