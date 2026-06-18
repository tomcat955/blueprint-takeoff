#include "BlueprintView.h"
#include "MathUtils.h"
#include "TextAnnotationItem.h"
#include "TextStyleBar.h"
#include "../core/DebugLogger.h"
#include "../core/CrashHandler.h"

#include <QtConcurrent>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QContextMenuEvent>
#include <QInputDialog>
#include <QGraphicsEllipseItem>
#include <QPen>
#include <QBrush>
#include <QPainter>
#include <QPixmap>
#include <QCursor>
#include <QMainWindow>
#include <QStatusBar>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QStandardPaths>

// Helper to write performance logs to a file
static void perfLog(const QString& msg) {
    static QString logPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/blueprint_perf.log";
    QFile file(logPath);
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream stream(&file);
        stream << msg << "\n";
    }
}
#include <QScrollBar>
#include <QDebug>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QApplication>
#include <cmath>

// Color constants
const QColor BlueprintView::TEMP_COLOR(255, 165, 0);        // Orange for temporary
const QColor BlueprintView::MEASUREMENT_COLOR(0, 150, 0);   // Green for completed
const QColor BlueprintView::HIGHLIGHT_COLOR(255, 0, 0);     // Red for highlighted
const QColor BlueprintView::POINT_COLOR(0, 100, 255);       // Blue for points
const QColor BlueprintView::UNASSIGNED_COLOR(220, 130, 0);  // Amber for items without a designation yet

// Snap tolerance in screen pixels
// Snap radius in screen pixels — the cursor needs to be within this many
// on-screen pixels of a snap candidate. Scaled to scene units by /zoom.
// 18px is ~50% wider than CAD defaults but matches the user's reported
// feel ("hard to land on PDF lines"). High zooms still scale this down,
// so power users keep precision.
const double BlueprintView::SNAP_TOLERANCE_SCREEN = 18.0;
BlueprintView::BlueprintView(QWidget* parent)
    : QGraphicsView(parent)
    , m_scene(nullptr)
    , m_imageItem(nullptr)
    , m_currentTool(Tool::None)
    , m_tempStartPoint(nullptr)
    , m_rubberBand(nullptr)
    , m_highlightedMeasurementIds()
    , m_isPanning(false)
    , m_nextMeasurementId(1)
    , m_highlightRect(nullptr)
    , m_highlightTimer(nullptr)
    , m_snapIndicator(nullptr)
    , m_snapLabel(nullptr)
    , m_snapEnabled(true)
    , m_isModifyingScene(false)
    , m_sceneReady(false)
{
    setupScene();
    setMouseTracking(true);
    setRenderHint(QPainter::Antialiasing);
    setRenderHint(QPainter::SmoothPixmapTransform);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorUnderMouse);
    setDragMode(QGraphicsView::NoDrag);
    setFocusPolicy(Qt::StrongFocus);
    
    // Optimize viewport for smoother panning
    setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
    setCacheMode(QGraphicsView::CacheBackground);
    setOptimizationFlags(QGraphicsView::DontSavePainterState | QGraphicsView::DontAdjustForAntialiasing);
    
    // Set up highlight auto-clear timer
    m_highlightTimer = new QTimer(this);
    m_highlightTimer->setSingleShot(true);
    connect(m_highlightTimer, &QTimer::timeout, this, &BlueprintView::clearHighlight);
    
    // Connect line detection watcher for background processing
    connect(&m_lineDetectionWatcher, &QFutureWatcher<QVector<DetectedLine>>::finished,
            this, &BlueprintView::onLineDetectionFinished);
}

BlueprintView::~BlueprintView()
{
    // Cancel and wait for any pending line detection
    if (m_lineDetectionWatcher.isRunning()) {
        m_lineDetectionWatcher.cancel();
        m_lineDetectionWatcher.waitForFinished();
    }
    // Scene cleanup is automatic with parent
}

void BlueprintView::setupScene()
{
    m_scene = new QGraphicsScene(this);
    setScene(m_scene);
    m_scene->setBackgroundBrush(QBrush(QColor(255, 255, 255)));  // White background
}

bool BlueprintView::loadImage(const QString& filePath)
{
    QPixmap pixmap(filePath);
    if (pixmap.isNull()) {
        return false;
    }

    displayPixmap(pixmap);
    return true;
}

bool BlueprintView::loadFromImage(const QImage& image, bool skipLineDetection)
{
    if (image.isNull()) {
        return false;
    }

    QElapsedTimer convTimer;
    convTimer.start();
    
    // Use move semantics for efficiency
    QPixmap pixmap = QPixmap::fromImage(image, Qt::AutoColor | Qt::NoFormatConversion);
    
    qDebug() << "[PERF] QImage->QPixmap conversion took" << convTimer.elapsed() << "ms";
    
    if (pixmap.isNull()) {
        return false;
    }

    displayPixmap(pixmap);
    
    // Only run line detection if not skipping (i.e., not loading from cache)
    if (!skipLineDetection) {
        detectPdfLinesAsync(image);
    }
    
    return true;
}

bool BlueprintView::loadFromPixmap(const QPixmap& pixmap, bool skipLineDetection)
{
    if (pixmap.isNull()) {
        return false;
    }

    displayPixmap(pixmap);

    // Run PDF line detection if the caller hasn't already provided cached
    // lines. The original code assumed "pixmap cached → lines cached too",
    // but the pixmap and line caches can be out of sync (e.g. after a
    // cache wipe or when only the pixmap was warmed by a prior session).
    // Without this, snap-to-PDF-line silently fails on any page loaded
    // through the pixmap fast-path.
    if (!skipLineDetection) {
        detectPdfLinesAsync(pixmap.toImage());
    }
    
    return true;
}

const QPixmap* BlueprintView::currentPixmap() const
{
    if (!m_currentPixmap.isNull()) {
        return &m_currentPixmap;
    }
    return nullptr;
}

void BlueprintView::displayPixmap(const QPixmap& pixmap)
{
    // SAFETY: Critical invariant checks
    Q_ASSERT(m_scene && "Scene must exist before displaying pixmap");
    Q_ASSERT(!pixmap.isNull() && "Cannot display null pixmap");
    
    // Guard against re-entrant calls
    if (m_isModifyingScene) {
        return;
    }
    m_isModifyingScene = true;
    
    QElapsedTimer perfTimer;
    perfTimer.start();
    
    // OPTIMIZATION: Reuse existing image item if possible (avoids full scene rebuild)
    bool reusingImageItem = (m_imageItem != nullptr && m_scene != nullptr);
    QSize oldSize = reusingImageItem ? m_currentPixmap.size() : QSize();
    
    // Store for currentPixmap() access
    m_currentPixmap = pixmap;
    
    if (reusingImageItem) {
        // Fast path: just swap the pixmap, don't rebuild the scene
        qDebug() << "[DISPLAY] Fast path - reusing existing image item";
        
        // Clear overlays only (not the image item)
        for (auto* rect : m_textHighlightRects) {
            if (rect) m_scene->removeItem(rect);
            delete rect;
        }
        m_textHighlightRects.clear();
        m_currentHighlightRects.clear();
        m_currentHighlightColor.clear();
        
        // Clear measurement graphics
        for (auto it = m_measurementGraphics.begin(); it != m_measurementGraphics.end(); ++it) {
            for (QGraphicsItem* item : it.value()) {
                if (item) {
                    m_scene->removeItem(item);
                    delete item;
                }
            }
        }
        m_measurementGraphics.clear();
        
        // Clear temp items
        for (auto* line : m_tempLines) {
            if (line) {
                m_scene->removeItem(line);
                delete line;
            }
        }
        m_tempLines.clear();
        
        if (m_tempStartPoint) {
            m_scene->removeItem(m_tempStartPoint);
            delete m_tempStartPoint;
            m_tempStartPoint = nullptr;
        }
        
        if (m_rubberBand) {
            m_scene->removeItem(m_rubberBand);
            delete m_rubberBand;
            m_rubberBand = nullptr;
        }
        
        if (m_tradeLensHighlight) {
            m_scene->removeItem(m_tradeLensHighlight);
            delete m_tradeLensHighlight;
            m_tradeLensHighlight = nullptr;
        }
        
        if (m_dimensionHighlightRect) {
            m_scene->removeItem(m_dimensionHighlightRect);
            delete m_dimensionHighlightRect;
            m_dimensionHighlightRect = nullptr;
        }
        
        if (m_dimensionHighlightLabel) {
            m_scene->removeItem(m_dimensionHighlightLabel);
            delete m_dimensionHighlightLabel;
            m_dimensionHighlightLabel = nullptr;
        }
        
        m_tempPoints.clear();
        
        // Swap the pixmap (fast operation)
        m_imageItem->setPixmap(pixmap);
        
        // Only update scene rect and fit if size changed
        if (pixmap.size() != oldSize) {
            m_scene->setSceneRect(pixmap.rect());
            fitInView(m_imageItem, Qt::KeepAspectRatio);
            qDebug() << "[DISPLAY] Size changed, refitting view";
        }
    } else {
        // Slow path: full scene rebuild (first load or after clearImage)
        qDebug() << "[DISPLAY] Slow path - full scene rebuild";
        
        // Clear all pointer lists BEFORE calling scene->clear()
        m_textHighlightRects.clear();
        m_currentHighlightRects.clear();
        m_currentHighlightColor.clear();
        m_measurementGraphics.clear();
        m_tempLines.clear();
        m_tempStartPoint = nullptr;
        m_rubberBand = nullptr;
        m_tempPoints.clear();
        m_imageItem = nullptr;

        // Now safe to clear the scene
        if (m_scene) {
            m_tradeLensHighlight = nullptr;
            m_dimensionHighlightRect = nullptr;
            m_dimensionHighlightLabel = nullptr;
            m_textHighlightRects.clear();
            
            m_scene->clear();
        }

        // Add the image
        if (m_scene) {
            m_imageItem = m_scene->addPixmap(pixmap);
            if (m_imageItem) {
                m_imageItem->setZValue(0);
                m_imageItem->setTransformationMode(Qt::SmoothTransformation);
            }

            m_scene->setSceneRect(pixmap.rect());
            if (m_imageItem) {
                fitInView(m_imageItem, Qt::KeepAspectRatio);
            }
        }
    }
    
    m_isModifyingScene = false;
    m_sceneReady = true;
    
    qDebug() << "[DISPLAY] displayPixmap took" << perfTimer.elapsed() << "ms (reused:" << reusingImageItem << ")";
}

void BlueprintView::safeRemoveItem(QGraphicsItem* item)
{
    // SAFETY: Validate item before removing from scene
    // Prevents crashes from corrupted or mismatched scene pointers
    if (!item) {
        return;
    }
    
    if (!m_scene) {
        return;
    }
    
    QGraphicsScene* itemScene = item->scene();
    if (itemScene == m_scene) {
        // Item belongs to this scene - safe to remove
        m_scene->removeItem(item);
    } else if (itemScene != nullptr) {
        // Item belongs to a different scene - log and skip to prevent crash
        qWarning() << "[BlueprintView] safeRemoveItem: item" << item 
                   << "belongs to different scene" << itemScene 
                   << "expected" << m_scene << "- skipping removal";
    }
    // If itemScene is null, item was already removed from all scenes - safe to ignore
}

bool BlueprintView::isItemValid(QGraphicsItem* item) const
{
    // SAFETY: Check if item is non-null and belongs to our scene
    if (!item) {
        return false;
    }
    
    if (!m_scene) {
        return false;
    }
    
    // Item is valid if it belongs to our scene
    return item->scene() == m_scene;
}

void BlueprintView::safeDeleteItem(QGraphicsItem*& item)
{
    // SAFETY: Remove from scene, delete, and null pointer atomically
    if (!item) {
        return;
    }
    
    qDebug() << "[SceneOp] safeDeleteItem:" << item << "type:" << item->type();
    
    // First remove from scene (if it belongs to our scene)
    safeRemoveItem(item);
    
    // Now safe to delete
    delete item;
    item = nullptr;
}

bool BlueprintView::hasImage() const
{
    return m_imageItem != nullptr;
}

void BlueprintView::clearImage()
{
    // Mark scene as NOT ready for operations
    m_sceneReady = false;
    
    // Cancel any pending background line detection
    if (m_lineDetectionWatcher.isRunning()) {
        m_lineDetectionWatcher.cancel();
        // Don't wait - just mark as pending cancelled
    }
    m_lineDetectionPending = false;
    
    // Guard against re-entrant calls
    if (m_isModifyingScene) {
        return;
    }
    m_isModifyingScene = true;
    
    // Clear all pointer lists BEFORE calling scene->clear()
    // This prevents any callbacks from accessing deleted items
    m_textHighlightRects.clear();
    m_currentHighlightRects.clear();
    m_currentHighlightColor.clear();
    m_measurementGraphics.clear();
    m_tempLines.clear();
    m_tempStartPoint = nullptr;
    m_rubberBand = nullptr;
    m_highlightRect = nullptr;
    m_imageItem = nullptr;
    
    // Now safe to clear the scene (deletes all items)
    if (m_scene) {
        m_scene->clear();
    }
    
    if (m_highlightTimer) {
        m_highlightTimer->stop();
    }
    m_tempPoints.clear();
    
    m_isModifyingScene = false;
    // Clear detected PDF lines
    m_detectedPdfLines.clear();
    m_calibration.reset();
    m_nextMeasurementId = 1;
}

void BlueprintView::setTool(Tool tool)
{
    if (m_currentTool != Tool::None) {
        cancelCurrentTool();
    }
    m_currentTool = tool;
    
    // Update cursor
    if (tool == Tool::None) {
        setCursor(Qt::OpenHandCursor);
    } else {
        setCursor(Qt::CrossCursor);
    }
}

Tool BlueprintView::currentTool() const
{
    return m_currentTool;
}

const Calibration& BlueprintView::calibration() const
{
    return m_calibration;
}

Calibration& BlueprintView::calibration()
{
    return m_calibration;
}

void BlueprintView::setCalibration(const Calibration& calibration)
{
    m_calibration = calibration;
}

void BlueprintView::addMeasurement(const Measurement& measurement)
{
    createMeasurementGraphics(measurement);
    
    // Also add to page measurements for snap (avoid duplicates)
    bool found = false;
    for (int i = 0; i < m_pageMeasurements.size(); ++i) {
        if (m_pageMeasurements[i].id() == measurement.id()) {
            m_pageMeasurements[i] = measurement;
            found = true;
            break;
        }
    }
    if (!found) {
        m_pageMeasurements.append(measurement);
    }
}

void BlueprintView::removeMeasurement(int measurementId)
{
    if (m_measurementGraphics.contains(measurementId)) {
        // Remove graphics items
        for (QGraphicsItem* item : m_measurementGraphics[measurementId]) {
            safeRemoveItem(item);
            delete item;
        }
        m_measurementGraphics.remove(measurementId);
        m_countPoints.remove(measurementId);

        // Clear highlight if this was a highlighted measurement
        m_highlightedMeasurementIds.remove(measurementId);
        m_unassignedMeasurementIds.remove(measurementId);

        // Remove any designation label that belonged to this measurement.
        if (QGraphicsSimpleTextItem* labelItem = m_measurementLabels.value(measurementId, nullptr)) {
            safeRemoveItem(labelItem);
            delete labelItem;
            m_measurementLabels.remove(measurementId);
        }
        
        // Remove from page measurements for snap
        for (int i = m_pageMeasurements.size() - 1; i >= 0; --i) {
            if (m_pageMeasurements[i].id() == measurementId) {
                m_pageMeasurements.removeAt(i);
                break;
            }
        }
    }
}

void BlueprintView::highlightMeasurement(int measurementId)
{
    if (measurementId < 0) {
        highlightMeasurements(QSet<int>());
        return;
    }
    highlightMeasurements({measurementId});
}

void BlueprintView::highlightMeasurements(const QSet<int>& measurementIds)
{
    // Restore all previously highlighted measurements to their resting color
    // (which depends on whether they have a designation assigned).
    for (int id : m_highlightedMeasurementIds) {
        if (!m_measurementGraphics.contains(id)) continue;
        const QColor restColor = m_unassignedMeasurementIds.contains(id)
            ? UNASSIGNED_COLOR
            : MEASUREMENT_COLOR;
        for (QGraphicsItem* item : m_measurementGraphics[id]) {
            if (auto* lineItem = dynamic_cast<QGraphicsLineItem*>(item)) {
                QPen pen = lineItem->pen();
                pen.setColor(restColor);
                lineItem->setPen(pen);
            } else if (auto* ellipseItem = dynamic_cast<QGraphicsEllipseItem*>(item)) {
                ellipseItem->setBrush(QBrush(restColor));
            }
        }
    }

    m_highlightedMeasurementIds = measurementIds;

    // Highlight the new set
    for (int id : m_highlightedMeasurementIds) {
        if (!m_measurementGraphics.contains(id)) continue;
        for (QGraphicsItem* item : m_measurementGraphics[id]) {
            if (auto* lineItem = dynamic_cast<QGraphicsLineItem*>(item)) {
                QPen pen = lineItem->pen();
                pen.setColor(HIGHLIGHT_COLOR);
                lineItem->setPen(pen);
            } else if (auto* ellipseItem = dynamic_cast<QGraphicsEllipseItem*>(item)) {
                ellipseItem->setBrush(QBrush(HIGHLIGHT_COLOR));
            }
        }
    }
}

bool BlueprintView::focusMeasurement(int measurementId, bool zoom)
{
    auto it = m_measurementGraphics.find(measurementId);
    if (it == m_measurementGraphics.end()) return false;
    QRectF bounds;
    for (QGraphicsItem* g : it.value()) {
        if (g) bounds = bounds.united(g->sceneBoundingRect());
    }
    if (bounds.isNull()) return false;
    // Pad so a perfectly horizontal/vertical line still has area (zoomToRect
    // rejects empty rects) and the item isn't framed edge-to-edge.
    bounds.adjust(-20, -20, 20, 20);
    if (zoom) zoomToRect(bounds, 0.6);
    else      panToRect(bounds);
    return true;
}

void BlueprintView::setMeasurementLabel(int measurementId,
                                        const QString& designation,
                                        double lengthInches,
                                        const QPointF& anchorScenePos)
{
    if (!m_scene) return;
    // Count markers don't get a per-item canvas label (would clutter at high
    // density) — the type is shown by color + in the tree/tally.
    if (m_countPoints.contains(measurementId)) return;

    // Build the human-readable label. "(unassigned)" is shown in italic when
    // there is no designation yet.
    const bool unassigned = designation.isEmpty();
    const double lengthFeet = lengthInches / 12.0;
    QString lengthStr;
    if (lengthInches < 12.0) {
        lengthStr = QString("%1\"").arg(lengthInches, 0, 'f', 2);
    } else {
        const int feetWhole = static_cast<int>(lengthFeet);
        const double inchRem = lengthInches - feetWhole * 12.0;
        lengthStr = QString("%1'-%2\"").arg(feetWhole).arg(inchRem, 0, 'f', 1);
    }
    const QString labelText = unassigned
        ? QString("(unassigned) %1").arg(lengthStr)
        : QString("%1  %2").arg(designation, lengthStr);

    QGraphicsSimpleTextItem* labelItem = m_measurementLabels.value(measurementId, nullptr);
    if (!labelItem) {
        labelItem = m_scene->addSimpleText(labelText);
        if (!labelItem) return;
        labelItem->setZValue(52);
        m_measurementLabels[measurementId] = labelItem;
    } else {
        labelItem->setText(labelText);
    }

    QFont f = labelItem->font();
    f.setPointSize(8);
    f.setItalic(unassigned);
    f.setBold(!unassigned);
    labelItem->setFont(f);
    labelItem->setBrush(QBrush(unassigned ? QColor(180, 30, 30) : QColor(20, 70, 20)));
    labelItem->setVisible(m_showDesignationLabels);

    // Anchor a few pixels above and to the right of the measurement anchor
    // so the text never overlaps the line itself.
    labelItem->setPos(anchorScenePos + QPointF(6, -16));
}

void BlueprintView::setShowDesignationLabels(bool show)
{
    m_showDesignationLabels = show;
    for (QGraphicsSimpleTextItem* labelItem : m_measurementLabels) {
        if (labelItem) labelItem->setVisible(show);
    }
}

void BlueprintView::setMeasurementAssigned(int measurementId, bool assigned)
{
    if (assigned) {
        m_unassignedMeasurementIds.remove(measurementId);
    } else {
        m_unassignedMeasurementIds.insert(measurementId);
    }
    if (!m_measurementGraphics.contains(measurementId)) return;
    // Don't override the highlight color if this measurement is currently
    // highlighted via QuoteDock or MeasurementPanel selection.
    if (m_highlightedMeasurementIds.contains(measurementId)) return;
    // Count markers carry their own per-type color (set at creation); don't
    // recolor them to the generic line color.
    if (m_countPoints.contains(measurementId)) return;

    const QColor target = assigned ? MEASUREMENT_COLOR : UNASSIGNED_COLOR;
    for (QGraphicsItem* item : m_measurementGraphics[measurementId]) {
        if (auto* lineItem = dynamic_cast<QGraphicsLineItem*>(item)) {
            QPen pen = lineItem->pen();
            pen.setColor(target);
            lineItem->setPen(pen);
        } else if (auto* ellipseItem = dynamic_cast<QGraphicsEllipseItem*>(item)) {
            ellipseItem->setBrush(QBrush(target));
        }
    }
}

void BlueprintView::clearMeasurements()
{
    for (auto it = m_measurementGraphics.begin(); it != m_measurementGraphics.end(); ++it) {
        for (QGraphicsItem* item : it.value()) {
            safeRemoveItem(item);
            delete item;
        }
    }
    m_measurementGraphics.clear();
    m_countPoints.clear();
    m_highlightedMeasurementIds.clear();
    m_unassignedMeasurementIds.clear();
    for (auto it = m_measurementLabels.begin(); it != m_measurementLabels.end(); ++it) {
        if (it.value()) {
            safeRemoveItem(it.value());
            delete it.value();
        }
    }
    m_measurementLabels.clear();
    m_pageMeasurements.clear();
}

void BlueprintView::setPageMeasurementsForSnap(const QVector<Measurement>& measurements)
{
    m_pageMeasurements = measurements;
}

void BlueprintView::setSnapEnabled(bool enabled)
{
    m_snapEnabled = enabled;
    if (!enabled) {
        // Hide snap indicator
        if (m_snapIndicator) {
            m_snapIndicator->setVisible(false);
        }
        if (m_snapLabel) {
            m_snapLabel->setVisible(false);
        }
        m_currentSnap = SnapResult();
        // Clear detected lines when snap is disabled
        m_detectedPdfLines.clear();
    } else {
        // When enabling snap, detect lines if we have an image (async)
        if (m_imageItem && !m_imageItem->pixmap().isNull()) {
            detectPdfLinesAsync(m_imageItem->pixmap().toImage());
        }
    }
}

bool BlueprintView::isSnapEnabled() const
{
    return m_snapEnabled;
}

const SnapResult& BlueprintView::currentSnap() const
{
    return m_currentSnap;
}

void BlueprintView::setOcrTextBoxes(const QVector<ProjectDatabase::TextBox>& boxes)
{
    m_ocrTextBoxes = boxes;
}

void BlueprintView::setDetectedPdfLines(const QVector<DetectedLine>& lines)
{
    // Cancel any pending detection since we're using cached lines
    if (m_lineDetectionWatcher.isRunning()) {
        m_lineDetectionWatcher.cancel();
    }
    m_lineDetectionPending = false;
    m_detectedPdfLines = lines;
    qDebug() << "[SNAP] Using" << lines.size() << "cached PDF lines for snapping";
}

void BlueprintView::updateSnapIndicator(const SnapResult& snap)
{
    if (!m_scene) return;

    // Distinct color per snap type (warmer = higher precision feature).
    QColor color;
    switch (snap.type) {
        case SnapType::Endpoint:      color = QColor(  0, 200,   0); break; // green
        case SnapType::PdfEndpoint:   color = QColor(  0, 170,  60); break; // darker green
        case SnapType::Intersection:  color = QColor(255,  60,  60); break; // red ✕
        case SnapType::Midpoint:      color = QColor(  0, 150, 255); break; // blue
        case SnapType::PdfMidpoint:   color = QColor( 60, 130, 220); break; // darker blue
        case SnapType::Perpendicular: color = QColor(255, 180,   0); break; // amber ⊥
        case SnapType::OnSegment:     color = QColor(255, 150,   0); break; // orange
        case SnapType::PdfOnLine:     color = QColor(180, 110,   0); break; // dark orange
        default:
            hideSnapIndicator();
            return;
    }
    
    // Indicator size — keep ~12 screen px so it's visible regardless of zoom.
    const double zoom = transform().m11() > 0 ? transform().m11() : 1.0;
    const double indicatorRadius = 12.0 / zoom;
    const double penWidth = 3.0 / zoom;

    // Outer high-contrast ring (white halo) — makes the snap glyph readable
    // against dense PDF line work without depending on the inner color.
    if (!m_snapIndicator) {
        m_snapIndicator = m_scene->addEllipse(0, 0, 1, 1);
        m_snapIndicator->setZValue(200);
    }
    m_snapIndicator->setRect(
        snap.point.x() - indicatorRadius,
        snap.point.y() - indicatorRadius,
        indicatorRadius * 2,
        indicatorRadius * 2
    );
    // White outline + colored fill = "highlight ring" you can't miss.
    QPen pen(Qt::white, penWidth + (2.0 / zoom));
    pen.setCosmetic(false);
    m_snapIndicator->setPen(pen);
    QColor fill = color;
    fill.setAlpha(180);
    m_snapIndicator->setBrush(QBrush(fill));
    m_snapIndicator->setVisible(true);

    // Snap label (E/X/M/⊥/S) next to the ring
    if (!m_snapLabel) {
        m_snapLabel = m_scene->addSimpleText("");
        m_snapLabel->setZValue(201);
    }
    m_snapLabel->setText(SnapEngine::snapTypeLabel(snap.type));
    m_snapLabel->setBrush(Qt::black);
    const double labelOffset = (indicatorRadius + 2.0 / zoom);
    m_snapLabel->setPos(snap.point.x() + labelOffset, snap.point.y() - labelOffset);
    QFont font = m_snapLabel->font();
    font.setPointSizeF(11.0 / zoom);
    font.setBold(true);
    m_snapLabel->setFont(font);
    m_snapLabel->setVisible(true);

    // Cursor feedback — when measure tools are active the cursor is already
    // a plain crosshair, so we swap to a bright-green crosshair pixmap when
    // snap is locked. Color cues the user "you're snapped" without changing
    // the cursor shape they're used to.
    static const QCursor snapCursor = []() {
        QPixmap pm(24, 24);
        pm.fill(Qt::transparent);
        QPainter painter(&pm);
        painter.setRenderHint(QPainter::Antialiasing);
        // White halo first for contrast on any background
        painter.setPen(QPen(QColor(255, 255, 255, 220), 4));
        painter.drawLine(0, 12, 24, 12);
        painter.drawLine(12, 0, 12, 24);
        painter.drawEllipse(QPointF(12, 12), 4.5, 4.5);
        // Bright green on top
        painter.setPen(QPen(QColor(0, 220, 0), 2));
        painter.drawLine(0, 12, 24, 12);
        painter.drawLine(12, 0, 12, 24);
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QPointF(12, 12), 4.5, 4.5);
        return QCursor(pm, 12, 12);
    }();
    if (viewport()) {
        viewport()->setCursor(snapCursor);
    }

    // Status bar feedback — short message naming what was snapped to.
    if (QWidget* w = window()) {
        if (QMainWindow* mw = qobject_cast<QMainWindow*>(w)) {
            mw->statusBar()->showMessage(QString("Snap: %1")
                .arg(SnapEngine::snapTypeString(snap.type)), 1500);
        }
    }
}

SnapResult BlueprintView::computeSnap(QPointF scenePos, Qt::KeyboardModifiers mods) const
{
    if (!m_snapEnabled) return SnapResult();
    // Shift acts as the universal "don't snap right now" override — same
    // muscle memory as AutoCAD / Bluebeam (hold Shift to escape the magnet).
    if (mods & Qt::ShiftModifier) return SnapResult();
    if (m_pageMeasurements.isEmpty() && m_detectedPdfLines.isEmpty()) return SnapResult();

    // Diagnostic: log once per second, including the CLOSEST PDF line and
    // its distance so we can verify whether the user's cursor is actually
    // within snap tolerance of any detected line.
    {
        static qint64 lastLog = 0;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastLog > 1000) {
            lastLog = now;
            const double zoomNow = transform().m11();
            const double tolPx = SNAP_TOLERANCE_SCREEN / (zoomNow > 0 ? zoomNow : 1.0);

            double bestDist = std::numeric_limits<double>::infinity();
            QPointF bestPt;
            for (const auto& l : m_detectedPdfLines) {
                // distance from cursor to segment
                const double abx = l.end.x() - l.start.x();
                const double aby = l.end.y() - l.start.y();
                const double abLen2 = abx * abx + aby * aby;
                QPointF foot = l.start;
                if (abLen2 > 1e-10) {
                    double t = ((scenePos.x() - l.start.x()) * abx
                              + (scenePos.y() - l.start.y()) * aby) / abLen2;
                    t = qBound(0.0, t, 1.0);
                    foot = QPointF(l.start.x() + t * abx, l.start.y() + t * aby);
                }
                const double dx = foot.x() - scenePos.x();
                const double dy = foot.y() - scenePos.y();
                const double d = std::sqrt(dx * dx + dy * dy);
                if (d < bestDist) { bestDist = d; bestPt = foot; }
            }
            qDebug().noquote() << QString(
                "[SNAP-DBG] cursor=(%1,%2) zoom=%3 tolPx=%4 meas=%5 pdfLines=%6 closestPdf=%7px @(%8,%9)")
                .arg(scenePos.x(), 0, 'f', 1).arg(scenePos.y(), 0, 'f', 1)
                .arg(zoomNow, 0, 'f', 2).arg(tolPx, 0, 'f', 1)
                .arg(m_pageMeasurements.size()).arg(m_detectedPdfLines.size())
                .arg(bestDist == std::numeric_limits<double>::infinity() ? -1.0 : bestDist, 0, 'f', 1)
                .arg(bestPt.x(), 0, 'f', 1).arg(bestPt.y(), 0, 'f', 1);
        }
    }

    const double zoom = transform().m11() > 0 ? transform().m11() : 1.0;
    const double tolPage = SNAP_TOLERANCE_SCREEN / zoom;

    // When the user is mid-draw (m_tempPoints holds the in-progress vertices),
    // the last committed point is the anchor for Perpendicular snap. Outside
    // drawing, no anchor → no perpendicular candidates fire.
    const QPointF* anchor = (!m_tempPoints.isEmpty()) ? &m_tempPoints.last() : nullptr;

    // const_cast is sound: SnapEngine::findSnap is a stateless pure function.
    SnapEngine& engine = const_cast<SnapEngine&>(m_snapEngine);
    return engine.findSnap(scenePos, tolPage, m_pageMeasurements,
                           m_detectedPdfLines, anchor, -1);
}

void BlueprintView::hideSnapIndicator()
{
    if (m_snapIndicator) {
        m_snapIndicator->setVisible(false);
    }
    if (m_snapLabel) {
        m_snapLabel->setVisible(false);
    }
    m_currentSnap = SnapResult();

    // Restore the tool's normal cursor. Mirrors the logic in setTool() so
    // we don't strand the user with the green-snap cursor after the snap
    // releases.
    if (viewport()) {
        viewport()->unsetCursor();
    }
    setCursor(m_currentTool == Tool::None ? Qt::OpenHandCursor : Qt::CrossCursor);
}

void BlueprintView::setNextMeasurementId(int nextId)
{
    m_nextMeasurementId = nextId;
}

void BlueprintView::setHighlightRect(const QRectF& rect)
{
    // Clear any existing highlight
    clearHighlight();
    
    if (rect.isNull() || !rect.isValid() || rect.width() < 1 || rect.height() < 1) {
        return;
    }
    
    // Create highlight rectangle with semi-transparent yellow fill
    QPen pen(QColor(255, 165, 0), 3);  // Orange border
    QBrush brush(QColor(255, 255, 0, 100));  // Semi-transparent yellow
    
    m_highlightRect = m_scene->addRect(rect, pen, brush);
    m_highlightRect->setZValue(50);  // Above image but below measurements
    
    // Center the view on the highlight
    centerOn(rect.center());
    
    // Auto-clear after 10 seconds
    m_highlightTimer->start(10000);
}

void BlueprintView::clearHighlight()
{
    if (m_highlightRect) {
        safeRemoveItem(m_highlightRect);
        delete m_highlightRect;
        m_highlightRect = nullptr;
    }
    // NOTE: Don't clear text highlights here - they should persist until
    // user does a new search or navigates to a different page
    m_highlightTimer->stop();
}

void BlueprintView::setTextHighlights(const QVector<QRectF>& rectsPx, 
                                       const QString& color,
                                       bool zoomToFit)
{
    // Clear existing highlights
    clearTextHighlights();
    
    if (rectsPx.isEmpty()) {
        return;
    }
    
    // Get colors based on color name
    QColor borderColor, fillColor;
    if (color == "green") {
        borderColor = QColor(0, 200, 0, 200);
        fillColor = QColor(0, 255, 0, 80);
    } else if (color == "blue") {
        borderColor = QColor(0, 100, 255, 200);
        fillColor = QColor(0, 150, 255, 80);
    } else if (color == "pink") {
        borderColor = QColor(255, 100, 150, 200);
        fillColor = QColor(255, 150, 200, 80);
    } else if (color == "orange") {
        borderColor = QColor(255, 150, 0, 200);
        fillColor = QColor(255, 180, 50, 80);
    } else {  // Default yellow
        borderColor = QColor(255, 200, 0, 200);
        fillColor = QColor(255, 255, 0, 80);
    }
    
    QPen pen(borderColor, 2);
    QBrush brush(fillColor);
    
    QRectF firstRect;  // Zoom to first highlight only (not union of all)
    // Add padding to make highlights slightly larger (avoid cutting off text edges)
    const double padding = 3.0;
    
    for (const QRectF& rect : rectsPx) {
        if (!rect.isValid() || rect.width() < 1 || rect.height() < 1) {
            continue;
        }
        
        // Expand rect by padding on all sides
        QRectF paddedRect = rect.adjusted(-padding, -padding, padding, padding);
        
        QGraphicsRectItem* item = m_scene->addRect(paddedRect, pen, brush);
        item->setZValue(1000);  // Above everything
        m_textHighlightRects.append(item);
        
        // Keep first valid rect for zooming (use original rect for positioning)
        if (firstRect.isNull()) {
            firstRect = rect;
        }
    }
    
    // Zoom and center on FIRST highlight (not union - that could be huge)
    if (!firstRect.isNull()) {
        if (zoomToFit) {
            zoomToRect(firstRect, 0.25);  // Highlight fills 25% of viewport for better context
        } else {
            centerOn(firstRect.center());
        }
    }
    
    // Force viewport update to ensure highlights are visible immediately
    viewport()->update();
    
    // Auto-clear after 10 seconds
    m_highlightTimer->start(10000);
}

void BlueprintView::setTextHighlightAtIndex(const QVector<QRectF>& rectsPx,
                                            int zoomToIndex,
                                            const QString& color,
                                            bool zoomToFit)
{
    QElapsedTimer timer;
    timer.start();
    
    if (rectsPx.isEmpty()) {
        clearTextHighlights();
        m_currentHighlightRects.clear();
        return;
    }
    
    // Check if we already have these exact highlights drawn
    bool sameHighlights = (rectsPx.size() == m_currentHighlightRects.size() && 
                           color == m_currentHighlightColor &&
                           rectsPx == m_currentHighlightRects);
    
    perfLog(QString("[PERF] sameHighlights:%1 rects:%2 cached:%3 compare:%4ms")
            .arg(sameHighlights).arg(rectsPx.size()).arg(m_currentHighlightRects.size()).arg(timer.elapsed()));
    
    if (!sameHighlights) {
        // Different results or color - need to redraw all highlights
        
        // Safety check - ensure scene is valid
        if (!m_scene) {
            perfLog("[PERF] ERROR: m_scene is null, cannot draw highlights");
            return;
        }
        
        setUpdatesEnabled(false);
        clearTextHighlights();
        
        // Get colors based on color name
        QColor borderColor, fillColor;
        if (color == "green") {
            borderColor = QColor(0, 200, 0, 200);
            fillColor = QColor(0, 255, 0, 80);
        } else if (color == "blue") {
            borderColor = QColor(0, 100, 255, 200);
            fillColor = QColor(0, 150, 255, 80);
        } else if (color == "pink") {
            borderColor = QColor(255, 100, 150, 200);
            fillColor = QColor(255, 150, 200, 80);
        } else if (color == "orange") {
            borderColor = QColor(255, 150, 0, 200);
            fillColor = QColor(255, 180, 50, 80);
        } else {  // Default yellow
            borderColor = QColor(255, 200, 0, 200);
            fillColor = QColor(255, 255, 0, 80);
        }
        
        QPen pen(borderColor, 2);
        QBrush brush(fillColor);
        
        // Draw ALL highlights with padding
        const double padding = 3.0;
        
        for (const QRectF& rect : rectsPx) {
            if (!rect.isValid() || rect.width() < 1 || rect.height() < 1) {
                continue;
            }
            QRectF paddedRect = rect.adjusted(-padding, -padding, padding, padding);
            
            // Safety check before adding to scene
            if (m_scene) {
                QGraphicsRectItem* item = m_scene->addRect(paddedRect, pen, brush);
                if (item) {
                    item->setZValue(1000);
                    m_textHighlightRects.append(item);
                }
            }
        }
        
        // Store what we drew for future comparison
        m_currentHighlightRects = rectsPx;
        m_currentHighlightColor = color;
        
        setUpdatesEnabled(true);
        perfLog(QString("[PERF] Redraw took:%1ms (drew %2 rects)").arg(timer.elapsed()).arg(m_textHighlightRects.size()));
    }
    // else: Same highlights already drawn - skip expensive redraw!
    
    // Always pan to the target (this is fast)
    QRectF targetRect;
    if (zoomToIndex >= 0 && zoomToIndex < rectsPx.size()) {
        targetRect = rectsPx[zoomToIndex];
    } else if (!rectsPx.isEmpty()) {
        targetRect = rectsPx.first();
    } else {
        // No rectangles to pan to
        perfLog(QString("[PERF] No rects to pan to"));
        return;
    }
    
    if (!targetRect.isNull() && targetRect.isValid() && targetRect.width() > 0 && targetRect.height() > 0) {
        if (zoomToFit) {
            panToRect(targetRect);
        } else {
            centerOn(targetRect.center());
        }
    } else {
        perfLog(QString("[PERF] Invalid targetRect: %1,%2,%3,%4")
                .arg(targetRect.x()).arg(targetRect.y()).arg(targetRect.width()).arg(targetRect.height()));
    }
    
    perfLog(QString("[PERF] Pan took:%1ms").arg(timer.elapsed()));
    
    if (viewport()) {
        viewport()->update();
    }
    // Don't auto-clear text highlights with timer
    // m_highlightTimer->start(10000);
    
    perfLog(QString("[PERF] Total:%1ms").arg(timer.elapsed()));
}

void BlueprintView::setTextHighlightSingle(const QRectF& rectPx,
                                           const QString& color,
                                           bool panTo)
{
    QElapsedTimer timer;
    timer.start();
    
    // Safety check
    if (!m_scene) {
        perfLog("[PERF] ERROR: m_scene is null, cannot draw highlight");
        return;
    }
    
    if (!rectPx.isValid() || rectPx.width() < 1 || rectPx.height() < 1) {
        perfLog("[PERF] Invalid rectPx, clearing highlights");
        clearTextHighlights();
        return;
    }
    
    // Check if this is the same highlight we already have
    if (m_currentHighlightRects.size() == 1 && 
        m_currentHighlightRects.first() == rectPx &&
        m_currentHighlightColor == color) {
        // Same highlight already drawn - just pan
        if (panTo) {
            panToRect(rectPx);
        }
        perfLog(QString("[PERF] Same highlight, just panning. Total:%1ms").arg(timer.elapsed()));
        return;
    }
    
    // Need to draw new highlight
    setUpdatesEnabled(false);
    clearTextHighlights();
    
    // Get colors based on color name
    QColor borderColor, fillColor;
    if (color == "green") {
        borderColor = QColor(0, 200, 0, 200);
        fillColor = QColor(0, 255, 0, 80);
    } else if (color == "blue") {
        borderColor = QColor(0, 100, 255, 200);
        fillColor = QColor(0, 150, 255, 80);
    } else if (color == "pink") {
        borderColor = QColor(255, 100, 150, 200);
        fillColor = QColor(255, 150, 200, 80);
    } else if (color == "orange") {
        borderColor = QColor(255, 150, 0, 200);
        fillColor = QColor(255, 180, 50, 80);
    } else {  // Default yellow
        borderColor = QColor(255, 200, 0, 200);
        fillColor = QColor(255, 255, 0, 80);
    }
    
    QPen pen(borderColor, 2);
    QBrush brush(fillColor);
    
    // Add padding to make highlight slightly larger
    const double padding = 3.0;
    QRectF paddedRect = rectPx.adjusted(-padding, -padding, padding, padding);
    
    QGraphicsRectItem* item = m_scene->addRect(paddedRect, pen, brush);
    if (item) {
        item->setZValue(1000);
        m_textHighlightRects.append(item);
    }
    
    // Store what we drew for future comparison
    m_currentHighlightRects.clear();
    m_currentHighlightRects.append(rectPx);
    m_currentHighlightColor = color;
    
    setUpdatesEnabled(true);
    
    // Pan to the highlight
    if (panTo) {
        panToRect(rectPx);
    }
    
    if (viewport()) {
        viewport()->update();
    }
    
    perfLog(QString("[PERF] setTextHighlightSingle total:%1ms").arg(timer.elapsed()));
}

void BlueprintView::zoomToRect(const QRectF& rect, double fillRatio)
{
    DebugLogger::instance().log("ZOOM", "zoomToRect called", QVariantMap{
        {"rect", QString("%1,%2,%3,%4").arg(rect.x(), 0, 'f', 1).arg(rect.y(), 0, 'f', 1)
                 .arg(rect.width(), 0, 'f', 1).arg(rect.height(), 0, 'f', 1)},
        {"fillRatio", fillRatio},
        {"viewportSize", QString("%1x%2").arg(viewport()->width()).arg(viewport()->height())}
    });
    
    if (!rect.isValid() || rect.isEmpty()) {
        DebugLogger::instance().log("ZOOM", "Invalid rect, returning");
        return;
    }
    
    // fillRatio = how much of viewport the rect should fill (0.3 = 30%)
    // This leaves surrounding context visible
    QRectF viewRect = viewport()->rect();
    
    // Calculate scale needed to make rect fill desired portion of viewport
    double scaleX = (viewRect.width() * fillRatio) / rect.width();
    double scaleY = (viewRect.height() * fillRatio) / rect.height();
    double targetScale = qMin(scaleX, scaleY);
    
    DebugLogger::instance().log("ZOOM", "Calculated scale", QVariantMap{
        {"scaleX", scaleX},
        {"scaleY", scaleY},
        {"targetScale_raw", targetScale}
    });
    
    // Clamp to reasonable zoom bounds (0.5x to 4.0x)
    targetScale = qBound(0.5, targetScale, 4.0);
    
    // Reset transform and apply new scale
    resetTransform();
    scale(targetScale, targetScale);
    
    // Center on the target rectangle
    centerOn(rect.center());
    
    // Log final state
    QRectF visibleRect = mapToScene(viewport()->rect()).boundingRect();
    DebugLogger::instance().log("ZOOM", "Zoom applied", QVariantMap{
        {"actualScale", transform().m11()},
        {"visibleRect", QString("%1,%2,%3,%4").arg(visibleRect.x(), 0, 'f', 1).arg(visibleRect.y(), 0, 'f', 1)
                        .arg(visibleRect.width(), 0, 'f', 1).arg(visibleRect.height(), 0, 'f', 1)},
        {"targetCenter", QString("%1,%2").arg(rect.center().x(), 0, 'f', 1).arg(rect.center().y(), 0, 'f', 1)}
    });
}

void BlueprintView::panToRect(const QRectF& rect)
{
    double zoomBefore = transform().m11();
    
    qDebug() << "[PAN] panToRect called - zoom before:" << zoomBefore;
    
    DebugLogger::instance().log("ZOOM", "panToRect called (preserving zoom)", QVariantMap{
        {"rect", QString("%1,%2,%3,%4").arg(rect.x(), 0, 'f', 1).arg(rect.y(), 0, 'f', 1)
                 .arg(rect.width(), 0, 'f', 1).arg(rect.height(), 0, 'f', 1)},
        {"currentZoom", zoomBefore},
        {"targetCenter", QString("%1,%2").arg(rect.center().x(), 0, 'f', 1).arg(rect.center().y(), 0, 'f', 1)}
    });
    
    if (!rect.isValid() || rect.isEmpty()) {
        qDebug() << "[PAN] Invalid rect, returning";
        DebugLogger::instance().log("ZOOM", "Invalid rect in panToRect, returning");
        return;
    }
    
    // Just center on the target - DO NOT change zoom level
    centerOn(rect.center());
    
    double zoomAfter = transform().m11();
    qDebug() << "[PAN] After centerOn - zoom:" << zoomAfter << "changed:" << (qAbs(zoomAfter - zoomBefore) > 0.001);
    
    // Log final state
    QRectF visibleRect = mapToScene(viewport()->rect()).boundingRect();
    DebugLogger::instance().log("ZOOM", "Pan applied (zoom preserved)", QVariantMap{
        {"zoomLevel", zoomAfter},
        {"visibleRect", QString("%1,%2,%3,%4").arg(visibleRect.x(), 0, 'f', 1).arg(visibleRect.y(), 0, 'f', 1)
                        .arg(visibleRect.width(), 0, 'f', 1).arg(visibleRect.height(), 0, 'f', 1)}
    });
}

void BlueprintView::clearTextHighlights()
{
    // Guard against re-entrant calls during scene modification
    if (m_isModifyingScene) {
        return;
    }
    
    // Only attempt to delete if we have items AND a valid scene
    // Note: If m_scene->clear() was called, m_textHighlightRects should already 
    // be empty (we clear it in setImage/clearImage)
    if (m_scene && !m_textHighlightRects.isEmpty()) {
        m_isModifyingScene = true;
        
        // Take a copy of the list and clear it FIRST to prevent dangling pointers
        QVector<QGraphicsRectItem*> itemsToDelete = m_textHighlightRects;
        m_textHighlightRects.clear();
        
        for (QGraphicsRectItem* item : itemsToDelete) {
            if (item) {
                safeRemoveItem(item);
                delete item;
            }
        }
        
        m_isModifyingScene = false;
    }
    m_textHighlightRects.clear();  // Safety clear
    m_currentHighlightRects.clear();
    m_currentHighlightColor.clear();
}

QVector<QRectF> BlueprintView::getTextHighlightRects() const
{
    QVector<QRectF> rects;
    for (QGraphicsRectItem* item : m_textHighlightRects) {
        if (item && isItemValid(item)) {
            rects.append(item->rect());
        }
    }
    return rects;
}

// =============================================================================
// Debug Overlay for Embedded Text Runs
// =============================================================================

void BlueprintView::setShowEmbeddedTextOverlay(bool show)
{
    if (m_showEmbeddedTextOverlay == show) return;
    
    m_showEmbeddedTextOverlay = show;
    updateEmbeddedTextOverlay();
}

void BlueprintView::setEmbeddedTextRuns(const QVector<ProjectDatabase::EmbeddedTextRun>& runs)
{
    m_embeddedTextRuns = runs;
    if (m_showEmbeddedTextOverlay) {
        updateEmbeddedTextOverlay();
    }
}

void BlueprintView::updateEmbeddedTextOverlay()
{
    if (!isSceneSafe()) return;
    
    m_isModifyingScene = true;
    
    // Remove existing overlay items
    for (QGraphicsItem* item : m_embeddedTextOverlayItems) {
        if (item) {
            safeRemoveItem(item);
            delete item;
        }
    }
    m_embeddedTextOverlayItems.clear();
    
    // If overlay is disabled, we're done
    if (!m_showEmbeddedTextOverlay) {
        m_isModifyingScene = false;
        return;
    }
    
    // Use m_ocrTextBoxes which has correct coordinates from PDFium
    // This is the same coordinate system used by search highlights
    QPen pen(QColor(0, 150, 255, 180), 1.5);  // Blue outline
    QBrush brush(QColor(0, 150, 255, 40));    // Light blue fill
    QFont labelFont("Consolas", 8);
    
    for (const ProjectDatabase::TextBox& box : m_ocrTextBoxes) {
        // Validate bounding box
        if (box.w_px <= 0 || box.h_px <= 0) {
            continue;
        }
        
        QRectF bbox(box.x_px, box.y_px, box.w_px, box.h_px);
        
        if (!bbox.isValid() || bbox.isEmpty()) {
            continue;
        }
        
        // Draw bounding box
        QGraphicsRectItem* rectItem = m_scene->addRect(bbox, pen, brush);
        rectItem->setZValue(90);  // Above image, below measurements
        m_embeddedTextOverlayItems.append(rectItem);
        
        // Add text label above the box
        QString labelText = box.text;
        if (labelText.length() > 30) {
            labelText = labelText.left(27) + "...";
        }
        
        if (!labelText.isEmpty()) {
            QGraphicsSimpleTextItem* label = m_scene->addSimpleText(labelText, labelFont);
            label->setBrush(QColor(0, 100, 200));
            label->setPos(bbox.left(), bbox.top() - 12);
            label->setZValue(91);
            m_embeddedTextOverlayItems.append(label);
        }
        
        // Highlight punctuation with green dot
        if (box.text.contains('\'') || box.text.contains('"') || box.text.contains('-')) {
            QGraphicsEllipseItem* dot = m_scene->addEllipse(
                bbox.right() - 4, bbox.top() - 4, 6, 6,
                QPen(Qt::transparent), QBrush(QColor(0, 200, 0, 200)));
            dot->setZValue(92);
            dot->setToolTip("Has punctuation: " + box.text);
            m_embeddedTextOverlayItems.append(dot);
        }
    }
    
    m_isModifyingScene = false;
    
    qDebug() << "[OVERLAY] Drawn" << m_ocrTextBoxes.size() << "text boxes (PDFium coordinates)";
}

void BlueprintView::highlightDimensionBbox(const QRectF& bbox, const QString& text)
{
    if (!isSceneSafe()) return;
    
    clearDimensionHighlight();
    
    m_isModifyingScene = true;
    
    // Draw a highlighted rectangle for the selected dimension
    QPen pen(QColor(255, 100, 0), 3);  // Orange outline
    QBrush brush(QColor(255, 200, 0, 80));  // Yellow fill
    
    m_dimensionHighlightRect = m_scene->addRect(bbox, pen, brush);
    m_dimensionHighlightRect->setZValue(95);
    
    // Add label showing the parsed dimension
    QFont labelFont("Consolas", 10, QFont::Bold);
    m_dimensionHighlightLabel = m_scene->addSimpleText(text, labelFont);
    m_dimensionHighlightLabel->setBrush(QColor(255, 100, 0));
    m_dimensionHighlightLabel->setPos(bbox.left(), bbox.bottom() + 4);
    m_dimensionHighlightLabel->setZValue(96);
    
    m_isModifyingScene = false;
    
    qDebug() << "[OVERLAY] Highlighted dimension:" << text << "at" << bbox;
}

void BlueprintView::clearDimensionHighlight()
{
    if (m_dimensionHighlightRect) {
        // SAFETY: Check if item is still in a scene before removing/deleting
        // It may have been deleted by scene->clear() during page switch
        QGraphicsScene* itemScene = m_dimensionHighlightRect->scene();
        if (itemScene) {
            safeRemoveItem(m_dimensionHighlightRect);
            delete m_dimensionHighlightRect;
        }
        m_dimensionHighlightRect = nullptr;
    }
    
    if (m_dimensionHighlightLabel) {
        QGraphicsScene* itemScene = m_dimensionHighlightLabel->scene();
        if (itemScene) {
            safeRemoveItem(m_dimensionHighlightLabel);
            delete m_dimensionHighlightLabel;
        }
        m_dimensionHighlightLabel = nullptr;
    }
}

void BlueprintView::setTradeLensHighlight(const QRectF& bbox)
{
    if (!m_scene) return;
    
    // Remove existing highlight
    clearTradeLensHighlight();
    
    if (!bbox.isValid() || bbox.isEmpty()) return;
    
    // Expand the bounding box with padding for better visibility
    const double padding = 8.0;  // Pixels of padding around the text
    QRectF expandedBbox = bbox.adjusted(-padding, -padding, padding, padding);
    
    // Create highlight rectangle with bright orange color
    QPen pen(QColor(255, 100, 0), 4);  // Bright orange outline, thicker
    QBrush brush(QColor(255, 165, 0, 80));  // More visible semi-transparent orange fill
    
    m_tradeLensHighlight = m_scene->addRect(expandedBbox, pen, brush);
    m_tradeLensHighlight->setZValue(1000);  // On top of everything
}

void BlueprintView::clearTradeLensHighlight()
{
    if (m_tradeLensHighlight) {
        // SAFETY: Check if item is still in a scene before removing
        // It may have been deleted by scene->clear() during page switch
        QGraphicsScene* itemScene = m_tradeLensHighlight->scene();
        if (itemScene) {
            safeRemoveItem(m_tradeLensHighlight);
            delete m_tradeLensHighlight;
        }
        // If itemScene is null, item was already deleted - just nullify pointer
        m_tradeLensHighlight = nullptr;
    }
}

void BlueprintView::zoomToBbox(const QRectF& bbox, double padding)
{
    if (!bbox.isValid() || bbox.isEmpty()) return;
    
    // Expand bbox by padding
    QRectF paddedBbox = bbox.adjusted(-padding, -padding, padding, padding);
    
    // Fit the view to show the padded bbox
    fitInView(paddedBbox, Qt::KeepAspectRatio);
    
    // Apply a slight zoom out to give context
    scale(0.9, 0.9);
}

// =============================================================================
// Debug Token Overlay (Task A/B/D)
// =============================================================================

void BlueprintView::setShowTextTokens(bool show)
{
    if (m_showTextTokens == show) return;
    m_showTextTokens = show;
    updateDebugTokenOverlay();
}

void BlueprintView::setShowDimensionTokens(bool show)
{
    if (m_showDimensionTokens == show) return;
    m_showDimensionTokens = show;
    updateDebugTokenOverlay();
}

void BlueprintView::setShowPathOverlay(bool show)
{
    if (m_showPathOverlay == show) return;
    m_showPathOverlay = show;
    updatePathOverlay();
}

void BlueprintView::setPathPrimitives(const QVector<PathPrimitive>& paths)
{
    m_pathPrimitives = paths;
    if (m_showPathOverlay) {
        updatePathOverlay();
    }
}

void BlueprintView::setShowDimensionLinks(bool show)
{
    if (m_showDimensionLinks == show) return;
    m_showDimensionLinks = show;
    updateDebugTokenOverlay();
}

void BlueprintView::setDebugTokens(const QVector<TokenInfo>& tokens)
{
    m_debugTokens = tokens;
    if (m_showTextTokens || m_showDimensionTokens) {
        updateDebugTokenOverlay();
    }
}

void BlueprintView::setDimensionLinkCandidates(const QVector<CandidateInfo>& candidates)
{
    m_dimensionLinkCandidates = candidates;
    if (m_showDimensionLinks) {
        updateDebugTokenOverlay();
    }
}

void BlueprintView::setSelectedTokenId(int tokenId)
{
    if (m_selectedDebugTokenId == tokenId) return;
    m_selectedDebugTokenId = tokenId;
    updateDebugTokenOverlay();
}

void BlueprintView::setShowSplitBoundaries(bool show)
{
    if (m_showSplitBoundaries == show) return;
    m_showSplitBoundaries = show;
    updateDebugTokenOverlay();
}

QColor BlueprintView::getAngleBucketColor(double angle) const
{
    // Normalize angle to [0, PI) range using fmod
    // Both 0° and 180° are "horizontal", both 90° and 270° are "vertical"
    double normAngle = std::fmod(std::abs(angle), M_PI);
    
    // Tolerance for angle bucket matching (~5.7 degrees)
    const double ANGLE_TOLERANCE = 0.1;
    
    // Check for near-horizontal: 0° (≈ 0) or 180° (≈ π, but fmod reduces to ≈ 0)
    // Also check near-π for edge cases with floating point
    if (normAngle < ANGLE_TOLERANCE || normAngle > M_PI - ANGLE_TOLERANCE) {
        return QColor(0, 200, 0);  // Green = horizontal
    }
    
    // Check for near-vertical: 90° (≈ π/2)
    if (std::abs(normAngle - M_PI / 2.0) < ANGLE_TOLERANCE) {
        return QColor(0, 100, 255);  // Blue = vertical
    }
    
    // Anything else is rotated (diagonal text)
    return QColor(255, 150, 0);  // Orange = rotated
}

void BlueprintView::clearDebugOverlay()
{
    if (!isSceneSafe()) return;
    
    m_isModifyingScene = true;
    
    for (QGraphicsItem* item : m_debugOverlayItems) {
        if (item) {
            safeRemoveItem(item);
            delete item;
        }
    }
    m_debugOverlayItems.clear();
    
    if (m_dimensionLinkLine) {
        safeRemoveItem(m_dimensionLinkLine);
        delete m_dimensionLinkLine;
        m_dimensionLinkLine = nullptr;
    }
    
    m_isModifyingScene = false;
}

void BlueprintView::clearPathOverlay()
{
    if (!isSceneSafe()) return;
    
    m_isModifyingScene = true;
    
    for (QGraphicsItem* item : m_pathOverlayItems) {
        if (item) {
            safeRemoveItem(item);
            delete item;
        }
    }
    m_pathOverlayItems.clear();
    
    m_isModifyingScene = false;
}

void BlueprintView::clearVectorDimensionOverlay()
{
    if (!isSceneSafe()) return;
    
    m_isModifyingScene = true;
    
    for (QGraphicsItem* item : m_vectorDimOverlayItems) {
        if (item) {
            safeRemoveItem(item);
            delete item;
        }
    }
    m_vectorDimOverlayItems.clear();
    
    m_isModifyingScene = false;
}

void BlueprintView::setShowVectorDimensions(bool show)
{
    if (m_showVectorDimensions == show) return;
    m_showVectorDimensions = show;
    updateVectorDimensionOverlay();
}

void BlueprintView::setVectorDimensionSystems(const QVector<DimensionSystem>& systems)
{
    m_vectorDimensionSystems = systems;
    if (m_showVectorDimensions) {
        updateVectorDimensionOverlay();
    }
}

void BlueprintView::updateVectorDimensionOverlay()
{
    if (!isSceneSafe()) return;
    
    clearVectorDimensionOverlay();
    
    if (!m_showVectorDimensions || m_vectorDimensionSystems.isEmpty()) {
        return;
    }
    
    m_isModifyingScene = true;
    m_vectorDimItemToId.clear();  // Clear item-to-ID mapping
    
    // Colors for dimension system components
    QColor dimLineColor(255, 128, 0, 200);      // Orange for dimension line
    QColor extLineColor(0, 200, 255, 180);      // Cyan for extension lines
    QColor arrowColor(255, 0, 128, 200);        // Magenta for arrowheads
    QColor approvedColor(0, 255, 0, 200);       // Green for approved
    QColor rejectedColor(255, 0, 0, 200);       // Red for rejected
    
    QFont labelFont("Consolas", 10, QFont::Bold);
    
    for (const DimensionSystem& sys : m_vectorDimensionSystems) {
        // Use different colors for approved/rejected systems
        QColor currentDimColor = dimLineColor;
        if (sys.manualOverride) {
            currentDimColor = sys.approved ? approvedColor : (sys.rejected ? rejectedColor : dimLineColor);
        }
        
        // Build tooltip with status info
        QString status = sys.manualOverride 
            ? (sys.approved ? "✓ APPROVED" : (sys.rejected ? "✗ REJECTED" : "PENDING"))
            : "Click to review";
        QString tooltip = QString("Vector Dim: %1\nSpan: %2\"\nConf: %3%\n%4")
            .arg(sys.vectorDimId.left(12) + "...")
            .arg(QString::number(sys.spanInches, 'f', 2))
            .arg(QString::number(sys.confidence * 100, 'f', 0))
            .arg(status);
        
        // Draw dimension line (main clickable element)
        {
            QGraphicsLineItem* line = new QGraphicsLineItem(
                sys.dimensionLine.p1().x(), sys.dimensionLine.p1().y(),
                sys.dimensionLine.p2().x(), sys.dimensionLine.p2().y());
            QPen pen(currentDimColor);
            pen.setWidth(4);  // Slightly thicker for easier clicking
            pen.setCosmetic(true);
            line->setPen(pen);
            line->setZValue(75);
            line->setToolTip(tooltip);
            line->setData(0, sys.vectorDimId);  // Store vectorDimId in item data
            m_scene->addItem(line);
            m_vectorDimOverlayItems.append(line);
            m_vectorDimItemToId[line] = sys.vectorDimId;  // Track for click detection
        }
        
        // Draw extension lines
        if (!sys.extensionLine1.isNull()) {
            QGraphicsLineItem* line = new QGraphicsLineItem(
                sys.extensionLine1.p1().x(), sys.extensionLine1.p1().y(),
                sys.extensionLine1.p2().x(), sys.extensionLine1.p2().y());
            QPen pen(extLineColor);
            pen.setWidth(2);
            pen.setCosmetic(true);
            pen.setStyle(Qt::DashLine);
            line->setPen(pen);
            line->setZValue(74);
            line->setToolTip(tooltip);
            line->setData(0, sys.vectorDimId);
            m_scene->addItem(line);
            m_vectorDimOverlayItems.append(line);
            m_vectorDimItemToId[line] = sys.vectorDimId;
        }
        if (!sys.extensionLine2.isNull()) {
            QGraphicsLineItem* line = new QGraphicsLineItem(
                sys.extensionLine2.p1().x(), sys.extensionLine2.p1().y(),
                sys.extensionLine2.p2().x(), sys.extensionLine2.p2().y());
            QPen pen(extLineColor);
            pen.setWidth(2);
            pen.setCosmetic(true);
            pen.setStyle(Qt::DashLine);
            line->setPen(pen);
            line->setZValue(74);
            line->setToolTip(tooltip);
            line->setData(0, sys.vectorDimId);
            m_scene->addItem(line);
            m_vectorDimOverlayItems.append(line);
            m_vectorDimItemToId[line] = sys.vectorDimId;
        }
        
        // Draw arrowheads
        for (const QLineF& arrow : sys.arrowheads) {
            QGraphicsLineItem* line = new QGraphicsLineItem(
                arrow.p1().x(), arrow.p1().y(),
                arrow.p2().x(), arrow.p2().y());
            QPen pen(arrowColor);
            pen.setWidth(2);
            pen.setCosmetic(true);
            line->setPen(pen);
            line->setZValue(76);
            line->setToolTip(tooltip);
            line->setData(0, sys.vectorDimId);
            m_scene->addItem(line);
            m_vectorDimOverlayItems.append(line);
            m_vectorDimItemToId[line] = sys.vectorDimId;
        }
        
        // Draw span label at center of dimension line
        QPointF labelPos = sys.dimensionLine.center();
        QString labelText;
        if (sys.spanInches > 0) {
            labelText = QString("%1\"").arg(QString::number(sys.spanInches, 'f', 2));
        } else {
            labelText = QString("%1 px").arg(QString::number(sys.spanPixels, 'f', 0));
        }
        labelText += QString("\n[%1, %2%% conf]")
            .arg(inferredDimTypeToString(sys.type))
            .arg(QString::number(sys.confidence * 100, 'f', 0));
        
        QGraphicsSimpleTextItem* label = m_scene->addSimpleText(labelText, labelFont);
        label->setBrush(QColor(255, 255, 255));
        label->setPos(labelPos.x() + 5, labelPos.y() - 20);
        label->setZValue(77);
        m_vectorDimOverlayItems.append(label);
        
        // Draw background rectangle for label
        QRectF labelRect = label->boundingRect();
        labelRect.translate(label->pos());
        labelRect.adjust(-3, -2, 3, 2);
        QGraphicsRectItem* labelBg = m_scene->addRect(labelRect);
        labelBg->setBrush(QColor(0, 0, 0, 180));
        labelBg->setPen(Qt::NoPen);
        labelBg->setZValue(76);
        m_vectorDimOverlayItems.append(labelBg);
        
        // Move label to top of background
        label->setZValue(77);
    }
    
    m_isModifyingScene = false;
    
    qDebug() << "[VECTOR DIM OVERLAY] Drew" << m_vectorDimensionSystems.size() 
             << "dimension systems with" << m_vectorDimOverlayItems.size() << "items";
}

void BlueprintView::setRailRuns(const QVector<RailRun>& runs)
{
    m_railRuns = runs;
    if (m_showRailRuns) {
        updateRailRunOverlay();
    }
}

void BlueprintView::setShowRailRuns(bool show)
{
    m_showRailRuns = show;
    updateRailRunOverlay();
}

void BlueprintView::setOrientationROI(const QRectF& roiRect, const PageOrientationResult& orient)
{
    if (!isSceneSafe()) return;
    
    // Clear existing overlay
    clearOrientationROI();
    
    if (roiRect.isEmpty()) return;
    
    m_isModifyingScene = true;
    
    // Draw ROI rectangle
    m_orientationROIRect = new QGraphicsRectItem(roiRect);
    m_orientationROIRect->setPen(QPen(QColor(255, 0, 255), 2, Qt::DashLine));  // Magenta dashed
    m_orientationROIRect->setBrush(QBrush(QColor(255, 0, 255, 30)));  // Semi-transparent fill
    m_orientationROIRect->setZValue(1000);  // Above most items
    m_scene->addItem(m_orientationROIRect);
    
    // Add text label with orientation info
    QString labelText = QString("ROI: %1° detected, %2° final\nMethod: %3\nConfidence: %4")
        .arg(orient.detectedRotation)
        .arg(orient.finalRotation)
        .arg(orient.method)
        .arg(orient.confidence, 0, 'f', 2);
    
    if (orient.roiTextConfidence > 0) {
        labelText += QString("\nText: %1° (conf: %2)")
            .arg(orient.roiTextRotation)
            .arg(orient.roiTextConfidence, 0, 'f', 2);
    }
    
    if (orient.roiImageConfidence > 0) {
        labelText += QString("\nImage: %1° (conf: %2)")
            .arg(orient.roiImageRotation)
            .arg(orient.roiImageConfidence, 0, 'f', 2);
    }
    
    m_orientationROIText = new QGraphicsSimpleTextItem(labelText);
    m_orientationROIText->setPos(roiRect.topLeft() + QPointF(5, 5));
    m_orientationROIText->setBrush(QBrush(QColor(255, 0, 255)));  // Magenta text
    m_orientationROIText->setPen(QPen(QColor(255, 255, 255), 1));  // White outline
    m_orientationROIText->setZValue(1001);  // Above ROI rect
    m_scene->addItem(m_orientationROIText);
    
    m_isModifyingScene = false;
}

void BlueprintView::clearOrientationROI()
{
    if (!isSceneSafe()) return;
    
    m_isModifyingScene = true;
    
    if (m_orientationROIRect) {
        safeRemoveItem(m_orientationROIRect);
        delete m_orientationROIRect;
        m_orientationROIRect = nullptr;
    }
    
    if (m_orientationROIText) {
        safeRemoveItem(m_orientationROIText);
        delete m_orientationROIText;
        m_orientationROIText = nullptr;
    }
    
    m_isModifyingScene = false;
}

void BlueprintView::updateRailRunOverlay()
{
    if (!isSceneSafe()) return;
    
    // Clear existing overlay
    m_isModifyingScene = true;
    for (QGraphicsItem* item : m_railRunOverlayItems) {
        if (item) {
            safeRemoveItem(item);
            delete item;
        }
    }
    m_railRunOverlayItems.clear();
    m_isModifyingScene = false;
    
    if (!m_showRailRuns || m_railRuns.isEmpty()) {
        return;
    }
    
    m_isModifyingScene = true;
    
    // Color palette for different runs
    QVector<QColor> runColors = {
        QColor(0, 200, 255, 220),    // Cyan
        QColor(255, 100, 255, 220),  // Magenta
        QColor(100, 255, 100, 220),  // Light green
        QColor(255, 200, 0, 220),    // Yellow-orange
        QColor(150, 100, 255, 220),  // Purple
        QColor(255, 150, 150, 220),  // Light red
    };
    
    QColor cornerColor(255, 255, 0, 255);  // Yellow for corners
    
    QFont labelFont("Consolas", 10);
    labelFont.setBold(true);
    
    int colorIndex = 0;
    
    for (const RailRun& run : m_railRuns) {
        QColor runColor = runColors[colorIndex % runColors.size()];
        colorIndex++;
        
        // Draw polyline segments
        for (int i = 0; i < run.points.size() - 1; ++i) {
            const RunPoint& p1 = run.points[i];
            const RunPoint& p2 = run.points[i + 1];
            
            QGraphicsLineItem* line = new QGraphicsLineItem(
                p1.position.x(), p1.position.y(),
                p2.position.x(), p2.position.y());
            
            QPen pen(runColor);
            pen.setWidth(4);
            pen.setCosmetic(true);
            line->setPen(pen);
            line->setZValue(80);
            line->setToolTip(QString("Run: %1\nLength: %2 ft\nCorners: %3\nReturns: %4")
                .arg(run.runId)
                .arg(QString::number(run.lengthFeet, 'f', 1))
                .arg(run.cornerCount)
                .arg(run.returnCount));
            
            m_scene->addItem(line);
            m_railRunOverlayItems.append(line);
        }
        
        // Draw corners
        for (const RunCorner& corner : run.corners) {
            // Draw corner indicator (small circle)
            QGraphicsEllipseItem* cornerMarker = m_scene->addEllipse(
                corner.position.x() - 6, corner.position.y() - 6, 12, 12);
            cornerMarker->setBrush(cornerColor);
            cornerMarker->setPen(QPen(Qt::black, 2));
            cornerMarker->setZValue(82);
            cornerMarker->setToolTip(QString("Corner: %1°").arg(QString::number(corner.turnAngle, 'f', 1)));
            m_railRunOverlayItems.append(cornerMarker);
        }
        
        // Draw run label at the center of the run
        if (!run.points.isEmpty()) {
            int midIndex = run.points.size() / 2;
            QPointF labelPos = run.points[midIndex].position;
            
            QString labelText = QString("%1\n%2 ft")
                .arg(run.runId)
                .arg(QString::number(run.lengthFeet, 'f', 1));
            
            if (run.cornerCount > 0 || run.returnCount > 0) {
                labelText += QString("\n%1C/%2R")
                    .arg(run.cornerCount).arg(run.returnCount);
            }
            
            QGraphicsSimpleTextItem* label = m_scene->addSimpleText(labelText, labelFont);
            label->setBrush(QColor(255, 255, 255));
            label->setPos(labelPos.x() + 8, labelPos.y() - 25);
            label->setZValue(84);
            m_railRunOverlayItems.append(label);
            
            // Background for label
            QRectF labelRect = label->boundingRect();
            labelRect.translate(label->pos());
            labelRect.adjust(-4, -2, 4, 2);
            QGraphicsRectItem* labelBg = m_scene->addRect(labelRect);
            labelBg->setBrush(QColor(0, 0, 0, 200));
            labelBg->setPen(Qt::NoPen);
            labelBg->setZValue(83);
            m_railRunOverlayItems.append(labelBg);
        }
        
        // Draw start/end markers
        if (run.points.size() >= 2) {
            // Start marker (triangle pointing in direction of run)
            QPointF startPos = run.points.first().position;
            QGraphicsEllipseItem* startMarker = m_scene->addEllipse(
                startPos.x() - 5, startPos.y() - 5, 10, 10);
            startMarker->setBrush(QColor(0, 255, 0, 200));  // Green for start
            startMarker->setPen(QPen(Qt::black, 1));
            startMarker->setZValue(81);
            startMarker->setToolTip("Run start");
            m_railRunOverlayItems.append(startMarker);
            
            // End marker
            QPointF endPos = run.points.last().position;
            QGraphicsRectItem* endMarker = m_scene->addRect(
                endPos.x() - 5, endPos.y() - 5, 10, 10);
            endMarker->setBrush(QColor(255, 0, 0, 200));  // Red for end
            endMarker->setPen(QPen(Qt::black, 1));
            endMarker->setZValue(81);
            endMarker->setToolTip("Run end");
            m_railRunOverlayItems.append(endMarker);
        }
    }
    
    m_isModifyingScene = false;
    
    qDebug() << "[RAIL RUN OVERLAY] Drew" << m_railRuns.size() 
             << "runs with" << m_railRunOverlayItems.size() << "items";
}

QColor BlueprintView::getLineTypeColor(LineType type) const
{
    switch (type) {
        case LineType::OBJECT:
            return QColor(0, 200, 0, 180);       // Green - object geometry
        case LineType::DIMENSION_LINE:
            return QColor(255, 100, 0, 180);     // Orange - dimension line
        case LineType::EXTENSION_LINE:
            return QColor(255, 165, 0, 180);     // Light orange - extension line
        case LineType::BORDER:
            return QColor(128, 128, 128, 180);   // Gray - border
        case LineType::HATCH:
            return QColor(139, 69, 19, 180);     // Brown - hatch pattern
        case LineType::LEADER:
            return QColor(138, 43, 226, 180);    // Purple - leader
        default:
            return QColor(100, 100, 100, 150);   // Dark gray - unknown
    }
}

void BlueprintView::updatePathOverlay()
{
    if (!isSceneSafe()) return;
    
    clearPathOverlay();
    
    if (!m_showPathOverlay || m_pathPrimitives.isEmpty()) {
        return;
    }
    
    m_isModifyingScene = true;
    
    for (const PathPrimitive& path : m_pathPrimitives) {
        // Create line item
        QGraphicsLineItem* lineItem = new QGraphicsLineItem(
            path.start.x(), path.start.y(),
            path.end.x(), path.end.y());
        
        QColor color = getLineTypeColor(path.lineType);
        QPen pen(color);
        pen.setWidth(3);
        pen.setCosmetic(true);  // Width doesn't scale with zoom
        lineItem->setPen(pen);
        lineItem->setZValue(50);  // Above image, below measurements
        
        // Add tooltip with line type info
        QString tooltip = QString("%1 (%.0f%% conf)\nLength: %.1f px")
            .arg(lineTypeToString(path.lineType))
            .arg(path.lineConfidence * 100)
            .arg(path.length);
        lineItem->setToolTip(tooltip);
        
        m_scene->addItem(lineItem);
        m_pathOverlayItems.append(lineItem);
    }
    
    m_isModifyingScene = false;
    
    qDebug() << "[PATH OVERLAY] Drew" << m_pathOverlayItems.size() << "paths";
}

void BlueprintView::updateDebugTokenOverlay()
{
    if (!isSceneSafe()) return;
    
    clearDebugOverlay();
    
    // If no overlay enabled, we're done
    if (!m_showTextTokens && !m_showDimensionTokens && !m_showDimensionLinks) {
        return;
    }
    
    m_isModifyingScene = true;
    
    // Diagnostic: Log scene and image dimensions for coordinate debugging
    QRectF sceneRect = m_scene->sceneRect();
    QSize imageSize;
    if (m_imageItem && !m_imageItem->pixmap().isNull()) {
        imageSize = m_imageItem->pixmap().size();
    }
    qDebug() << "[DEBUG OVERLAY] Scene rect:" << sceneRect
             << "Image size:" << imageSize
             << "Tokens:" << m_debugTokens.size();
    
    QFont labelFont("Consolas", 7);
    QFont dimFont("Consolas", 9, QFont::Bold);
    
    for (const TokenInfo& token : m_debugTokens) {
        // Skip based on filter mode
        if (m_showDimensionTokens && !token.isDimension) {
            continue;
        }
        if (!m_showTextTokens && !m_showDimensionTokens) {
            continue;
        }
        
        const QRectF& bbox = token.bbox;
        if (!bbox.isValid() || bbox.isEmpty()) {
            continue;
        }
        
        // Determine color based on angle and selection
        QColor color = getAngleBucketColor(token.angle);
        bool isSelected = (token.tokenId == m_selectedDebugTokenId);
        
        if (isSelected) {
            color = QColor(255, 255, 0);  // Yellow for selected
        }
        
        // Dim color if rejected by quality gate
        if (!token.rejectionReason.isEmpty()) {
            color = color.darker(150);
        }
        
        // Draw bounding box
        QPen pen(color, isSelected ? 3.0 : 1.5);
        QBrush brush(color.lighter(180));
        brush.setColor(QColor(color.red(), color.green(), color.blue(), 40));
        
        QGraphicsRectItem* rectItem = m_scene->addRect(bbox, pen, brush);
        rectItem->setZValue(85);
        rectItem->setData(0, token.tokenId);  // Store token ID for click detection
        m_debugOverlayItems.append(rectItem);
        
        // Add label for dimension tokens
        if (token.isDimension) {
            QString labelText = QString("%1\"").arg(QString::number(token.parsedInches, 'f', 1));
            
            // Add rejection indicator
            if (!token.rejectionReason.isEmpty()) {
                labelText = "✗ " + labelText;
            }
            
            QGraphicsSimpleTextItem* label = m_scene->addSimpleText(labelText, dimFont);
            label->setBrush(color.darker(120));
            label->setPos(bbox.left(), bbox.top() - 14);
            label->setZValue(86);
            m_debugOverlayItems.append(label);
        }
        
        // Add angle indicator for rotated text
        if (std::abs(token.angle) > 0.1) {
            double degrees = token.angle * 180.0 / M_PI;
            QString angleLabel = QString("%1°").arg(QString::number(degrees, 'f', 0));
            
            QGraphicsSimpleTextItem* angleText = m_scene->addSimpleText(angleLabel, labelFont);
            angleText->setBrush(color);
            angleText->setPos(bbox.right() + 2, bbox.top());
            angleText->setZValue(86);
            m_debugOverlayItems.append(angleText);
        }
        
        // Add split boundary marker if token was created by a split
        if (m_showSplitBoundaries && !token.splitReason.isEmpty()) {
            // Draw a small colored tick mark at the left edge of the token
            QColor splitColor;
            if (token.splitReason.contains("angle", Qt::CaseInsensitive)) {
                splitColor = QColor(255, 0, 255);  // Magenta for angle splits
            } else if (token.splitReason.contains("gap", Qt::CaseInsensitive)) {
                splitColor = QColor(0, 255, 255);  // Cyan for gap splits
            } else if (token.splitReason.contains("jitter", Qt::CaseInsensitive)) {
                splitColor = QColor(255, 128, 0);  // Orange for jitter splits
            } else if (token.splitReason.contains("area", Qt::CaseInsensitive)) {
                splitColor = QColor(255, 0, 0);    // Red for area expansion splits
            } else {
                splitColor = QColor(128, 128, 128);  // Gray for unknown
            }
            
            // Draw a small vertical tick mark at the left edge
            QPen splitPen(splitColor, 3.0);
            double tickHeight = bbox.height() * 0.6;
            double tickY = bbox.center().y() - tickHeight / 2;
            
            QGraphicsLineItem* tick = m_scene->addLine(
                bbox.left(), tickY,
                bbox.left(), tickY + tickHeight,
                splitPen);
            tick->setZValue(87);
            m_debugOverlayItems.append(tick);
            
            // Add a small circle dot at the split point
            QPen dotPen(splitColor, 1.0);
            QBrush dotBrush(splitColor);
            double dotRadius = 3.0;
            QGraphicsEllipseItem* dot = m_scene->addEllipse(
                bbox.left() - dotRadius, bbox.center().y() - dotRadius,
                dotRadius * 2, dotRadius * 2,
                dotPen, dotBrush);
            dot->setZValue(87);
            m_debugOverlayItems.append(dot);
        }
    }
    
    // Draw dimension link line if a dimension is selected and has candidates
    if (m_showDimensionLinks && m_selectedDebugTokenId >= 0 && !m_dimensionLinkCandidates.isEmpty()) {
        // Find the selected token
        for (const TokenInfo& token : m_debugTokens) {
            if (token.tokenId == m_selectedDebugTokenId && token.isDimension) {
                QPointF dimCenter = token.bbox.center();
                
                // Draw line to best candidate
                const CandidateInfo& bestCand = m_dimensionLinkCandidates.first();
                QPointF candCenter = bestCand.bbox.center();
                
                QPen linkPen(QColor(255, 100, 100), 2, Qt::DashLine);
                m_dimensionLinkLine = m_scene->addLine(
                    dimCenter.x(), dimCenter.y(),
                    candCenter.x(), candCenter.y(),
                    linkPen);
                m_dimensionLinkLine->setZValue(88);
                
                // Draw circles at candidates
                for (int i = 0; i < qMin(5, m_dimensionLinkCandidates.size()); ++i) {
                    const CandidateInfo& cand = m_dimensionLinkCandidates[i];
                    QColor candColor = (i == 0) ? QColor(0, 200, 0) : QColor(200, 200, 0);
                    
                    QGraphicsEllipseItem* candDot = m_scene->addEllipse(
                        cand.bbox.center().x() - 5, cand.bbox.center().y() - 5, 10, 10,
                        QPen(candColor, 2), QBrush(candColor.lighter(150)));
                    candDot->setZValue(89);
                    candDot->setToolTip(QString("Candidate %1: %2 (score: %3)")
                                        .arg(i + 1).arg(cand.text).arg(cand.score, 0, 'f', 3));
                    m_debugOverlayItems.append(candDot);
                }
                
                break;
            }
        }
    }
    
    m_isModifyingScene = false;
    
    int tokenCount = 0;
    int dimCount = 0;
    for (const TokenInfo& t : m_debugTokens) {
        tokenCount++;
        if (t.isDimension) dimCount++;
    }
    qDebug() << "[DEBUG OVERLAY] Showing" << m_debugOverlayItems.size() << "items"
             << "(" << tokenCount << "tokens," << dimCount << "dimensions)";
}

void BlueprintView::wheelEvent(QWheelEvent* event)
{
    // Zoom in/out with mouse wheel
    const double zoomFactor = 1.15;

    if (event->angleDelta().y() > 0) {
        scale(zoomFactor, zoomFactor);
    } else {
        scale(1.0 / zoomFactor, 1.0 / zoomFactor);
    }

    emit zoomChanged(transform().m11());
    event->accept();
}

void BlueprintView::mousePressEvent(QMouseEvent* event)
{
    CrashHandler::setLastAction(QString("BlueprintView::mousePressEvent tool=%1 button=%2")
                                .arg(static_cast<int>(m_currentTool))
                                .arg(static_cast<int>(event ? event->button() : Qt::NoButton)));

    // Ultra-defensive safety checks
    if (!event) {
        return;
    }
    
    if (!m_scene) {
        qWarning() << "[CRASH-GUARD] No scene in mousePressEvent";
        return;
    }
    
    if (!isSceneSafe()) {
        qDebug() << "[SAFETY] mousePressEvent blocked - scene not ready";
        QGraphicsView::mousePressEvent(event);
        return;
    }
    
    // Wrap entire operation in try-catch
    try {
    
    if (event->button() == Qt::MiddleButton || 
        (event->button() == Qt::LeftButton && m_currentTool == Tool::None)) {
        
        // In pan/none mode, check if user clicked on a measurement line
        if (event->button() == Qt::LeftButton && m_currentTool == Tool::None) {
            QPointF scenePos = mapToScene(event->pos());

            // Count markers first: a device-pixel distance test against the
            // stored marker point. Reliable at any zoom (constant-size dots
            // can't be hit-tested by a fixed scene rect). Counts sit on top.
            {
                const double scale = transform().m11();
                const double sceneTol = (scale > 1e-6) ? (10.0 / scale) : 10.0;
                int hitId = -1;
                double bestD = sceneTol;
                for (auto it = m_countPoints.cbegin(); it != m_countPoints.cend(); ++it) {
                    const double d = MathUtils::distance(scenePos, it.value());
                    if (d <= bestD) { bestD = d; hitId = it.key(); }
                }
                if (hitId >= 0) {
                    const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
                    emit measurementClicked(hitId, ctrl);
                    event->accept();
                    return;
                }
            }

            // Use a larger hit area (15 pixels) for easier clicking
            const double hitTolerance = 15.0;
            QRectF hitRect(scenePos.x() - hitTolerance, scenePos.y() - hitTolerance,
                          hitTolerance * 2, hitTolerance * 2);
            
            QList<QGraphicsItem*> itemsAtPos = m_scene->items(hitRect, Qt::IntersectsItemShape, 
                                                              Qt::DescendingOrder, transform());
            
            // Check if any item belongs to a measurement
            for (QGraphicsItem* item : itemsAtPos) {
                // Skip the background image and highlight items
                if (item == m_imageItem) continue;
                if (m_textHighlightRects.contains(dynamic_cast<QGraphicsRectItem*>(item))) continue;
                
                // Check if this is a debug token overlay item
                if (m_debugOverlayItems.contains(item)) {
                    // Get token ID from item data
                    bool ok = false;
                    int tokenId = item->data(0).toInt(&ok);
                    if (ok && tokenId >= 0) {
                        emit debugTokenClicked(tokenId);
                        event->accept();
                        return;
                    }
                }
                
                // Check if this is a vector dimension overlay item
                if (m_vectorDimItemToId.contains(item)) {
                    QString vectorDimId = m_vectorDimItemToId[item];
                    if (!vectorDimId.isEmpty()) {
                        emit vectorDimensionClicked(vectorDimId);
                        event->accept();
                        return;
                    }
                }
                
                // Check which measurement this item belongs to
                for (auto it = m_measurementGraphics.begin(); it != m_measurementGraphics.end(); ++it) {
                    if (it.value().contains(item)) {
                        // Found a measurement - emit signal and don't start panning.
                        // Ctrl held -> add/toggle into the multi-selection.
                        const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
                        emit measurementClicked(it.key(), ctrl);
                        event->accept();
                        return;
                    }
                }
            }
        }
        
        // Start panning
        m_isPanning = true;
        m_lastPanPoint = event->pos();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_currentTool != Tool::None) {
        QPointF scenePos = mapToScene(event->pos());
        
        // Text tool: start drawing text box
        if (m_currentTool == Tool::Text) {
            // Don't create a new text box if we're currently editing one
            // (User might be clicking on style bar which triggers this)
            if (m_activeTextItem && m_activeTextItem->isEditing()) {
                // Let the event propagate - might be clicking on existing text
                QGraphicsView::mousePressEvent(event);
                return;
            }
            
            m_isDrawingTextBox = true;
            m_textBoxStartPoint = scenePos;
            
            // Create rubber band rectangle
            if (m_textBoxRubberBand) {
                safeRemoveItem(m_textBoxRubberBand);
                delete m_textBoxRubberBand;
            }
            m_textBoxRubberBand = m_scene->addRect(
                scenePos.x(), scenePos.y(), 0, 0,
                QPen(QColor(0, 120, 215), 2, Qt::DashLine),
                QBrush(QColor(0, 120, 215, 30))
            );
            m_textBoxRubberBand->setZValue(1000);
            event->accept();
            return;
        }
        
        // Count tool: each left-click drops one tally marker at the RAW click
        // point (no snap, no temp-point chain). The tool stays armed for rapid
        // placement; placement goes through this non-pan branch so it can never
        // start a pan.
        if (m_currentTool == Tool::Count) {
            finishCountMeasurement(scenePos);
            event->accept();
            return;
        }

        // Perform snap calculation at click time (important for first click).
        // Honor Shift as the "don't snap" override.
        QPointF clickPos = scenePos;
        SnapResult snapAtClick = computeSnap(scenePos, event->modifiers());
        if (snapAtClick.snapped) {
            clickPos = snapAtClick.point;
            m_currentSnap = snapAtClick;
            updateSnapIndicator(snapAtClick);
        }
        
        // Add point to temporary points
        m_tempPoints.append(clickPos);

        // Create visual point marker
        if (m_tempPoints.size() == 1 && m_scene) {
            // First point - create start marker
            const double pointRadius = 4.0;
            m_tempStartPoint = m_scene->addEllipse(
                clickPos.x() - pointRadius, clickPos.y() - pointRadius,
                pointRadius * 2, pointRadius * 2,
                QPen(TEMP_COLOR, 2),
                QBrush(POINT_COLOR)
            );
            if (m_tempStartPoint) {
                m_tempStartPoint->setZValue(100);
            }
        }

        // For line tool, check if we have 2 points
        if (m_currentTool == Tool::Line && m_tempPoints.size() == 2) {
            finishLineMeasurement();
        }
        // Rectangle: third click defines leg B and closes the rotated box.
        else if (m_currentTool == Tool::Rectangle && m_tempPoints.size() == 3) {
            finishRectangleMeasurement();
        }
        // For calibration, check if we have 2 points
        else if (m_currentTool == Tool::Calibrate && m_tempPoints.size() == 2) {
            finishCalibration();
        }
        // For polyline / area / rectangle leg A, add a permanent line segment
        // between the previous and current click. For Polyline/Area this
        // accumulates the open/closed chain; for Rectangle it shows leg A
        // (after click 2) — leg B and the closing edges are drawn at finish.
        else if ((m_currentTool == Tool::Polyline || m_currentTool == Tool::Area
                  || m_currentTool == Tool::Deduct
                  || (m_currentTool == Tool::Rectangle && m_tempPoints.size() == 2))
                 && m_tempPoints.size() >= 2 && m_scene) {
            // Deduct draws in red so a cutout never looks like gross area mid-draw.
            const QColor segColor = (m_currentTool == Tool::Deduct)
                ? QColor(200, 0, 0) : TEMP_COLOR;
            QPointF p1 = m_tempPoints[m_tempPoints.size() - 2];
            QPointF p2 = m_tempPoints[m_tempPoints.size() - 1];
            QGraphicsLineItem* line = m_scene->addLine(
                p1.x(), p1.y(), p2.x(), p2.y(),
                QPen(segColor, 2)
            );
            if (line) {
                line->setZValue(99);
                m_tempLines.append(line);
            }

            // Area / Deduct: dashed "closing preview" back to the first click so
            // the user sees the polygon shape before double-clicking to close.
            if ((m_currentTool == Tool::Area || m_currentTool == Tool::Deduct)
                && m_tempPoints.size() >= 3) {
                QPointF first = m_tempPoints.first();
                QPointF last  = m_tempPoints.last();
                if (m_tempClosingPreview) {
                    safeRemoveItem(m_tempClosingPreview);
                    delete m_tempClosingPreview;
                    m_tempClosingPreview = nullptr;
                }
                m_tempClosingPreview = m_scene->addLine(
                    last.x(), last.y(), first.x(), first.y(),
                    QPen(segColor, 2, Qt::DashLine));
                if (m_tempClosingPreview) {
                    m_tempClosingPreview->setZValue(98);
                }
            }
        }

        event->accept();
        return;
    }

    QGraphicsView::mousePressEvent(event);
    
    } catch (const std::exception& e) {
        qWarning() << "[CRASH-GUARD] Exception in mousePressEvent:" << e.what();
        CrashHandler::setLastAction(QString("mousePressEvent EXCEPTION: %1").arg(e.what()));
    } catch (...) {
        qWarning() << "[CRASH-GUARD] Unknown exception in mousePressEvent";
        CrashHandler::setLastAction("mousePressEvent UNKNOWN EXCEPTION");
    }
}

int BlueprintView::measurementIdAtScenePos(const QPointF& scenePos) const
{
    if (!m_scene) return -1;

    // Count markers first: device-pixel distance against the stored marker point
    // (constant-size dots can't be rect-hit-tested at arbitrary zoom). Counts sit
    // on top. Mirrors the left-click hit-test in mousePressEvent.
    {
        const double scale = transform().m11();
        const double sceneTol = (scale > 1e-6) ? (10.0 / scale) : 10.0;
        int hitId = -1;
        double bestD = sceneTol;
        for (auto it = m_countPoints.cbegin(); it != m_countPoints.cend(); ++it) {
            const double d = MathUtils::distance(scenePos, it.value());
            if (d <= bestD) { bestD = d; hitId = it.key(); }
        }
        if (hitId >= 0) return hitId;
    }

    // Lines / polylines / areas: a 15px-tolerance rect intersected against the
    // measurement graphics, skipping the background image and text highlights.
    const double hitTolerance = 15.0;
    const QRectF hitRect(scenePos.x() - hitTolerance, scenePos.y() - hitTolerance,
                         hitTolerance * 2, hitTolerance * 2);
    const QList<QGraphicsItem*> itemsAtPos =
        m_scene->items(hitRect, Qt::IntersectsItemShape, Qt::DescendingOrder, transform());
    for (QGraphicsItem* item : itemsAtPos) {
        if (item == m_imageItem) continue;
        if (m_textHighlightRects.contains(dynamic_cast<QGraphicsRectItem*>(item))) continue;
        for (auto it = m_measurementGraphics.cbegin(); it != m_measurementGraphics.cend(); ++it) {
            if (it.value().contains(item)) return it.key();
        }
    }
    return -1;
}

void BlueprintView::contextMenuEvent(QContextMenuEvent* event)
{
    if (!event) return;
    if (!m_scene || !isSceneSafe()) { QGraphicsView::contextMenuEvent(event); return; }

    const QPointF scenePos = mapToScene(event->pos());
    const int hitId = measurementIdAtScenePos(scenePos);
    if (hitId >= 0) {
        emit measurementContextMenuRequested(hitId, event->globalPos());
        event->accept();
        return;
    }

    // Empty paper: offer the tool menu in ANY tool mode so the user can switch
    // tools (or return to Pan/Select) without hovering a part first. While a
    // shape is half-drawn (vertices buffered) leave the event alone so the menu
    // doesn't cover the in-progress draw — Esc still cancels it.
    if (m_tempPoints.isEmpty()) {
        emit canvasContextMenuRequested(scenePos, event->globalPos());
        event->accept();
        return;
    }

    QGraphicsView::contextMenuEvent(event);
}

void BlueprintView::mouseMoveEvent(QMouseEvent* event)
{
    // Lightweight breadcrumb (don't spam file logging; just keep last action in memory)
    if (m_currentTool != Tool::None && !m_tempPoints.isEmpty()) {
        CrashHandler::setLastAction("BlueprintView::mouseMoveEvent drawing");
    }

    // Allow panning even when scene is not fully ready
    if (m_isPanning) {
        // Pan the view
        QPoint delta = event->pos() - m_lastPanPoint;
        m_lastPanPoint = event->pos();
        
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        
        event->accept();
        return;
    }

    // Text tool: update rubber band rectangle during drag
    if (m_isDrawingTextBox && m_textBoxRubberBand && m_currentTool == Tool::Text) {
        QPointF scenePos = mapToScene(event->pos());
        QRectF rect = QRectF(m_textBoxStartPoint, scenePos).normalized();
        m_textBoxRubberBand->setRect(rect);
        event->accept();
        return;
    }

    // Snap-on-hover: fires whenever any measure-class tool is active, even
    // BEFORE the first click. Without this, the user has no way to know
    // they're hovering over a snap target until after they've already
    // committed a point — the cursor-color and indicator are useless as
    // pre-click feedback.
    const bool measureToolActive =
        (m_currentTool == Tool::Calibrate ||
         m_currentTool == Tool::Line      ||
         m_currentTool == Tool::Polyline  ||
         m_currentTool == Tool::Area);

    if (measureToolActive && isSceneSafe()) {
        QPointF scenePos = mapToScene(event->pos());
        QPointF drawPos = scenePos;

        m_currentSnap = computeSnap(scenePos, event->modifiers());

        if (m_currentSnap.snapped) {
            drawPos = m_currentSnap.point;
            updateSnapIndicator(m_currentSnap);

            // Dimension-text suggestions only when snapping to a segment line.
            if ((m_currentSnap.type == SnapType::OnSegment ||
                 m_currentSnap.type == SnapType::Midpoint  ||
                 m_currentSnap.type == SnapType::Perpendicular) &&
                !m_ocrTextBoxes.isEmpty()) {

                QVector<DimensionSuggestion> suggestions =
                    m_dimensionSuggester.suggestForSegment(
                        m_currentSnap.segmentA,
                        m_currentSnap.segmentB,
                        m_ocrTextBoxes);

                if (!suggestions.isEmpty()) {
                    DimensionSuggestion best = suggestions.first();
                    if (qAbs(best.lengthInches - m_lastSuggestion.lengthInches) > 0.01 ||
                        best.sourceText != m_lastSuggestion.sourceText) {
                        m_lastSuggestion = best;
                        emit dimensionSuggested(best);
                    }
                }
            }
        } else {
            hideSnapIndicator();
        }

        // Rubber-band drawing + live length only after first click.
        if (!m_tempPoints.isEmpty()) {
            updateTempDrawing(drawPos);

            double lengthPixels = calculateCurrentLength();
            if (m_tempPoints.size() >= 1) {
                lengthPixels += MathUtils::distance(m_tempPoints.last(), drawPos);
            }
            double ppi = m_calibration.pixelsPerInch();
            if (ppi > 0.0) {
                double lengthInches = lengthPixels / ppi;
                emit liveMeasurementChanged(lengthInches);
            }
        }
    } else {
        // In Pan/Text mode — no snap feedback.
        hideSnapIndicator();
    }

    QGraphicsView::mouseMoveEvent(event);
}

void BlueprintView::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_isPanning && (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton)) {
        m_isPanning = false;
        setCursor(m_currentTool == Tool::None ? Qt::OpenHandCursor : Qt::CrossCursor);
        event->accept();
        return;
    }

    // Text tool: finish drawing text box
    if (m_isDrawingTextBox && event->button() == Qt::LeftButton && m_currentTool == Tool::Text) {
        m_isDrawingTextBox = false;
        
        QPointF scenePos = mapToScene(event->pos());
        QRectF rect = QRectF(m_textBoxStartPoint, scenePos).normalized();
        
        // Remove rubber band
        if (m_textBoxRubberBand) {
            safeRemoveItem(m_textBoxRubberBand);
            delete m_textBoxRubberBand;
            m_textBoxRubberBand = nullptr;
        }
        
        // Create text annotation if box is big enough (at least 20x20)
        if (rect.width() >= 20 && rect.height() >= 20) {
            createTextAnnotationInRect(rect);
        } else {
            // Too small - treat as click, create at point
            createTextAnnotationAt(m_textBoxStartPoint);
        }
        
        event->accept();
        return;
    }

    QGraphicsView::mouseReleaseEvent(event);
}

void BlueprintView::mouseDoubleClickEvent(QMouseEvent* event)
{
    // Safety check - ensure scene is ready
    if (!isSceneSafe()) {
        QGraphicsView::mouseDoubleClickEvent(event);
        return;
    }
    
    if (event->button() == Qt::LeftButton && m_currentTool == Tool::Polyline) {
        // Finish polyline on double-click (need at least 2 points)
        if (m_tempPoints.size() >= 2) {
            finishPolylineMeasurement();
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton
        && (m_currentTool == Tool::Area || m_currentTool == Tool::Deduct)) {
        // Close the polygon on double-click (need at least 3 vertices).
        if (m_tempPoints.size() >= 3) {
            finishAreaMeasurement();
        }
        event->accept();
        return;
    }

    // Count: swallow the double-click so it can't trigger any base-class
    // selection. The first click already placed a marker; finishCountMeasurement
    // de-dupes any same-spot second press.
    if (m_currentTool == Tool::Count) {
        event->accept();
        return;
    }

    QGraphicsView::mouseDoubleClickEvent(event);
}

void BlueprintView::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        cancelCurrentTool();
        emit toolCancelled();
        event->accept();
        return;
    }

    QGraphicsView::keyPressEvent(event);
}

void BlueprintView::cancelCurrentTool()
{
    clearTempDrawing();
    m_tempPoints.clear();
    emit liveMeasurementChanged(0.0);
}

void BlueprintView::updateTempDrawing(const QPointF& currentPos)
{
    if (m_tempPoints.isEmpty() || !m_scene) {
        return;
    }

    // Rectangle tool, click 1 placed:
    //   Show a dashed rubber-band LINE from p1 to the cursor (leg A preview).
    //   We fall through to the standard rubber-band logic below for that case.
    //
    // Rectangle tool, click 2 placed (leg A locked):
    //   Show a dashed rotated rectangle: corner p1, corner p2, and the
    //   perpendicular extrusion is sized by the cursor's signed distance from
    //   the p1->p2 axis. The far edges p3/p4 update in real time.
    // Area tool: build a filled polygon from the clicked vertices plus the
    // cursor as a virtual final vertex. This is the shape the user gets if
    // they double-click NOW. Updated every mouse move.
    if ((m_currentTool == Tool::Area || m_currentTool == Tool::Deduct)
        && m_tempPoints.size() >= 2) {
        // Drop the leftover one-vertex rubber band so the filled preview
        // reads cleanly.
        if (m_rubberBand) {
            safeRemoveItem(m_rubberBand);
            delete m_rubberBand;
            m_rubberBand = nullptr;
        }
        QPolygonF poly;
        for (const QPointF& p : m_tempPoints) poly << p;
        poly << currentPos;
        const bool deduct = (m_currentTool == Tool::Deduct);
        const QPen prevPen(deduct ? QColor(200, 0, 0) : TEMP_COLOR, 2, Qt::DashLine);
        const QBrush prevBrush = deduct
            ? QBrush(QColor(200, 0, 0, 90), Qt::BDiagPattern)
            : QBrush(QColor(0, 150, 0, 110));
        if (!m_tempAreaPolyPreview) {
            m_tempAreaPolyPreview = m_scene->addPolygon(poly, prevPen, prevBrush);
            if (m_tempAreaPolyPreview) m_tempAreaPolyPreview->setZValue(98);
        } else {
            m_tempAreaPolyPreview->setPolygon(poly);
        }
        return;
    }

    if (m_currentTool == Tool::Rectangle && m_tempPoints.size() == 2) {
        // Leg A is now fixed. Clear the leftover rubber-band line from leg A
        // drawing — it would otherwise show as a stray dashed line on top of
        // the leg A permanent line, and confuse the rectangle preview.
        if (m_rubberBand) {
            safeRemoveItem(m_rubberBand);
            delete m_rubberBand;
            m_rubberBand = nullptr;
        }

        const QPointF p1 = m_tempPoints[0];
        const QPointF p2 = m_tempPoints[1];
        const QPointF dirA = p2 - p1;
        const double legA = std::hypot(dirA.x(), dirA.y());
        if (legA < 1e-6) return;  // degenerate
        const QPointF unitA(dirA.x() / legA, dirA.y() / legA);
        const QPointF perp(-unitA.y(), unitA.x());
        const QPointF d = currentPos - p2;
        const double legB = d.x() * perp.x() + d.y() * perp.y();
        const QPointF p3(p2.x() + perp.x() * legB, p2.y() + perp.y() * legB);
        const QPointF p4(p1.x() + perp.x() * legB, p1.y() + perp.y() * legB);

        QPolygonF poly;
        poly << p1 << p2 << p3 << p4;
        if (!m_tempRectPolyPreview) {
            // More opaque fill + thicker border so the preview reads well on a
            // dark blueprint.
            m_tempRectPolyPreview = m_scene->addPolygon(
                poly,
                QPen(TEMP_COLOR, 3, Qt::DashLine),
                QBrush(QColor(0, 150, 0, 110)));
            if (m_tempRectPolyPreview) m_tempRectPolyPreview->setZValue(99);
        } else {
            m_tempRectPolyPreview->setPolygon(poly);
        }

        // Emit live leg B length so the status bar can show it.
        const double ppi = m_calibration.pixelsPerInch();
        if (ppi > 0.0) {
            emit liveMeasurementChanged(std::abs(legB) / ppi);
        }
        return;
    }

    // Update or create rubber band line from last point to mouse
    QPointF lastPoint = m_tempPoints.last();
    
    if (!m_rubberBand) {
        m_rubberBand = m_scene->addLine(
            lastPoint.x(), lastPoint.y(),
            currentPos.x(), currentPos.y(),
            QPen(TEMP_COLOR, 2, Qt::DashLine)
        );
        if (m_rubberBand) {
            m_rubberBand->setZValue(100);
        }
    } else {
        m_rubberBand->setLine(lastPoint.x(), lastPoint.y(), currentPos.x(), currentPos.y());
    }
}

void BlueprintView::clearTempDrawing()
{
    // Remove rubber band
    if (m_rubberBand) {
        safeRemoveItem(m_rubberBand);
        delete m_rubberBand;
        m_rubberBand = nullptr;
    }

    // Remove Area closing-preview line
    if (m_tempClosingPreview) {
        safeRemoveItem(m_tempClosingPreview);
        delete m_tempClosingPreview;
        m_tempClosingPreview = nullptr;
    }

    // Remove Rectangle previews
    if (m_tempRectPreview) {
        safeRemoveItem(m_tempRectPreview);
        delete m_tempRectPreview;
        m_tempRectPreview = nullptr;
    }
    if (m_tempRectPolyPreview) {
        safeRemoveItem(m_tempRectPolyPreview);
        delete m_tempRectPolyPreview;
        m_tempRectPolyPreview = nullptr;
    }
    if (m_tempAreaPolyPreview) {
        safeRemoveItem(m_tempAreaPolyPreview);
        delete m_tempAreaPolyPreview;
        m_tempAreaPolyPreview = nullptr;
    }

    // Remove start point marker
    if (m_tempStartPoint) {
        safeRemoveItem(m_tempStartPoint);
        delete m_tempStartPoint;
        m_tempStartPoint = nullptr;
    }

    // Remove temp lines
    for (QGraphicsLineItem* line : m_tempLines) {
        if (line) {
            safeRemoveItem(line);
            delete line;
        }
    }
    m_tempLines.clear();
}

void BlueprintView::finishCalibration()
{
    CrashHandler::setLastAction("BlueprintView::finishCalibration");
    
    try {
        if (m_tempPoints.size() != 2) {
            return;
        }

        // Ask user for the real-world distance
        bool ok;
        double realDistance = QInputDialog::getDouble(
            this,
            "Calibration",
            "Enter the real-world distance between the two points (in inches):",
            12.0,   // Default value
            0.01,   // Min
            100000, // Max
            2,      // Decimals
            &ok
        );

        if (ok && realDistance > 0) {
            m_calibration.calibrate(m_tempPoints[0], m_tempPoints[1], realDistance);
            emit calibrationCompleted(m_calibration.pixelsPerInch());
        }

        // Clean up
        clearTempDrawing();
        m_tempPoints.clear();
        setTool(Tool::None);
    } catch (const std::exception& e) {
        qWarning() << "[CRASH-GUARD] Exception in finishCalibration:" << e.what();
        m_tempPoints.clear();
    } catch (...) {
        qWarning() << "[CRASH-GUARD] Unknown exception in finishCalibration";
        m_tempPoints.clear();
    }
}

void BlueprintView::finishLineMeasurement()
{
    CrashHandler::setLastAction("BlueprintView::finishLineMeasurement");
    
    try {
        if (m_tempPoints.size() != 2) {
            return;
        }

        // Safety check: prevent division by zero
        double ppi = m_calibration.pixelsPerInch();
        if (ppi <= 0.0) {
            qWarning() << "finishLineMeasurement: Invalid calibration (ppi <= 0)";
            clearTempDrawing();
            m_tempPoints.clear();
            emit toolCancelled();
            return;
        }

        double pixelLength = MathUtils::distance(m_tempPoints[0], m_tempPoints[1]);
        double inchLength = pixelLength / ppi;

        Measurement measurement(m_nextMeasurementId++, MeasurementType::Line, m_tempPoints, inchLength);
        
        // Clean up temp drawing (MainWindow will create permanent graphics)
        clearTempDrawing();
        m_tempPoints.clear();
        
        // Switch back to pan mode so user can select/delete the line
        setTool(Tool::None);

        emit measurementCompleted(measurement);
        emit liveMeasurementChanged(0.0);
    } catch (const std::exception& e) {
        qWarning() << "[CRASH-GUARD] Exception in finishLineMeasurement:" << e.what();
        m_tempPoints.clear();
    } catch (...) {
        qWarning() << "[CRASH-GUARD] Unknown exception in finishLineMeasurement";
        m_tempPoints.clear();
    }
}

void BlueprintView::finishCountMeasurement(const QPointF& scenePos)
{
    CrashHandler::setLastAction("BlueprintView::finishCountMeasurement");
    try {
        // De-dupe a fast double-click at the same spot so it never drops two
        // markers. Distance is in DEVICE pixels (zoom-independent), within the
        // platform's double-click interval.
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (m_lastCountTimeMs > 0
            && (now - m_lastCountTimeMs) < QApplication::doubleClickInterval()) {
            const double devDist = MathUtils::distance(scenePos, m_lastCountPoint) * transform().m11();
            if (devDist < 6.0) {
                return;  // accidental double-drop — ignore
            }
        }
        m_lastCountPoint = scenePos;
        m_lastCountTimeMs = now;

        QVector<QPointF> pt;
        pt.append(scenePos);
        // Count needs no calibration; length is 0, qty is the tally (set later).
        Measurement measurement(m_nextMeasurementId++, MeasurementType::Count, pt, 0.0);

        // Stay armed for rapid placement — do NOT switch back to Pan/Select.
        emit measurementCompleted(measurement);
        emit liveMeasurementChanged(0.0);
    } catch (const std::exception& e) {
        qWarning() << "[CRASH-GUARD] Exception in finishCountMeasurement:" << e.what();
    } catch (...) {
        qWarning() << "[CRASH-GUARD] Unknown exception in finishCountMeasurement";
    }
}

void BlueprintView::finishRectangleMeasurement()
{
    CrashHandler::setLastAction("BlueprintView::finishRectangleMeasurement");
    try {
        // 3-click rotated rectangle:
        //   click 1 = corner A
        //   click 2 = end of leg A (defines the rectangle's angle)
        //   click 3 = controls leg B (perpendicular distance, snapped to 90 deg)
        if (m_tempPoints.size() != 3) return;
        const double ppi = m_calibration.pixelsPerInch();
        if (ppi <= 0.0) {
            clearTempDrawing();
            m_tempPoints.clear();
            emit toolCancelled();
            return;
        }

        const QPointF p1 = m_tempPoints[0];
        const QPointF p2 = m_tempPoints[1];
        const QPointF p3click = m_tempPoints[2];

        // Leg A vector and its length.
        const QPointF dirA = p2 - p1;
        const double legA = std::hypot(dirA.x(), dirA.y());
        if (legA < 1e-6) {  // degenerate
            clearTempDrawing();
            m_tempPoints.clear();
            emit toolCancelled();
            return;
        }
        const QPointF unitA(dirA.x() / legA, dirA.y() / legA);
        // Perpendicular (90 deg CCW). Sign on legB will pick which side.
        const QPointF perp(-unitA.y(), unitA.x());
        // Signed perpendicular distance from p2 to the click.
        const QPointF d = p3click - p2;
        const double legB = d.x() * perp.x() + d.y() * perp.y();
        if (std::abs(legB) < 1e-6) {  // zero-thickness rectangle
            clearTempDrawing();
            m_tempPoints.clear();
            emit toolCancelled();
            return;
        }

        const QPointF p3(p2.x() + perp.x() * legB, p2.y() + perp.y() * legB);
        const QPointF p4(p1.x() + perp.x() * legB, p1.y() + perp.y() * legB);

        QVector<QPointF> verts;
        verts.append(p1);
        verts.append(p2);
        verts.append(p3);
        verts.append(p4);

        const double pixelArea = legA * std::abs(legB);
        const double sqInches = pixelArea / (ppi * ppi);

        Measurement measurement(m_nextMeasurementId++,
                                MeasurementType::Area,
                                verts, sqInches);

        clearTempDrawing();
        m_tempPoints.clear();
        setTool(Tool::None);

        emit measurementCompleted(measurement);
        emit liveMeasurementChanged(0.0);
    } catch (const std::exception& e) {
        qWarning() << "[CRASH-GUARD] Exception in finishRectangleMeasurement:" << e.what();
        m_tempPoints.clear();
    } catch (...) {
        m_tempPoints.clear();
    }
}

void BlueprintView::finishAreaMeasurement()
{
    CrashHandler::setLastAction("BlueprintView::finishAreaMeasurement");
    try {
        // Capture BEFORE setTool(None) below flips m_currentTool.
        const bool deduction = (m_currentTool == Tool::Deduct);
        // Drop consecutive duplicate vertices (the double-click that closes
        // the polygon emits two press events at the same point).
        QVector<QPointF> verts;
        verts.reserve(m_tempPoints.size());
        for (const QPointF& p : m_tempPoints) {
            if (!verts.isEmpty()) {
                const QPointF& last = verts.last();
                if (qFuzzyCompare(last.x(), p.x()) && qFuzzyCompare(last.y(), p.y())) {
                    continue;
                }
            }
            verts.append(p);
        }
        if (verts.size() < 3) return;

        const double ppi = m_calibration.pixelsPerInch();
        if (ppi <= 0.0) {
            qWarning() << "finishAreaMeasurement: Invalid calibration (ppi <= 0)";
            clearTempDrawing();
            m_tempPoints.clear();
            emit toolCancelled();
            return;
        }

        // Shoelace formula in pixel coordinates.
        double pixelArea2x = 0.0;
        const int n = verts.size();
        for (int i = 0; i < n; ++i) {
            const QPointF& p1 = verts[i];
            const QPointF& p2 = verts[(i + 1) % n];
            pixelArea2x += (p1.x() * p2.y()) - (p2.x() * p1.y());
        }
        const double pixelArea = std::abs(pixelArea2x) * 0.5;
        const double sqInches = pixelArea / (ppi * ppi);

        // Reject a sub-1-sqft deduction as a mis-click — a stray tiny cutout
        // would silently shave SF off the takeoff.
        if (deduction && sqInches < 144.0) {
            qWarning() << "Deduction under 1 sqft ignored as a likely mis-click";
            clearTempDrawing();
            m_tempPoints.clear();
            setTool(Tool::None);
            emit toolCancelled();
            return;
        }

        Measurement measurement(m_nextMeasurementId++,
                                MeasurementType::Area,
                                verts, sqInches);
        measurement.setIsDeduction(deduction);

        clearTempDrawing();
        m_tempPoints.clear();
        setTool(Tool::None);

        emit measurementCompleted(measurement);
        emit liveMeasurementChanged(0.0);
    } catch (const std::exception& e) {
        qWarning() << "[CRASH-GUARD] Exception in finishAreaMeasurement:" << e.what();
        m_tempPoints.clear();
    } catch (...) {
        qWarning() << "[CRASH-GUARD] Unknown exception in finishAreaMeasurement";
        m_tempPoints.clear();
    }
}

void BlueprintView::finishPolylineMeasurement()
{
    CrashHandler::setLastAction("BlueprintView::finishPolylineMeasurement");
    
    try {
        if (m_tempPoints.size() < 2) {
            return;
        }

        // Safety check: prevent division by zero
        double ppi = m_calibration.pixelsPerInch();
        if (ppi <= 0.0) {
            qWarning() << "finishPolylineMeasurement: Invalid calibration (ppi <= 0)";
            clearTempDrawing();
            m_tempPoints.clear();
            emit toolCancelled();
            return;
        }

        double pixelLength = MathUtils::polylineLength(m_tempPoints);
        double inchLength = pixelLength / ppi;

        Measurement measurement(m_nextMeasurementId++, MeasurementType::Polyline, m_tempPoints, inchLength);
        
        // Clean up temp drawing (MainWindow will create permanent graphics)
        clearTempDrawing();
        m_tempPoints.clear();
        
        // Switch back to pan mode so user can select/delete the line
        setTool(Tool::None);

        emit measurementCompleted(measurement);
        emit liveMeasurementChanged(0.0);
    } catch (const std::exception& e) {
        qWarning() << "[CRASH-GUARD] Exception in finishPolylineMeasurement:" << e.what();
        m_tempPoints.clear();
    } catch (...) {
        qWarning() << "[CRASH-GUARD] Unknown exception in finishPolylineMeasurement";
        m_tempPoints.clear();
    }
}

// A stable color per count designation so different count types are visually
// distinguishable on the sheet. Fixed palette — collisions are acceptable (the
// type is also shown in the tree and tally).
static QColor countColorFor(const QString& designation)
{
    static const QColor palette[] = {
        QColor(0x22, 0x66, 0xdd), QColor(0xdd, 0x22, 0x66), QColor(0x22, 0xaa, 0x55),
        QColor(0xcc, 0x7a, 0x00), QColor(0x7a, 0x33, 0xcc), QColor(0x00, 0x99, 0xaa),
        QColor(0xaa, 0x33, 0x22), QColor(0x55, 0x77, 0x00)
    };
    const int n = int(sizeof(palette) / sizeof(palette[0]));
    const uint h = qHash(designation.toUpper());
    return palette[h % uint(n)];
}

void BlueprintView::createMeasurementGraphics(const Measurement& measurement)
{
    // Safety check
    if (!m_scene) {
        qWarning() << "createMeasurementGraphics: m_scene is null";
        return;
    }
    
    QVector<QGraphicsItem*> items;
    const QVector<QPointF>& points = measurement.points();

    if (points.isEmpty()) {
        return;
    }

    // Lines for items without a designation render in amber so the user can
    // spot un-priced measurements on the PDF itself.
    const bool isUnassigned = measurement.size().isEmpty();
    if (isUnassigned) {
        m_unassignedMeasurementIds.insert(measurement.id());
    } else {
        m_unassignedMeasurementIds.remove(measurement.id());
    }
    const QColor restColor = isUnassigned ? UNASSIGNED_COLOR : MEASUREMENT_COLOR;
    QPen linePen(restColor, 2);
    const double pointRadius = 3.0;
    const bool isArea = (measurement.type() == MeasurementType::Area);

    // Count marker: a single constant-screen-size dot (so it never shrinks to
    // nothing when zoomed out), colored by type, amber if untyped. Record its
    // scene point for the device-distance hit-test in mousePressEvent.
    if (measurement.type() == MeasurementType::Count) {
        const QPointF pt = points.first();
        const QColor c = isUnassigned ? UNASSIGNED_COLOR : countColorFor(measurement.size());
        const double r = 6.0;
        auto* dot = new QGraphicsEllipseItem(-r, -r, r * 2, r * 2);
        dot->setBrush(QBrush(c));
        dot->setPen(QPen(Qt::black, 1.5));
        dot->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        dot->setPos(pt);
        dot->setZValue(51);
        m_scene->addItem(dot);
        items.append(dot);
        m_countPoints[measurement.id()] = pt;
        m_measurementGraphics[measurement.id()] = items;
        return;
    }

    // Area: fill the polygon with a translucent tint of the resting color, in
    // addition to the perimeter lines. Makes mesh / plate cuts obvious.
    if (isArea && points.size() >= 3) {
        QPolygonF poly;
        for (const QPointF& p : points) poly << p;
        if (measurement.isDeduction()) {
            // Cutout: unmistakable red diagonal hatch + dashed red outline, drawn
            // ABOVE gross areas (z50 vs 49) so clicking a nested hole selects the
            // hole, plus a constant-size "−" badge at the polygon center.
            auto* polyItem = m_scene->addPolygon(poly,
                QPen(QColor(200, 0, 0), 2, Qt::DashLine),
                QBrush(QColor(200, 0, 0, 70), Qt::BDiagPattern));
            if (polyItem) {
                polyItem->setZValue(50);
                items.append(polyItem);
            }
            auto* badge = new QGraphicsSimpleTextItem(QStringLiteral("−"));  // minus sign
            QFont bf = badge->font(); bf.setBold(true); bf.setPointSizeF(13); badge->setFont(bf);
            badge->setBrush(QBrush(QColor(200, 0, 0)));
            badge->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
            badge->setZValue(52);
            badge->setPos(poly.boundingRect().center());
            m_scene->addItem(badge);
            items.append(badge);
        } else {
            QColor fillColor = restColor;
            fillColor.setAlpha(60);
            auto* polyItem = m_scene->addPolygon(poly, QPen(restColor, 2), QBrush(fillColor));
            if (polyItem) {
                polyItem->setZValue(49);
                items.append(polyItem);
            }
        }
    } else {
        // Draw lines between points (Line / Polyline)
        for (int i = 1; i < points.size(); ++i) {
            QGraphicsLineItem* line = m_scene->addLine(
                points[i-1].x(), points[i-1].y(),
                points[i].x(), points[i].y(),
                linePen
            );
            if (line) {
                line->setZValue(50);
                items.append(line);
            }
        }
    }

    // Draw point markers
    for (const QPointF& pt : points) {
        QGraphicsEllipseItem* ellipse = m_scene->addEllipse(
            pt.x() - pointRadius, pt.y() - pointRadius,
            pointRadius * 2, pointRadius * 2,
            QPen(Qt::black, 1),
            QBrush(restColor)
        );
        if (ellipse) {
            ellipse->setZValue(51);
            items.append(ellipse);
        }
    }

    m_measurementGraphics[measurement.id()] = items;
}

double BlueprintView::calculateCurrentLength() const
{
    return MathUtils::polylineLength(m_tempPoints);
}

void BlueprintView::setCurrentPdfSource(const QString& pdfPath, int pageIndex, int renderDpi)
{
    m_currentPdfPath = pdfPath;
    m_currentPdfPageIndex = pageIndex;
    m_currentPdfRenderDpi = (renderDpi > 0) ? renderDpi : 150;
}

void BlueprintView::detectPdfLinesAsync(const QImage& image)
{
    // Cancel any pending detection
    if (m_lineDetectionWatcher.isRunning()) {
        m_lineDetectionWatcher.cancel();
        m_lineDetectionWatcher.waitForFinished();
    }

    // Clear previous detected lines
    m_detectedPdfLines.clear();
    m_lineDetectionPending = true;

    if (!m_snapEnabled) {
        m_lineDetectionPending = false;
        return;
    }

    // --- Vector path extraction (PDFium FPDFPath_*) -----------------------
    // For vector PDFs we know the source path + page index of, walk the
    // page's path objects directly. This catches diagonals, short callout
    // segments, and dimension leaders that the raster row/column scanner
    // misses entirely. We run this synchronously on the calling thread —
    // it's typically a few ms for normal drawings, and avoids contending
    // with the other PDFium users from a worker thread.
    if (!m_currentPdfPath.isEmpty() && m_currentPdfPageIndex >= 0) {
        QVector<DetectedLine> vectorLines = m_vectorPathExtractor.extract(
            m_currentPdfPath, m_currentPdfPageIndex, m_currentPdfRenderDpi);
        if (!vectorLines.isEmpty()) {
            m_detectedPdfLines = vectorLines;
            m_lineDetectionPending = false;
            qDebug() << "[SNAP] Vector extraction yielded"
                     << vectorLines.size() << "lines for"
                     << m_currentPdfPath << "page" << m_currentPdfPageIndex
                     << "- skipping raster detector";
            emit pdfLinesReady(m_detectedPdfLines.size());
            return;
        }
        qDebug() << "[SNAP] Vector extraction returned 0 lines (probably"
                 << "scanned PDF) - falling back to raster detector";
    }

    // --- Raster fallback (existing behavior) ------------------------------
    // Make a copy for the worker thread
    QImage imageCopy = image.copy();

    qDebug() << "[SNAP] Starting background raster line detection...";
    auto future = QtConcurrent::run([this, imageCopy]() {
        return m_lineDetector.detectLines(imageCopy);
    });
    m_lineDetectionWatcher.setFuture(future);
}

void BlueprintView::onLineDetectionFinished()
{
    m_lineDetectionPending = false;
    
    if (m_lineDetectionWatcher.isCanceled()) {
        qDebug() << "[SNAP] Line detection was cancelled";
        return;
    }
    
    m_detectedPdfLines = m_lineDetectionWatcher.result();
    qDebug() << "[SNAP] Background detection complete:" << m_detectedPdfLines.size() << "PDF lines for snapping";
    
    emit pdfLinesReady(m_detectedPdfLines.size());
}

// =========================================================================
// Text Annotations
// =========================================================================

void BlueprintView::addTextAnnotation(const TextAnnotation& annotation)
{
    // SAFETY: Validate preconditions
    Q_ASSERT(m_scene && "Scene must exist to add annotation");
    Q_ASSERT(annotation.id() >= 0 && "Annotation must have valid ID");
    
    if (!m_scene || annotation.id() < 0) return;
    
    // Check if already exists
    if (m_textAnnotationItems.contains(annotation.id())) {
        updateTextAnnotation(annotation);
        return;
    }
    
    TextAnnotationItem* item = new TextAnnotationItem(annotation);
    Q_ASSERT(item && "Failed to allocate TextAnnotationItem");
    m_scene->addItem(item);
    m_textAnnotationItems[annotation.id()] = item;
    
    // Connect signals
    connect(item, &TextAnnotationItem::editingStarted,
            this, &BlueprintView::onTextEditingStarted);
    connect(item, &TextAnnotationItem::editingFinished,
            this, &BlueprintView::onTextEditingFinished);
    connect(item, &TextAnnotationItem::deleteRequested,
            this, &BlueprintView::onTextDeleteRequested);
}

void BlueprintView::removeTextAnnotation(int annotationId)
{
    if (!m_textAnnotationItems.contains(annotationId)) return;
    
    // SAFETY: Use QPointer to safely get the item
    QPointer<TextAnnotationItem> itemPtr = m_textAnnotationItems.take(annotationId);
    TextAnnotationItem* item = itemPtr;  // Convert to raw for comparison
    if (item) {
        if (m_activeTextItem == item) {
            m_activeTextItem = nullptr;
            if (m_textStyleBar) {
                m_textStyleBar->detach();
            }
        }
        safeRemoveItem(item);
        delete item;
    }
}

TextAnnotationItem* BlueprintView::getAnnotationItemSafe(int id)
{
    auto it = m_textAnnotationItems.find(id);
    if (it == m_textAnnotationItems.end()) {
        return nullptr;
    }
    
    // SAFETY: QPointer will be null if item was deleted
    TextAnnotationItem* item = it.value();
    if (!item) {
        // Clean up stale entry from map
        m_textAnnotationItems.erase(it);
        qDebug() << "[BlueprintView] Cleaned up stale annotation entry for id:" << id;
        return nullptr;
    }
    
    return item;
}

void BlueprintView::updateTextAnnotation(const TextAnnotation& annotation)
{
    TextAnnotationItem* item = getAnnotationItemSafe(annotation.id());
    if (!item) {
        addTextAnnotation(annotation);
        return;
    }
    
    item->fromAnnotation(annotation);
}

void BlueprintView::clearTextAnnotations()
{
    // Detach style bar first
    if (m_textStyleBar) {
        m_textStyleBar->detach();
    }
    m_activeTextItem = nullptr;
    
    // SAFETY: QPointer will be null if item was already deleted
    for (auto& itemPtr : m_textAnnotationItems) {
        if (itemPtr) {
            safeRemoveItem(itemPtr);
            delete itemPtr;
        }
    }
    m_textAnnotationItems.clear();
}

void BlueprintView::setTextStyleBar(TextStyleBar* styleBar)
{
    m_textStyleBar = styleBar;
}

void BlueprintView::createTextAnnotationAt(const QPointF& pos)
{
    if (!m_scene) return;
    
    // Create a new text annotation item
    TextAnnotationItem* item = new TextAnnotationItem();
    item->setPos(pos);
    item->setPageId(m_currentPageId);
    item->setPlainText("");  // Empty text, user will type
    
    m_scene->addItem(item);
    
    // Connect signals
    connect(item, &TextAnnotationItem::editingStarted,
            this, &BlueprintView::onTextEditingStarted);
    connect(item, &TextAnnotationItem::editingFinished,
            this, &BlueprintView::onTextEditingFinished);
    connect(item, &TextAnnotationItem::deleteRequested,
            this, &BlueprintView::onTextDeleteRequested);
    
    // Start editing immediately
    item->startEditing();
}

void BlueprintView::createTextAnnotationInRect(const QRectF& rect)
{
    if (!m_scene) return;
    
    // Create a new text annotation item at the top-left of the rectangle
    TextAnnotationItem* item = new TextAnnotationItem();
    item->setPos(rect.topLeft());
    item->setPageId(m_currentPageId);
    item->setFixedTextWidth(rect.width());  // Set width for word wrap
    item->setPlainText("");  // Empty text, user will type
    
    m_scene->addItem(item);
    
    // Connect signals
    connect(item, &TextAnnotationItem::editingStarted,
            this, &BlueprintView::onTextEditingStarted);
    connect(item, &TextAnnotationItem::editingFinished,
            this, &BlueprintView::onTextEditingFinished);
    connect(item, &TextAnnotationItem::deleteRequested,
            this, &BlueprintView::onTextDeleteRequested);
    
    // Start editing immediately
    item->startEditing();
}

void BlueprintView::onTextEditingStarted(TextAnnotationItem* item)
{
    m_activeTextItem = item;
    
    // Show and position style bar
    if (m_textStyleBar && item) {
        // Give item a reference to style bar for focus checking
        item->setStyleBar(m_textStyleBar);
        m_textStyleBar->attachToItem(item);
        m_textStyleBar->positionNear(item->sceneBoundingRect(), this);
    }
}

void BlueprintView::onTextEditingFinished(TextAnnotationItem* item)
{
    if (!item) return;
    
    // Hide style bar
    if (m_textStyleBar) {
        m_textStyleBar->detach();
    }
    m_activeTextItem = nullptr;
    
    // Convert to annotation and emit
    TextAnnotation annotation = item->toAnnotation();
    annotation.setPageId(m_currentPageId);
    
    // If this is a new item (no ID), it needs to be inserted
    // If existing, it needs to be updated
    emit textAnnotationChanged(annotation);
    
    // Store the item with its ID (will be set by MainWindow after database insert)
    // For new items, we temporarily use a negative temp ID
    if (annotation.id() < 0) {
        // MainWindow will call addTextAnnotation with the proper ID after insert
        // For now, remove this temporary item - MainWindow will re-add it
        safeRemoveItem(item);
        delete item;
    } else {
        // Update the map with the finalized annotation
        m_textAnnotationItems[annotation.id()] = item;
    }
}

void BlueprintView::onTextDeleteRequested(TextAnnotationItem* item)
{
    if (!item) return;
    
    int annotationId = item->annotationId();
    
    // Hide style bar
    if (m_textStyleBar) {
        m_textStyleBar->detach();
    }
    m_activeTextItem = nullptr;
    
    // Remove from scene
    if (annotationId >= 0) {
        m_textAnnotationItems.remove(annotationId);
        emit textAnnotationDeleted(annotationId);
    }
    
    safeRemoveItem(item);
    delete item;
}

