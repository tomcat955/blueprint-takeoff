#ifndef BLUEPRINTVIEW_H
#define BLUEPRINTVIEW_H

#include <QGraphicsView>
#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsSimpleTextItem>
#include <QVector>
#include <QPointF>
#include <QRectF>
#include <QMap>
#include <QSet>
#include <QImage>
#include <QTimer>
#include <QFutureWatcher>
#include <QPointer>

#include "Measurement.h"
#include "Calibration.h"
#include "../core/SnapEngine.h"
#include "../core/DimensionSuggester.h"
#include "../core/DimensionCandidates.h"
#include "../core/ProjectDatabase.h"
#include "../core/PdfLineDetector.h"
#include "../core/PdfVectorPathExtractor.h"
#include "../core/VectorDimensionDetector.h"
#include "../core/RailRunConstructor.h"
#include "../core/PageOrientationNormalizer.h"
#include "../models/TextAnnotation.h"
#include "TokenInspectorDock.h"

class TextAnnotationItem;
class TextStyleBar;

/**
 * @brief Active tool mode for the blueprint view.
 */
enum class Tool
{
    None,       // No tool active, pan mode
    Calibrate,  // Calibration mode
    Line,       // Line measurement tool
    Polyline,   // Polyline measurement tool
    Area,       // Area (closed polygon) measurement tool
    Rectangle,  // Rectangle area (two-click, axis-aligned)
    Text,       // Text annotation tool
    Count,      // Count tool (single-click tally markers)
    Deduct      // Area deduction/cutout (draws like Area; subtracts net SF)
};

/**
 * @brief Graphics view for displaying and interacting with blueprint images.
 * 
 * Provides pan/zoom functionality and tools for calibration and measurement.
 * Supports both direct image files and rendered QImages (e.g., from PDF).
 */
class BlueprintView : public QGraphicsView
{
    Q_OBJECT

public:
    explicit BlueprintView(QWidget* parent = nullptr);
    ~BlueprintView();

    /**
     * @brief Load and display a blueprint image from file.
     * @param filePath Path to the image file
     * @return true if loaded successfully
     */
    bool loadImage(const QString& filePath);

    /**
     * @brief Load and display a blueprint from a QImage.
     * @param image The image to display
     * @param skipLineDetection If true, skip background line detection (use when loading from cache)
     * @return true if loaded successfully
     * 
     * Used for displaying rendered PDF pages.
     */
    bool loadFromImage(const QImage& image, bool skipLineDetection = false);

    /**
     * @brief Load directly from a pre-converted QPixmap (faster - no conversion).
     * @param pixmap The pixmap to display
     * @param skipLineDetection If true, skip line detection (used when loading from cache)
     * @return true if successful
     */
    bool loadFromPixmap(const QPixmap& pixmap, bool skipLineDetection = false);

    /**
     * @brief Get the currently displayed pixmap (for caching).
     * @return Pointer to current pixmap, or nullptr if none
     */
    const QPixmap* currentPixmap() const;

    /**
     * @brief Check if an image is currently loaded.
     * @return true if an image is displayed
     */
    bool hasImage() const;

    /**
     * @brief Clear the current image from the view.
     */
    void clearImage();

    /**
     * @brief Set the active tool.
     * @param tool Tool to activate
     */
    void setTool(Tool tool);

    /**
     * @brief Get the current active tool.
     * @return Current tool
     */
    Tool currentTool() const;

    /**
     * @brief Get the calibration data (const).
     * @return Reference to calibration object
     */
    const Calibration& calibration() const;

    /**
     * @brief Get the calibration data (mutable).
     * @return Reference to calibration object
     */
    Calibration& calibration();

    /**
     * @brief Set the calibration data.
     * @param calibration Calibration to apply
     */
    void setCalibration(const Calibration& calibration);

    /**
     * @brief Add a completed measurement to display.
     * @param measurement The measurement to add
     */
    void addMeasurement(const Measurement& measurement);

    /**
     * @brief Remove a measurement from display.
     * @param measurementId ID of measurement to remove
     */
    void removeMeasurement(int measurementId);

    /**
     * @brief Highlight a specific measurement.
     * @param measurementId ID of measurement to highlight, -1 to clear
     */
    void highlightMeasurement(int measurementId);

    /**
     * @brief Highlight multiple measurements at once.
     * @param measurementIds Set of measurement IDs to highlight (empty set clears highlights)
     *
     * Used by QuoteDock row selection to mark every TakeoffItem
     * that contributes to a quote group.
     */
    void highlightMeasurements(const QSet<int>& measurementIds);

    /**
     * Center and zoom-to-frame the given measurement on the CURRENT page.
     * Returns false if that measurement has no graphics on this page (e.g.,
     * the caller must switch to the item's page first). Used by the tree's
     * "Jump to page" action to fly to a line/beam's spot on the drawing.
     */
    bool focusMeasurement(int measurementId, bool zoom = true);

    /**
     * @brief Update the resting color of a measurement based on whether it has
     *        a designation assigned.
     *
     * Unassigned measurements draw in UNASSIGNED_COLOR so the user immediately
     * sees what's missing on the PDF. Once a designation is set, they snap
     * back to MEASUREMENT_COLOR. Does NOT touch currently highlighted items.
     */
    void setMeasurementAssigned(int measurementId, bool assigned);

    /**
     * @brief Add or update the small "designation - length" label drawn next
     *        to each measurement on the PDF.
     */
    void setMeasurementLabel(int measurementId,
                             const QString& designation,
                             double lengthInches,
                             const QPointF& anchorScenePos);

    /**
     * @brief Show or hide all designation labels.
     */
    void setShowDesignationLabels(bool show);
    bool isShowingDesignationLabels() const { return m_showDesignationLabels; }

    /**
     * @brief Clear all measurements from the view.
     */
    void clearMeasurements();

    /**
     * @brief Set the page measurements for snap calculations.
     * @param measurements All measurements on the current page
     */
    void setPageMeasurementsForSnap(const QVector<Measurement>& measurements);

    /**
     * @brief Enable or disable snapping.
     * @param enabled True to enable snapping
     */
    void setSnapEnabled(bool enabled);

    /**
     * @brief Check if snapping is enabled.
     */
    bool isSnapEnabled() const;

    /**
     * @brief Get the current snap result (if any).
     */
    const SnapResult& currentSnap() const;

    /**
     * @brief Set OCR text boxes for dimension suggestions.
     * @param boxes Text boxes from OCR/PDF text extraction
     */
    void setOcrTextBoxes(const QVector<ProjectDatabase::TextBox>& boxes);

    /**
     * @brief Set pre-detected PDF lines for snapping (from cache).
     * @param lines Previously detected lines
     *
     * Skips background detection if lines are provided.
     */
    void setDetectedPdfLines(const QVector<DetectedLine>& lines);

    /**
     * @brief Tell the view which source PDF / page the next loadFromImage /
     *        loadFromPixmap corresponds to, so that line detection can use
     *        the vector extractor (PDFium FPDFPath_*) instead of the raster
     *        row/column scanner. Call this from MainWindow right before the
     *        page is loaded. Pass an empty path to disable vector extraction
     *        (e.g. for image-type pages).
     */
    void setCurrentPdfSource(const QString& pdfPath, int pageIndex, int renderDpi = 150);

    /**
     * @brief Get the current detected PDF lines.
     * @return Vector of detected lines
     */
    QVector<DetectedLine> detectedPdfLines() const { return m_detectedPdfLines; }

    /**
     * @brief Check if line detection is pending.
     */
    bool isLineDetectionPending() const { return m_lineDetectionPending; }

    /**
     * @brief Reset the next measurement ID counter.
     * @param nextId The next ID to use
     */
    void setNextMeasurementId(int nextId);

    /**
     * @brief Set a temporary highlight rectangle (for search results).
     * @param rect Rectangle in scene coordinates (0,0 = no highlight)
     */
    void setHighlightRect(const QRectF& rect);

    /**
     * @brief Clear the highlight rectangle.
     */
    void clearHighlight();

    /**
     * @brief Set multiple text highlight rectangles (for search results).
     * @param rectsPx Rectangles in pixel/scene coordinates
     * @param color Highlight color name (yellow, green, blue, pink, orange)
     * @param zoomToFit If true, zoom to make highlight visible
     */
    void setTextHighlights(const QVector<QRectF>& rectsPx, 
                          const QString& color = "yellow",
                          bool zoomToFit = false);

    /**
     * @brief Set text highlights with zoom to a specific result index.
     * @param rectsPx All highlight rectangles in pixel/scene coordinates
     * @param zoomToIndex Index of the rectangle to zoom to
     * @param color Highlight color name
     * @param zoomToFit If true, zoom to the specified rectangle
     * 
     * Draws ALL rectangles but zooms only to the one at zoomToIndex.
     */
    void setTextHighlightAtIndex(const QVector<QRectF>& rectsPx,
                                 int zoomToIndex,
                                 const QString& color = "yellow",
                                 bool zoomToFit = true);

    /**
     * @brief Highlight a single bounding box (most efficient for single results).
     * @param rectPx Rectangle to highlight (in scene/pixel coordinates)
     * @param color Highlight color name
     * @param panTo If true, pan view to center on the highlight
     * 
     * This is the most efficient method when you have a single exact bounding box
     * from the database (no need for PDF re-search).
     */
    void setTextHighlightSingle(const QRectF& rectPx,
                                const QString& color = "yellow",
                                bool panTo = true);

    /**
     * @brief Zoom and center the view on a rectangle.
     * @param rect Rectangle to zoom to (in scene coordinates)
     * @param fillRatio How much of viewport the rect should fill (0.3 = 30%)
     */
    void zoomToRect(const QRectF& rect, double fillRatio = 0.35);

    /**
     * @brief Pan to center on a rectangle without changing zoom level.
     * @param rect Rectangle to center on (in scene coordinates)
     * 
     * Preserves the current zoom level, only pans the view.
     */
    void panToRect(const QRectF& rect);

    /**
     * @brief Clear all text highlight rectangles.
     */
    void clearTextHighlights();

    /**
     * @brief Get the current text highlight rectangles (for testing).
     * @return Vector of highlight rectangles in scene coordinates
     */
    QVector<QRectF> getTextHighlightRects() const;

    // =========================================================================
    // Debug Overlay for Embedded Text Runs
    // =========================================================================

    /**
     * @brief Show/hide debug overlay for embedded text runs.
     * @param show True to show overlay, false to hide
     * 
     * When enabled, draws semi-transparent boxes around each extracted
     * text run to verify punctuation preservation.
     */
    void setShowEmbeddedTextOverlay(bool show);

    /**
     * @brief Check if embedded text overlay is visible.
     */
    bool isEmbeddedTextOverlayVisible() const { return m_showEmbeddedTextOverlay; }

    /**
     * @brief Set the embedded text runs to display in the overlay.
     * @param runs Text runs extracted from PDFium
     */
    void setEmbeddedTextRuns(const QVector<ProjectDatabase::EmbeddedTextRun>& runs);

    /**
     * @brief Highlight a specific dimension bbox in the overlay.
     * @param bbox Bounding box to highlight (in scene coordinates)
     * @param text The dimension text for labeling
     */
    void highlightDimensionBbox(const QRectF& bbox, const QString& text);

    /**
     * @brief Clear the dimension highlight.
     */
    void clearDimensionHighlight();

    /**
     * @brief Set Trade Lens finding highlight.
     * @param bbox Bounding box to highlight (in scene/pixel coordinates)
     */
    void setTradeLensHighlight(const QRectF& bbox);

    /**
     * @brief Clear Trade Lens finding highlight.
     */
    void clearTradeLensHighlight();

    /**
     * @brief Zoom to fit a bounding box with padding.
     * @param bbox Bounding box to zoom to (in scene coordinates)
     * @param padding Extra padding around the box (in pixels)
     */
    void zoomToBbox(const QRectF& bbox, double padding = 50.0);

    // =========================================================================
    // Text Annotations
    // =========================================================================

    /**
     * @brief Add a text annotation to the view.
     * @param annotation The annotation to display
     */
    void addTextAnnotation(const TextAnnotation& annotation);

    /**
     * @brief Remove a text annotation from the view.
     * @param annotationId ID of annotation to remove
     */
    void removeTextAnnotation(int annotationId);

    /**
     * @brief Update an existing text annotation.
     * @param annotation The updated annotation
     */
    void updateTextAnnotation(const TextAnnotation& annotation);

    /**
     * @brief Clear all text annotations from the view.
     */
    void clearTextAnnotations();

    /**
     * @brief Set the style bar for text editing (owned by MainWindow).
     * @param styleBar The style bar widget
     */
    void setTextStyleBar(TextStyleBar* styleBar);

    /**
     * @brief Set the current page ID (for new annotations).
     * @param pageId The page ID
     */
    void setCurrentPageId(const QString& pageId) { m_currentPageId = pageId; }

    // =========================================================================
    // Debug Token Overlay (Task A - View menu toggles)
    // =========================================================================
    
    /**
     * @brief Show/hide text tokens overlay.
     * @param show True to show all text tokens
     */
    void setShowTextTokens(bool show);
    bool isShowingTextTokens() const { return m_showTextTokens; }
    
    /**
     * @brief Show/hide path overlay with line type colors.
     * @param show True to show detected paths colored by line type
     */
    void setShowPathOverlay(bool show);
    bool isShowingPathOverlay() const { return m_showPathOverlay; }
    
    /**
     * @brief Set path primitives for overlay rendering.
     * @param paths Vector of classified path primitives
     */
    void setPathPrimitives(const QVector<PathPrimitive>& paths);
    
    /**
     * @brief Show/hide dimension tokens overlay.
     * @param show True to show only dimension tokens
     */
    void setShowDimensionTokens(bool show);
    bool isShowingDimensionTokens() const { return m_showDimensionTokens; }
    
    /**
     * @brief Show/hide dimension links overlay.
     * @param show True to show links from selected dimension
     */
    void setShowDimensionLinks(bool show);
    bool isShowingDimensionLinks() const { return m_showDimensionLinks; }
    
    /**
     * @brief Set tokens for the debug overlay.
     * @param tokens Token info list
     */
    void setDebugTokens(const QVector<TokenInfo>& tokens);
    
    /**
     * @brief Set dimension link candidates for the selected token.
     * @param candidates Candidate info list
     */
    void setDimensionLinkCandidates(const QVector<CandidateInfo>& candidates);
    
    /**
     * @brief Set the selected token ID (highlights it in overlay).
     * @param tokenId Token ID to select (-1 to clear)
     */
    void setSelectedTokenId(int tokenId);
    
    /**
     * @brief Show/hide token split boundary markers.
     * @param show True to show split boundary tick marks
     */
    void setShowSplitBoundaries(bool show);
    bool isShowingSplitBoundaries() const { return m_showSplitBoundaries; }
    
    // =========================================================================
    // Vector Dimension System Overlay
    // =========================================================================
    
    /**
     * @brief Show/hide vector dimension systems overlay.
     * @param show True to show detected dimension systems from graphics
     */
    void setShowVectorDimensions(bool show);
    bool isShowingVectorDimensions() const { return m_showVectorDimensions; }
    
    /**
     * @brief Set vector dimension systems for overlay rendering.
     * @param systems Detected dimension systems from VectorDimensionDetector
     */
    void setVectorDimensionSystems(const QVector<DimensionSystem>& systems);
    
    /**
     * @brief Set rail runs for overlay rendering.
     * @param runs Rail runs from RailRunConstructor
     */
    void setRailRuns(const QVector<RailRun>& runs);
    
    /**
     * @brief Control rail runs overlay visibility.
     */
    void setShowRailRuns(bool show);
    
    /**
     * @brief Set orientation ROI overlay for debugging.
     * @param roiRect Main region of interest rectangle (in page pixel coordinates)
     * @param orient Orientation result containing debug information
     */
    void setOrientationROI(const QRectF& roiRect, const PageOrientationResult& orient);
    
    /**
     * @brief Clear the orientation ROI overlay.
     */
    void clearOrientationROI();

signals:
    /**
     * @brief Emitted when calibration is completed.
     * @param pixelsPerInch The calculated scale factor
     */
    void calibrationCompleted(double pixelsPerInch);

    /**
     * @brief Emitted when a measurement is completed.
     * @param measurement The completed measurement
     */
    void measurementCompleted(const Measurement& measurement);

    /**
     * @brief Emitted when live measurement value changes during drawing.
     * @param inches Current measured distance in inches
     */
    void liveMeasurementChanged(double inches);

    /**
     * @brief Emitted when tool operation is cancelled.
     */
    void toolCancelled();

    /**
     * @brief Emitted after the view's zoom level changes (wheel zoom, fit,
     *        manual scale). Carries the current transform's m11 scale factor.
     */
    void zoomChanged(double scaleFactor);

    /**
     * @brief Emitted when a measurement line is clicked in the view.
     * @param measurementId The ID of the clicked measurement
     * @param addToSelection true if Ctrl was held (toggle into multi-selection)
     */
    void measurementClicked(int measurementId, bool addToSelection);

    /**
     * @brief Right-click over a measurement: request its context menu.
     * @param measurementId The part under the cursor
     * @param globalPos Screen position to pop the menu at
     */
    void measurementContextMenuRequested(int measurementId, const QPoint& globalPos);

    /**
     * @brief Right-click over empty paper (Pan/Select mode): request the
     *        canvas context menu.
     * @param scenePos The clicked point in scene coordinates
     * @param globalPos Screen position to pop the menu at
     */
    void canvasContextMenuRequested(const QPointF& scenePos, const QPoint& globalPos);

    /**
     * @brief Emitted when a dimension suggestion is found near a snap point.
     * @param suggestion The best dimension suggestion
     */
    void dimensionSuggested(const DimensionSuggestion& suggestion);

    /**
     * @brief Emitted when background PDF line detection completes.
     * @param lineCount Number of lines detected
     */
    void pdfLinesReady(int lineCount);

    /**
     * @brief Emitted when a text annotation is created or updated.
     * @param annotation The annotation data
     */
    void textAnnotationChanged(const TextAnnotation& annotation);

    /**
     * @brief Emitted when a text annotation should be deleted.
     * @param annotationId ID of the annotation to delete
     */
    void textAnnotationDeleted(int annotationId);

    /**
     * @brief Emitted when a debug token is clicked.
     * @param tokenId The ID of the clicked token
     */
    void debugTokenClicked(int tokenId);
    
    /**
     * @brief Emitted when a vector dimension system is clicked.
     * @param vectorDimId The stable ID of the clicked dimension system
     */
    void vectorDimensionClicked(const QString& vectorDimId);

protected:
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void setupScene();

    /// Hit-test a scene position to the measurement under it, or -1 if none.
    /// Mirrors the left-click hit-test in mousePressEvent (count markers first,
    /// then line/area graphics) so a right-click targets the same part.
    int measurementIdAtScenePos(const QPointF& scenePos) const;
    void cancelCurrentTool();
    void updateTempDrawing(const QPointF& currentPos);
    void clearTempDrawing();
    void updateSnapIndicator(const SnapResult& snap);
    void hideSnapIndicator();

    // Unified entry point for snap. Honors m_snapEnabled, Shift-disables snap,
    // applies zoom-aware tolerance, and passes the in-progress drawing anchor
    // (last committed point) so Perpendicular snap can fire while drawing.
    SnapResult computeSnap(QPointF scenePos, Qt::KeyboardModifiers mods) const;
    void finishCalibration();
    void finishLineMeasurement();
    void finishPolylineMeasurement();
    void finishAreaMeasurement();
    void finishRectangleMeasurement();
    // Count tool: drop one tally marker at scenePos (no snap, stays armed).
    void finishCountMeasurement(const QPointF& scenePos);
    void createMeasurementGraphics(const Measurement& measurement);
    double calculateCurrentLength() const;
    void displayPixmap(const QPixmap& pixmap);
    
    /**
     * @brief Safely remove an item from the scene with validation.
     * 
     * Checks that the item exists and belongs to this scene before removing.
     * Prevents crashes from corrupted or mismatched scene pointers.
     * 
     * @param item The graphics item to remove (can be null)
     */
    void safeRemoveItem(QGraphicsItem* item);
    
    /**
     * @brief Check if a graphics item is valid and belongs to this scene.
     * @param item The item to validate
     * @return true if item is non-null and belongs to m_scene
     * 
     * SAFETY: Use before accessing item properties to prevent use-after-free.
     */
    bool isItemValid(QGraphicsItem* item) const;
    
    /**
     * @brief Safely delete a graphics item and null the pointer.
     * @param item Reference to pointer (will be set to nullptr after deletion)
     * 
     * SAFETY: Removes from scene, deletes, and nulls in one atomic operation.
     * This prevents dangling pointers.
     */
    void safeDeleteItem(QGraphicsItem*& item);
    
    /**
     * @brief Safely delete a graphics item from a QPointer and null it.
     * @param item QPointer to item (will be cleared after deletion)
     */
    template<typename T>
    void safeDeleteItem(QPointer<T>& item) {
        if (item) {
            safeRemoveItem(item);
            delete item;
            item = nullptr;
        }
    }

    // Scene and image
    QGraphicsScene* m_scene;
    QGraphicsPixmapItem* m_imageItem;
    QPixmap m_currentPixmap;  // Store for currentPixmap() access

    // Tool state
    Tool m_currentTool;
    QVector<QPointF> m_tempPoints;
    
    // Calibration
    Calibration m_calibration;

    // Temporary drawing items (during tool use)
    QVector<QGraphicsLineItem*> m_tempLines;
    QGraphicsEllipseItem* m_tempStartPoint;
    QGraphicsLineItem* m_rubberBand;
    // Dashed "closing preview" line shown during Area drawing from the last
    // clicked vertex back to the first vertex.
    QGraphicsLineItem* m_tempClosingPreview = nullptr;
    // Dashed rectangle preview shown during Rectangle tool drag (between the
    // first click and the cursor). Used while only one point is placed.
    QGraphicsRectItem* m_tempRectPreview = nullptr;
    // Dashed rotated-rectangle preview shown after the second Rectangle click:
    // a 4-vertex polygon that rotates with leg A and extrudes perpendicular.
    QGraphicsPolygonItem* m_tempRectPolyPreview = nullptr;
    // Filled polygon preview shown while the Area tool is drawing — uses the
    // clicked vertices plus the cursor as a virtual next vertex, so the user
    // sees the closed shape they'd get by double-clicking now.
    QGraphicsPolygonItem* m_tempAreaPolyPreview = nullptr;

    // Permanent measurement graphics
    // Map from measurement ID to list of graphics items
    QMap<int, QVector<QGraphicsItem*>> m_measurementGraphics;
    // Count markers: id -> scene point, for a reliable device-distance hit-test
    // (constant-screen-size dots can't be hit-tested by scene rect at all zooms).
    QMap<int, QPointF> m_countPoints;
    QPointF m_lastCountPoint;       // last placed count, for double-click de-dupe
    qint64 m_lastCountTimeMs = 0;
    QSet<int> m_highlightedMeasurementIds;
    // IDs that currently have no designation assigned -> render in
    // UNASSIGNED_COLOR when not highlighted.
    QSet<int> m_unassignedMeasurementIds;
    // Per-measurement label item showing "designation - length" near the line.
    QMap<int, QGraphicsSimpleTextItem*> m_measurementLabels;
    bool m_showDesignationLabels = true;

    // Pan state
    bool m_isPanning;
    QPoint m_lastPanPoint;

    // Measurement ID counter
    int m_nextMeasurementId;

    // Highlight rectangle for search results
    QGraphicsRectItem* m_highlightRect;
    QTimer* m_highlightTimer;

    // Multiple text highlight rectangles (for word-level search highlights)
    // NOTE: QGraphicsRectItem doesn't inherit QObject, so we use raw pointers
    // SAFETY: Always clear this vector before scene->clear() to prevent dangling
    QVector<QGraphicsRectItem*> m_textHighlightRects;
    QVector<QRectF> m_currentHighlightRects;  // Track what rects are currently drawn
    QString m_currentHighlightColor;           // Track current highlight color

    // Snap system
    SnapEngine m_snapEngine;
    SnapResult m_currentSnap;
    QGraphicsEllipseItem* m_snapIndicator;
    QGraphicsSimpleTextItem* m_snapLabel;
    QVector<Measurement> m_pageMeasurements;  // Cached measurements for snapping
    bool m_snapEnabled;
    static const double SNAP_TOLERANCE_SCREEN;  // Snap tolerance in screen pixels

    // PDF line detection for snapping (background thread)
    PdfLineDetector m_lineDetector;
    PdfVectorPathExtractor m_vectorPathExtractor;
    QVector<DetectedLine> m_detectedPdfLines;  // Detected lines in current page
    QFutureWatcher<QVector<DetectedLine>> m_lineDetectionWatcher;
    bool m_lineDetectionPending = false;
    QString m_currentPdfPath;        // Source PDF for vector extraction (empty = none)
    int     m_currentPdfPageIndex = -1;
    int     m_currentPdfRenderDpi = 150;
    void detectPdfLinesAsync(const QImage& image);  // Run line detection in background
    void onLineDetectionFinished();  // Handle completion

    // Dimension suggestion
    DimensionSuggester m_dimensionSuggester;
    QVector<ProjectDatabase::TextBox> m_ocrTextBoxes;
    DimensionSuggestion m_lastSuggestion;

    // Debug overlay for embedded text runs
    bool m_showEmbeddedTextOverlay = false;
    
    // Orientation ROI overlay
    QGraphicsRectItem* m_orientationROIRect = nullptr;
    QGraphicsSimpleTextItem* m_orientationROIText = nullptr;
    QVector<ProjectDatabase::EmbeddedTextRun> m_embeddedTextRuns;
    QVector<QGraphicsItem*> m_embeddedTextOverlayItems;
    QGraphicsRectItem* m_dimensionHighlightRect = nullptr;
    QGraphicsSimpleTextItem* m_dimensionHighlightLabel = nullptr;
    void updateEmbeddedTextOverlay();  // Redraw the overlay

    // Trade Lens highlight
    QGraphicsRectItem* m_tradeLensHighlight = nullptr;
    
    // Debug token overlay (Task A/B/D)
    bool m_showTextTokens = false;
    bool m_showDimensionTokens = false;
    bool m_showDimensionLinks = false;
    bool m_showSplitBoundaries = false;
    bool m_showPathOverlay = false;
    bool m_showVectorDimensions = false;
    bool m_showRailRuns = false;
    QVector<TokenInfo> m_debugTokens;
    QVector<CandidateInfo> m_dimensionLinkCandidates;
    QVector<PathPrimitive> m_pathPrimitives;  // For path overlay
    QVector<DimensionSystem> m_vectorDimensionSystems;  // For vector dim overlay
    QVector<RailRun> m_railRuns;  // For rail runs overlay
    int m_selectedDebugTokenId = -1;
    QVector<QGraphicsItem*> m_debugOverlayItems;
    QVector<QGraphicsItem*> m_pathOverlayItems;  // Path overlay items
    QVector<QGraphicsItem*> m_vectorDimOverlayItems;  // Vector dimension overlay
    QVector<QGraphicsItem*> m_railRunOverlayItems;  // Rail runs overlay
    QMap<QGraphicsItem*, QString> m_vectorDimItemToId;  // Map overlay items to vectorDimId
    QGraphicsLineItem* m_dimensionLinkLine = nullptr;
    void updateDebugTokenOverlay();
    void updatePathOverlay();
    void updateVectorDimensionOverlay();
    void updateRailRunOverlay();
    void clearDebugOverlay();
    void clearPathOverlay();
    void clearVectorDimensionOverlay();
    QColor getAngleBucketColor(double angle) const;
    QColor getLineTypeColor(LineType type) const;

    // Text annotations
    // SAFETY: Using QPointer to auto-detect deleted items
    QMap<int, QPointer<TextAnnotationItem>> m_textAnnotationItems;  // ID -> item
    QPointer<TextAnnotationItem> m_activeTextItem;          // Currently editing
    TextStyleBar* m_textStyleBar = nullptr;                 // Style bar (owned externally)
    
    /**
     * @brief Safely get an annotation item by ID.
     * @param id Annotation ID
     * @return Item pointer, or nullptr if not found or deleted
     * 
     * SAFETY: Validates that the item exists and is still valid via QPointer.
     * Also cleans up stale entries from the map.
     */
    TextAnnotationItem* getAnnotationItemSafe(int id);
    QString m_currentPageId;                               // For new annotations
    void onTextEditingStarted(TextAnnotationItem* item);
    void onTextEditingFinished(TextAnnotationItem* item);
    void onTextDeleteRequested(TextAnnotationItem* item);
    void createTextAnnotationAt(const QPointF& pos);
    void createTextAnnotationInRect(const QRectF& rect);
    
    // Text tool drag state
    bool m_isDrawingTextBox = false;
    QPointF m_textBoxStartPoint;
    QGraphicsRectItem* m_textBoxRubberBand = nullptr;

    // Colors
    static const QColor TEMP_COLOR;
    static const QColor MEASUREMENT_COLOR;
    static const QColor HIGHLIGHT_COLOR;
    static const QColor POINT_COLOR;
    static const QColor UNASSIGNED_COLOR;

    // Scene modification guard to prevent re-entrancy issues
    bool m_isModifyingScene;
    
    // Scene ready flag - false during scene modifications, true when safe
    bool m_sceneReady = false;
    
    // Helper to check if scene operations are safe
    bool isSceneSafe() const { return m_scene && m_sceneReady && !m_isModifyingScene; }
};

#endif // BLUEPRINTVIEW_H
