#include "HandrailPreviewWidget.h"
#include <QPainterPath>
#include <QFontMetrics>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QToolTip>
#include <cmath>

HandrailPreviewWidget::HandrailPreviewWidget(ViewMode mode, QWidget* parent)
    : QWidget(parent)
    , m_viewMode(mode)
{
    setMinimumSize(200, 150);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);  // Enable hover detection
    setFocusPolicy(Qt::WheelFocus);
}

void HandrailPreviewWidget::setData(const HandrailPreviewData& data)
{
    m_data = data;
    m_cacheValid = false;
    calculateTransform();
    update();
}

void HandrailPreviewWidget::zoomIn()
{
    setZoom(m_userZoom * 1.25);
}

void HandrailPreviewWidget::zoomOut()
{
    setZoom(m_userZoom / 1.25);
}

void HandrailPreviewWidget::zoomToFit()
{
    m_userZoom = 1.0;
    m_panX = 0;
    m_panY = 0;
    m_cacheValid = false;
    calculateTransform();
    update();
    emit zoomChanged(m_userZoom);
}

void HandrailPreviewWidget::setZoom(double zoom)
{
    zoom = qBound(m_minZoom, zoom, m_maxZoom);
    if (qAbs(zoom - m_userZoom) > 0.001) {
        m_userZoom = zoom;
        m_cacheValid = false;
        update();
        emit zoomChanged(m_userZoom);
    }
}

void HandrailPreviewWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_cacheValid = false;
    calculateTransform();
}

void HandrailPreviewWidget::wheelEvent(QWheelEvent* event)
{
    // Get mouse position before zoom
    QPointF worldPosBefore = toWorld(event->position().toPoint());
    
    // Calculate zoom factor
    double factor = (event->angleDelta().y() > 0) ? 1.15 : (1.0 / 1.15);
    double newZoom = qBound(m_minZoom, m_userZoom * factor, m_maxZoom);
    
    if (qAbs(newZoom - m_userZoom) > 0.001) {
        m_userZoom = newZoom;
        
        // Adjust pan to keep mouse position fixed
        QPointF worldPosAfter = toWorld(event->position().toPoint());
        double dx = (worldPosAfter.x() - worldPosBefore.x()) * m_baseScale * m_userZoom;
        double dy = (worldPosAfter.y() - worldPosBefore.y()) * m_baseScale * m_userZoom;
        
        if (m_viewMode == ElevationView) {
            dy = -dy;  // Y is inverted in elevation view
        }
        
        m_panX += dx;
        m_panY -= dy;
        
        m_cacheValid = false;
        update();
        emit zoomChanged(m_userZoom);
    }
    
    event->accept();
}

void HandrailPreviewWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton || 
        (event->button() == Qt::LeftButton && event->modifiers() & Qt::ControlModifier)) {
        m_isPanning = true;
        m_lastMousePos = event->pos();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
    } else if (event->button() == Qt::LeftButton) {
        // Check for drag or selection
        HitTestResult hit = hitTest(event->pos());
        if (hit.type == HitTestResult::Post && m_viewMode == PlanView) {
            // Start dragging post
            m_isDragging = true;
            m_dragElement = hit;
            QPointF world = toWorld(event->pos());
            m_dragStartWorldX = world.x();
            if (hit.index >= 0 && hit.index < static_cast<int>(m_data.postPositions.size())) {
                m_dragOriginalValue = m_data.postPositions[hit.index];
            }
            setSelectedElement(hit);
            setCursor(Qt::SizeHorCursor);
            event->accept();
        } else if (hit.type == HitTestResult::Baseline && m_viewMode == PlanView) {
            // Dragging the endpoint to change run length
            m_isDragging = true;
            m_dragElement = hit;
            QPointF world = toWorld(event->pos());
            m_dragStartWorldX = world.x();
            m_dragOriginalValue = m_data.runLengthIn;
            setCursor(Qt::SizeHorCursor);
            event->accept();
        } else if (hit.type != HitTestResult::None) {
            setSelectedElement(hit);
            event->accept();
        } else {
            clearSelection();
            event->accept();
        }
    }
}

void HandrailPreviewWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_isPanning) {
        QPoint delta = event->pos() - m_lastMousePos;
        m_panX += delta.x();
        m_panY += delta.y();
        m_lastMousePos = event->pos();
        m_cacheValid = false;
        update();
    } else if (m_isDragging) {
        QPointF world = toWorld(event->pos());
        double deltaX = world.x() - m_dragStartWorldX;
        
        if (m_dragElement.type == HitTestResult::Post) {
            // Calculate new position with snapping
            double newPos = m_dragOriginalValue + deltaX;
            
            // Snap to grid (1 inch increments)
            newPos = std::round(newPos);
            
            // Clamp to valid range (keep inside run length)
            newPos = qBound(0.0, newPos, m_data.runLengthIn);
            
            // Update local preview immediately
            if (m_dragElement.index >= 0 && m_dragElement.index < static_cast<int>(m_data.postPositions.size())) {
                m_data.postPositions[m_dragElement.index] = newPos;
                m_cacheValid = false;
                update();
                
                // Emit signal for parent to update spinbox
                emit postDragged(m_dragElement.index, newPos);
            }
        } else if (m_dragElement.type == HitTestResult::Baseline) {
            // Dragging to change run length
            double newLength = m_dragOriginalValue + deltaX;
            newLength = std::round(newLength);  // Snap to inches
            newLength = qMax(12.0, newLength);  // Minimum 1 foot
            
            m_data.runLengthIn = newLength;
            m_cacheValid = false;
            update();
            
            emit runLengthChanged(newLength);
        }
    } else {
        // Hover detection
        HitTestResult hit = hitTest(event->pos());
        if (hit.type != m_hoveredElement.type || hit.index != m_hoveredElement.index) {
            m_hoveredElement = hit;
            m_cacheValid = false;
            update();
            
            if (hit.type != HitTestResult::None) {
                QToolTip::showText(event->globalPosition().toPoint(), hit.description, this);
                emit elementHovered(hit);
                
                // Show resize cursor for draggable elements in plan view
                if (m_viewMode == PlanView && 
                    (hit.type == HitTestResult::Post || hit.type == HitTestResult::Baseline)) {
                    setCursor(Qt::SizeHorCursor);
                } else {
                    setCursor(Qt::ArrowCursor);
                }
            } else {
                QToolTip::hideText();
                setCursor(Qt::ArrowCursor);
            }
        }
    }
}

void HandrailPreviewWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_isPanning) {
        m_isPanning = false;
        setCursor(Qt::ArrowCursor);
        event->accept();
    }
    if (m_isDragging) {
        m_isDragging = false;
        setCursor(Qt::ArrowCursor);
        m_dragElement = HitTestResult();
        event->accept();
    }
}

void HandrailPreviewWidget::leaveEvent(QEvent* event)
{
    Q_UNUSED(event);
    if (m_hoveredElement.type != HitTestResult::None) {
        m_hoveredElement = HitTestResult();
        m_cacheValid = false;
        update();
    }
}

HitTestResult HandrailPreviewWidget::hitTest(const QPoint& screenPos) const
{
    HitTestResult result;
    QPointF world = toWorld(screenPos);
    result.worldPos = world;
    
    double hitRadius = 8.0 / (m_baseScale * m_userZoom);  // 8 pixels in world coords
    
    // Test posts
    for (size_t i = 0; i < m_data.postPositions.size(); i++) {
        double px = m_data.postPositions[i];
        double py = (m_viewMode == PlanView) ? 0 : m_data.railHeightIn / 2;
        
        double dx = world.x() - px;
        double dy = world.y() - py;
        
        if (m_viewMode == ElevationView) {
            // For elevation, check if within post rectangle
            if (qAbs(dx) < m_data.postWidth && world.y() >= 0 && world.y() <= m_data.railHeightIn) {
                result.type = HitTestResult::Post;
                result.index = static_cast<int>(i);
                result.description = QString("Post %1\nPosition: %2\"\nHeight: %3\"")
                    .arg(i + 1).arg(px, 0, 'f', 2).arg(m_data.railHeightIn, 0, 'f', 1);
                return result;
            }
        } else {
            // For plan view, check circle
            if (dx * dx + dy * dy < hitRadius * hitRadius * 4) {
                result.type = HitTestResult::Post;
                result.index = static_cast<int>(i);
                result.description = QString("Post %1\nPosition: %2\"")
                    .arg(i + 1).arg(px, 0, 'f', 2);
                return result;
            }
        }
    }
    
    // Test rails
    if (!m_data.postPositions.empty()) {
        double firstPost = m_data.postPositions.front();
        double lastPost = m_data.postPositions.back();
        
        if (m_data.topRailEnabled) {
            double railY = (m_viewMode == PlanView) ? 0 : m_data.railHeightIn;
            if (world.x() >= firstPost && world.x() <= lastPost &&
                qAbs(world.y() - railY) < hitRadius) {
                result.type = HitTestResult::TopRail;
                result.index = 0;
                result.description = QString("Top Rail\nLength: %1\"")
                    .arg(lastPost - firstPost, 0, 'f', 2);
                return result;
            }
        }
        
        if (m_data.midRailEnabled && m_viewMode == ElevationView) {
            double railY = m_data.midRailHeightIn;
            if (world.x() >= firstPost && world.x() <= lastPost &&
                qAbs(world.y() - railY) < hitRadius) {
                result.type = HitTestResult::MidRail;
                result.index = 0;
                result.description = QString("Mid Rail\nHeight: %1\"\nLength: %2\"")
                    .arg(m_data.midRailHeightIn, 0, 'f', 1)
                    .arg(lastPost - firstPost, 0, 'f', 2);
                return result;
            }
        }
    }
    
    // Test baseline endpoints (for dragging run length) - plan view only
    if (m_viewMode == PlanView) {
        // Check near the end of the run (right side) for resizing
        if (world.x() > m_data.runLengthIn - hitRadius * 2 && 
            world.x() < m_data.runLengthIn + hitRadius * 2 &&
            qAbs(world.y()) < hitRadius * 2) {
            result.type = HitTestResult::Baseline;
            result.index = 1;  // End point
            result.description = QString("Run End\nDrag to adjust length\nCurrent: %1\"")
                .arg(m_data.runLengthIn, 0, 'f', 1);
            return result;
        }
    }
    
    return result;
}

void HandrailPreviewWidget::setSelectedElement(const HitTestResult& element)
{
    m_selectedElement = element;
    m_cacheValid = false;
    update();
    emit elementSelected(element);
}

void HandrailPreviewWidget::clearSelection()
{
    m_selectedElement = HitTestResult();
    m_cacheValid = false;
    update();
}

QPixmap HandrailPreviewWidget::renderToPixmap(int w, int h, int dpi)
{
    if (w <= 0) w = width();
    if (h <= 0) h = height();
    
    double scale = dpi / 96.0;
    QPixmap pixmap(static_cast<int>(w * scale), static_cast<int>(h * scale));
    pixmap.setDevicePixelRatio(scale);
    pixmap.fill(m_backgroundColor);
    
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    
    // Draw content
    drawGrid(painter);
    if (m_viewMode == PlanView) {
        drawPlanView(painter);
    } else {
        drawElevationView(painter);
    }
    
    return pixmap;
}

void HandrailPreviewWidget::calculateTransform()
{
    double viewWidth = width() - 2 * m_margin;
    double viewHeight = height() - 2 * m_margin;
    
    if (viewWidth <= 0 || viewHeight <= 0) return;
    
    double dataWidth = m_data.runLengthIn;
    double dataHeight = (m_viewMode == ElevationView) ? m_data.railHeightIn + 10 : 20;
    
    if (dataWidth <= 0) dataWidth = 1;
    if (dataHeight <= 0) dataHeight = 1;
    
    // Calculate base scale to fit content
    double scaleX = viewWidth / dataWidth;
    double scaleY = viewHeight / dataHeight;
    m_baseScale = std::min(scaleX, scaleY);
    
    // Center the drawing
    double scaledWidth = dataWidth * m_baseScale;
    double scaledHeight = dataHeight * m_baseScale;
    
    m_offsetX = m_margin + (viewWidth - scaledWidth) / 2;
    
    if (m_viewMode == ElevationView) {
        m_offsetY = height() - m_margin - (viewHeight - scaledHeight) / 2;
    } else {
        m_offsetY = height() / 2;
    }
}

QPointF HandrailPreviewWidget::toScreen(double x, double y) const
{
    return QPointF(toScreenX(x), toScreenY(y));
}

QPointF HandrailPreviewWidget::toWorld(const QPoint& screen) const
{
    double scale = m_baseScale * m_userZoom;
    double wx = (screen.x() - m_offsetX - m_panX) / scale;
    double wy;
    
    if (m_viewMode == ElevationView) {
        wy = (m_offsetY + m_panY - screen.y()) / scale;
    } else {
        wy = (m_offsetY + m_panY - screen.y()) / scale;
    }
    
    return QPointF(wx, wy);
}

double HandrailPreviewWidget::toScreenX(double x) const
{
    return m_offsetX + m_panX + x * m_baseScale * m_userZoom;
}

double HandrailPreviewWidget::toScreenY(double y) const
{
    if (m_viewMode == ElevationView) {
        return m_offsetY + m_panY - y * m_baseScale * m_userZoom;
    } else {
        return m_offsetY + m_panY - y * m_baseScale * m_userZoom;
    }
}

double HandrailPreviewWidget::toScreenLength(double len) const
{
    return len * m_baseScale * m_userZoom;
}

void HandrailPreviewWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    
    // Background
    painter.fillRect(rect(), m_backgroundColor);
    
    // Grid
    drawGrid(painter);
    
    // Content
    if (m_viewMode == PlanView) {
        drawPlanView(painter);
    } else {
        drawElevationView(painter);
    }
    
    // Overlays
    drawViewTitle(painter);
    drawZoomIndicator(painter);
}

void HandrailPreviewWidget::drawViewTitle(QPainter& painter)
{
    painter.setPen(QColor(100, 100, 100));
    QFont titleFont = painter.font();
    titleFont.setBold(true);
    titleFont.setPointSize(11);
    painter.setFont(titleFont);
    
    QString title = (m_viewMode == PlanView) ? "PLAN VIEW" : "ELEVATION VIEW";
    painter.drawText(12, 22, title);
    
    // Subtitle
    titleFont.setPointSize(8);
    titleFont.setBold(false);
    painter.setFont(titleFont);
    painter.setPen(QColor(140, 140, 140));
    QString subtitle = (m_viewMode == PlanView) ? "Top-down" : "Side";
    painter.drawText(12, 36, subtitle);
}

void HandrailPreviewWidget::drawZoomIndicator(QPainter& painter)
{
    // Zoom percentage in bottom-right corner
    QString zoomText = QString("%1%").arg(static_cast<int>(m_userZoom * 100));
    
    QFont font = painter.font();
    font.setPointSize(9);
    painter.setFont(font);
    
    QFontMetrics fm(font);
    int textWidth = fm.horizontalAdvance(zoomText);
    
    QRect bgRect(width() - textWidth - 20, height() - 28, textWidth + 12, 22);
    painter.fillRect(bgRect, QColor(255, 255, 255, 200));
    painter.setPen(QColor(100, 100, 100));
    painter.drawRect(bgRect);
    painter.drawText(bgRect, Qt::AlignCenter, zoomText);
}

void HandrailPreviewWidget::drawGrid(QPainter& painter)
{
    double scale = m_baseScale * m_userZoom;
    
    // Determine grid spacing based on zoom
    double gridSpacing = 12.0;  // 1 foot
    if (scale < 0.3) gridSpacing = 96.0;  // 8 feet
    else if (scale < 0.5) gridSpacing = 48.0;  // 4 feet
    else if (scale < 1.0) gridSpacing = 24.0;  // 2 feet
    else if (scale > 3.0) gridSpacing = 6.0;  // 6 inches
    else if (scale > 6.0) gridSpacing = 1.0;  // 1 inch
    
    painter.setPen(QPen(m_gridColor, 1, Qt::SolidLine));
    
    // Calculate visible range in world coordinates
    QPointF topLeft = toWorld(QPoint(0, 0));
    QPointF bottomRight = toWorld(QPoint(width(), height()));
    
    double minX = std::floor(std::min(topLeft.x(), bottomRight.x()) / gridSpacing) * gridSpacing - gridSpacing;
    double maxX = std::ceil(std::max(topLeft.x(), bottomRight.x()) / gridSpacing) * gridSpacing + gridSpacing;
    double minY = std::floor(std::min(topLeft.y(), bottomRight.y()) / gridSpacing) * gridSpacing - gridSpacing;
    double maxY = std::ceil(std::max(topLeft.y(), bottomRight.y()) / gridSpacing) * gridSpacing + gridSpacing;
    
    // Vertical grid lines
    for (double x = minX; x <= maxX; x += gridSpacing) {
        bool isMajor = (std::fmod(x, gridSpacing * 4) < 0.01);
        painter.setPen(QPen(isMajor ? m_gridColorMajor : m_gridColor, isMajor ? 1 : 1, Qt::SolidLine));
        double sx = toScreenX(x);
        painter.drawLine(QPointF(sx, 0), QPointF(sx, height()));
    }
    
    // Horizontal grid lines
    for (double y = minY; y <= maxY; y += gridSpacing) {
        bool isMajor = (std::fmod(y, gridSpacing * 4) < 0.01);
        painter.setPen(QPen(isMajor ? m_gridColorMajor : m_gridColor, isMajor ? 1 : 1, Qt::SolidLine));
        double sy = toScreenY(y);
        painter.drawLine(QPointF(0, sy), QPointF(width(), sy));
    }
}

void HandrailPreviewWidget::drawPlanView(QPainter& painter)
{
    if (m_data.postPositions.empty()) return;
    
    double firstPost = m_data.postPositions.front();
    double lastPost = m_data.postPositions.back();
    double scale = m_baseScale * m_userZoom;
    
    // Draw baseline (full run)
    painter.setPen(QPen(m_baselineColor, 2));
    painter.drawLine(toScreen(0, 0), toScreen(m_data.runLengthIn, 0));
    
    // Draw top rail between posts
    if (m_data.topRailEnabled) {
        bool selected = (m_selectedElement.type == HitTestResult::TopRail);
        bool hovered = (m_hoveredElement.type == HitTestResult::TopRail);
        
        QPen railPen(selected ? m_selectionColor : m_topRailColor, 4);
        painter.setPen(railPen);
        painter.drawLine(toScreen(firstPost, 0), toScreen(lastPost, 0));
        
        if (hovered && !selected) {
            painter.setPen(QPen(m_hoverColor, 8));
            painter.drawLine(toScreen(firstPost, 0), toScreen(lastPost, 0));
        }
    }
    
    // Draw pickets
    if (m_data.picketsEnabled && m_data.picketCount > 0) {
        double railSpan = lastPost - firstPost;
        double spacing = railSpan / (m_data.picketCount + 1);
        double picketScreenWidth = std::max(1.0, toScreenLength(m_data.picketWidth));
        
        painter.setPen(QPen(m_picketColor, 1));
        painter.setBrush(QBrush(m_picketColor));
        
        for (int i = 1; i <= m_data.picketCount; i++) {
            double px = firstPost + i * spacing;
            QPointF center = toScreen(px, 0);
            double halfW = std::max(1.0, picketScreenWidth / 2);
            painter.drawRect(QRectF(center.x() - halfW, center.y() - 4, halfW * 2, 8));
        }
    }
    
    // Draw posts
    double postRadius = std::max(4.0, toScreenLength(m_data.postWidth) / 2);
    for (size_t i = 0; i < m_data.postPositions.size(); i++) {
        double x = m_data.postPositions[i];
        bool selected = (m_selectedElement.type == HitTestResult::Post && 
                        m_selectedElement.index == static_cast<int>(i));
        bool hovered = (m_hoveredElement.type == HitTestResult::Post && 
                       m_hoveredElement.index == static_cast<int>(i));
        
        QPointF center = toScreen(x, 0);
        
        // Base plate
        if (m_data.basePlatesEnabled) {
            double plateSize = postRadius * 2.5;
            painter.setPen(QPen(m_basePlateColor, 1));
            painter.setBrush(QBrush(m_basePlateColor.lighter(115)));
            painter.drawRect(QRectF(center.x() - plateSize, center.y() - plateSize,
                                    plateSize * 2, plateSize * 2));
        }
        
        // Post (square tube profile)
        painter.setPen(QPen(selected ? m_selectionColor : m_postColor, 2));
        painter.setBrush(QBrush(selected ? m_selectionColor.lighter(150) : m_postFillColor));
        
        // Draw as rounded square to represent tube
        QRectF postRect(center.x() - postRadius, center.y() - postRadius,
                        postRadius * 2, postRadius * 2);
        painter.drawRoundedRect(postRect, 2, 2);
        
        // Hover highlight
        if (hovered && !selected) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QBrush(m_hoverColor));
            painter.drawEllipse(center, postRadius + 4, postRadius + 4);
        }
        
        // Post label
        painter.setPen(m_postColor);
        QFont labelFont = painter.font();
        labelFont.setPointSize(9);
        labelFont.setBold(true);
        painter.setFont(labelFont);
        QString label = QString("P%1").arg(i + 1);
        QFontMetrics fm(labelFont);
        painter.drawText(center.x() - fm.horizontalAdvance(label) / 2, 
                         center.y() - postRadius - 8, label);
    }
    
    // Dimensions
    // End offset (left)
    if (m_data.endPostOffsetIn > 0) {
        drawArrowDimension(painter, 0, -18, firstPost, -18,
                          QString("%1\"").arg(m_data.endPostOffsetIn, 0, 'f', 1), true);
    }
    
    // Bay spacing (first bay)
    if (m_data.postPositions.size() >= 2) {
        double x1 = m_data.postPositions[0];
        double x2 = m_data.postPositions[1];
        double spacing = x2 - x1;
        drawArrowDimension(painter, x1, 18, x2, 18,
                          QString("%1\"").arg(spacing, 0, 'f', 1), true);
    }
    
    // Total length
    drawArrowDimension(painter, 0, -35, m_data.runLengthIn, -35,
                      QString("L = %1\"").arg(m_data.runLengthIn, 0, 'f', 1), true);
    
    // Picket spacing callout (if enabled)
    if (m_data.picketsEnabled && m_data.picketCount > 1) {
        double railSpan = lastPost - firstPost;
        double clearSpacing = (railSpan - m_data.picketCount * m_data.picketWidth) / (m_data.picketCount + 1);
        
        painter.setPen(m_dimensionColor);
        QFont noteFont = painter.font();
        noteFont.setPointSize(8);
        painter.setFont(noteFont);
        
        QString note = QString("Clear: %1\" (%2 pickets)")
            .arg(clearSpacing, 0, 'f', 2).arg(m_data.picketCount);
        QPointF notePos = toScreen((firstPost + lastPost) / 2, 30);
        painter.drawText(notePos, note);
    }
}

void HandrailPreviewWidget::drawElevationView(QPainter& painter)
{
    if (m_data.postPositions.empty()) return;
    
    double firstPost = m_data.postPositions.front();
    double lastPost = m_data.postPositions.back();
    double scale = m_baseScale * m_userZoom;
    double postScreenWidth = std::max(4.0, toScreenLength(m_data.postWidth));
    double postHalf = m_data.postWidth / 2;
    
    // Ground line
    painter.setPen(QPen(m_baselineColor, 2));
    painter.drawLine(toScreen(-10, 0), toScreen(m_data.runLengthIn + 10, 0));
    
    // Fill ground area
    painter.setPen(Qt::NoPen);
    painter.setBrush(QBrush(QColor(240, 235, 230)));
    QPointF groundPts[4] = {
        toScreen(-10, 0),
        toScreen(m_data.runLengthIn + 10, 0),
        toScreen(m_data.runLengthIn + 10, -8),
        toScreen(-10, -8)
    };
    painter.drawPolygon(groundPts, 4);
    
    // Draw posts as vertical pipes
    for (size_t i = 0; i < m_data.postPositions.size(); i++) {
        double x = m_data.postPositions[i];
        bool selected = (m_selectedElement.type == HitTestResult::Post && 
                        m_selectedElement.index == static_cast<int>(i));
        bool hovered = (m_hoveredElement.type == HitTestResult::Post && 
                       m_hoveredElement.index == static_cast<int>(i));
        
        // Base plate
        if (m_data.basePlatesEnabled) {
            painter.setPen(QPen(m_basePlateColor.darker(110), 1));
            painter.setBrush(QBrush(m_basePlateColor));
            QPointF bpTL = toScreen(x - m_data.postWidth * 1.5, 0);
            QPointF bpBR = toScreen(x + m_data.postWidth * 1.5, -2);
            painter.drawRect(QRectF(bpTL, bpBR));
        }
        
        // Hover highlight
        if (hovered && !selected) {
            QPen highlightPen(m_hoverColor, postScreenWidth + 6);
            highlightPen.setCapStyle(Qt::RoundCap);
            painter.setPen(highlightPen);
            painter.drawLine(toScreen(x, 0), toScreen(x, m_data.railHeightIn));
        }
        
        // Check if this is an interior post (not first or last)
        bool isInteriorPost = (i > 0 && i < m_data.postPositions.size() - 1);
        
        QColor postOuterColor = selected ? m_selectionColor : m_postColor;
        QColor postInnerColor = selected ? m_selectionColor.lighter(150) : m_postFillColor;
        
        // For interior posts with top rail: post body stops below rail for cope
        // For end posts: post goes up to rail height
        double railY = m_data.railHeightIn;
        double railRadius = m_data.topRailDiameter / 2;
        double postTopY;
        if (isInteriorPost && m_data.topRailEnabled) {
            postTopY = railY - railRadius;  // Stop below rail for cope
        } else {
            postTopY = railY;  // Full height
        }
        
        // Outer pipe edge
        QPen outerPen(postOuterColor, postScreenWidth);
        outerPen.setCapStyle(Qt::FlatCap);
        painter.setPen(outerPen);
        painter.drawLine(toScreen(x, 0), toScreen(x, postTopY));
        
        // Inner pipe wall (hollow center for pipe look)
        double wallThickness = toScreenLength(0.15);
        if (postScreenWidth > wallThickness * 3) {
            QPen innerPen(m_backgroundColor, postScreenWidth - wallThickness * 2);
            innerPen.setCapStyle(Qt::FlatCap);
            painter.setPen(innerPen);
            painter.drawLine(toScreen(x, 0.5), toScreen(x, postTopY - 0.3));
        }
        
        // For interior posts: draw cope profile curving up around top rail
        if (isInteriorPost && m_data.topRailEnabled) {
            double copeWidth = postScreenWidth * 0.6;
            double copeHeight = toScreenLength(railRadius) * 1.2;
            QPointF postTop = toScreen(x, postTopY);
            
            QColor copeColor = postOuterColor.darker(120);
            QColor copeFill = postInnerColor;
            
            // Draw saddle cope profile curving up around the rail
            QPainterPath copePath;
            copePath.moveTo(postTop.x() - copeWidth, postTop.y());
            copePath.quadTo(postTop.x() - copeWidth * 0.5, postTop.y() - copeHeight * 0.7,
                           postTop.x(), postTop.y() - copeHeight);
            copePath.quadTo(postTop.x() + copeWidth * 0.5, postTop.y() - copeHeight * 0.7,
                           postTop.x() + copeWidth, postTop.y());
            copePath.lineTo(postTop.x() - copeWidth, postTop.y());
            
            painter.setPen(QPen(copeColor, 1.5));
            painter.setBrush(copeFill);
            painter.drawPath(copePath);
        }
    }
    
    // Draw pickets
    if (m_data.picketsEnabled && m_data.picketCount > 0) {
        double railSpan = lastPost - firstPost;
        double spacing = railSpan / (m_data.picketCount + 1);
        double picketScreenWidth = std::max(2.0, toScreenLength(m_data.picketWidth));
        double picketHalf = m_data.picketWidth / 2;
        
        for (int i = 1; i <= m_data.picketCount; i++) {
            double px = firstPost + i * spacing;
            
            // Picket goes from just above ground to just below top rail
            QPointF topLeft = toScreen(px - picketHalf, m_data.railHeightIn - 1);
            QPointF bottomRight = toScreen(px + picketHalf, 1);
            
            painter.setPen(QPen(m_picketColor, 1));
            painter.setBrush(QBrush(m_picketColor.lighter(130)));
            painter.drawRect(QRectF(topLeft, bottomRight));
        }
    }
    
    // Draw top rail - each section between posts is a SEPARATE part
    if (m_data.topRailEnabled && m_data.postPositions.size() >= 2) {
        bool selected = (m_selectedElement.type == HitTestResult::TopRail);
        bool hovered = (m_hoveredElement.type == HitTestResult::TopRail);
        
        double railY = m_data.railHeightIn;
        double railDiameter = m_data.topRailDiameter;
        double railScreenWidth = std::max(4.0, toScreenLength(railDiameter));
        
        // Draw rail as hollow pipe (outer edge + white/light inner)
        QColor railOuterColor = selected ? m_selectionColor : m_topRailColor;
        
        // Outer pipe edge
        QPen outerPen(railOuterColor, railScreenWidth);
        outerPen.setCapStyle(Qt::RoundCap);
        painter.setPen(outerPen);
        painter.drawLine(toScreen(firstPost, railY), toScreen(lastPost, railY));
        
        // Inner hollow - use light gray/white to show it's hollow
        double wallThickness = toScreenLength(0.2);  // Wall thickness
        if (railScreenWidth > wallThickness * 2) {
            QPen innerPen(QColor(245, 245, 245), railScreenWidth - wallThickness * 2);  // Very light gray
            innerPen.setCapStyle(Qt::RoundCap);
            painter.setPen(innerPen);
            painter.drawLine(toScreen(firstPost, railY), toScreen(lastPost, railY));
        }
        
        // Label
        painter.setPen(m_topRailColor.darker(110));
        QFont labelFont = painter.font();
        labelFont.setPointSize(7);
        painter.setFont(labelFont);
        double midX = (firstPost + lastPost) / 2;
        QPointF labelPos = toScreen(midX, railY + 3);
        painter.drawText(labelPos, "TOP RAIL");
    }
    
    // Draw mid rail - sectioned between posts with coped ends
    if (m_data.midRailEnabled && m_data.postPositions.size() >= 2) {
        bool selected = (m_selectedElement.type == HitTestResult::MidRail);
        bool hovered = (m_hoveredElement.type == HitTestResult::MidRail);
        
        double railY = m_data.midRailHeightIn;
        double railDiameter = m_data.midRailDiameter;
        double railScreenWidth = std::max(3.0, toScreenLength(railDiameter));
        double postRadius = m_data.postWidth / 2;
        
        // Draw each section between posts (coped at each end)
        for (size_t i = 0; i < m_data.postPositions.size() - 1; i++) {
            double x1 = m_data.postPositions[i] + postRadius;     // Start after post
            double x2 = m_data.postPositions[i + 1] - postRadius; // End before next post
            
            // Draw the rail section
            QPen railPen(selected ? m_selectionColor : m_midRailColor, railScreenWidth);
            railPen.setCapStyle(Qt::FlatCap);  // Flat ends to show cope
            painter.setPen(railPen);
            painter.drawLine(toScreen(x1, railY), toScreen(x2, railY));
            
            // Draw fishmouth cope profile at each end
            double copeDepth = railScreenWidth * 0.5;  // Visual depth of cope cut
            double copeHeight = railScreenWidth * 0.6;
            QColor copeColor = m_midRailColor.darker(130);
            QColor copeFill = m_midRailColor.lighter(110);
            
            // Left cope - fishmouth shape curving into post
            QPointF leftEnd = toScreen(x1, railY);
            QPainterPath leftCope;
            leftCope.moveTo(leftEnd.x(), leftEnd.y() - copeHeight);
            leftCope.quadTo(leftEnd.x() - copeDepth, leftEnd.y() - copeHeight * 0.3,
                           leftEnd.x() - copeDepth, leftEnd.y());
            leftCope.quadTo(leftEnd.x() - copeDepth, leftEnd.y() + copeHeight * 0.3,
                           leftEnd.x(), leftEnd.y() + copeHeight);
            painter.setPen(QPen(copeColor, 1.5));
            painter.setBrush(copeFill);
            painter.drawPath(leftCope);
            
            // Right cope - fishmouth shape curving into next post
            QPointF rightEnd = toScreen(x2, railY);
            QPainterPath rightCope;
            rightCope.moveTo(rightEnd.x(), rightEnd.y() - copeHeight);
            rightCope.quadTo(rightEnd.x() + copeDepth, rightEnd.y() - copeHeight * 0.3,
                            rightEnd.x() + copeDepth, rightEnd.y());
            rightCope.quadTo(rightEnd.x() + copeDepth, rightEnd.y() + copeHeight * 0.3,
                            rightEnd.x(), rightEnd.y() + copeHeight);
            painter.setPen(QPen(copeColor, 1.5));
            painter.setBrush(copeFill);
            painter.drawPath(rightCope);
            
            // Section label (e.g., "MR1", "MR2")
            if (m_data.postPositions.size() <= 5) {  // Only label if not too many
                painter.setPen(m_midRailColor.darker(110));
                QFont labelFont = painter.font();
                labelFont.setPointSize(7);
                painter.setFont(labelFont);
                double midX = (x1 + x2) / 2;
                QPointF labelPos = toScreen(midX, railY - 3);
                QString sectionLabel = QString("MR%1").arg(i + 1);
                QFontMetrics fm(labelFont);
                painter.drawText(labelPos.x() - fm.horizontalAdvance(sectionLabel) / 2, 
                               labelPos.y(), sectionLabel);
            }
        }
        
        // Overall label
        painter.setPen(m_midRailColor.darker(120));
        QFont labelFont = painter.font();
        labelFont.setPointSize(8);
        painter.setFont(labelFont);
        QPointF labelPos = toScreen(lastPost + 5, railY);
        painter.drawText(labelPos, QString("Mid Rail (%1 sections)").arg(m_data.postPositions.size() - 1));
    }
    
    // Dimensions
    double dimX = firstPost - 12;
    
    // Overall height
    drawArrowDimension(painter, dimX, 0, dimX, m_data.railHeightIn,
                      QString("H=%1\"").arg(m_data.railHeightIn, 0, 'f', 1), false);
    
    // Mid rail height
    if (m_data.midRailEnabled) {
        double dimX2 = firstPost - 6;
        drawArrowDimension(painter, dimX2, 0, dimX2, m_data.midRailHeightIn,
                          QString("%1\"").arg(m_data.midRailHeightIn, 0, 'f', 1), false);
    }
    
    // Post spacing (along bottom)
    if (m_data.postPositions.size() >= 2) {
        double x1 = m_data.postPositions[0];
        double x2 = m_data.postPositions[1];
        double spacing = x2 - x1;
        drawArrowDimension(painter, x1, -10, x2, -10,
                          QString("%1\"").arg(spacing, 0, 'f', 1), true);
    }
}

void HandrailPreviewWidget::drawArrowDimension(QPainter& painter, double x1, double y1, 
                                                double x2, double y2, const QString& text, 
                                                bool horizontal)
{
    painter.setPen(QPen(m_dimensionColor, 1));
    
    QPointF p1 = toScreen(x1, y1);
    QPointF p2 = toScreen(x2, y2);
    
    // Dimension line
    painter.drawLine(p1, p2);
    
    // Arrow heads
    double arrowLen = 8;
    double arrowAngle = 0.4;
    
    if (horizontal) {
        // Left arrow
        painter.drawLine(p1.x(), p1.y(), p1.x() + arrowLen, p1.y() - arrowLen * arrowAngle);
        painter.drawLine(p1.x(), p1.y(), p1.x() + arrowLen, p1.y() + arrowLen * arrowAngle);
        // Right arrow
        painter.drawLine(p2.x(), p2.y(), p2.x() - arrowLen, p2.y() - arrowLen * arrowAngle);
        painter.drawLine(p2.x(), p2.y(), p2.x() - arrowLen, p2.y() + arrowLen * arrowAngle);
        
        // Extension lines
        painter.drawLine(p1.x(), p1.y() - 4, p1.x(), p1.y() + 4);
        painter.drawLine(p2.x(), p2.y() - 4, p2.x(), p2.y() + 4);
    } else {
        // Top arrow
        painter.drawLine(p1.x(), p1.y(), p1.x() - arrowLen * arrowAngle, p1.y() + arrowLen);
        painter.drawLine(p1.x(), p1.y(), p1.x() + arrowLen * arrowAngle, p1.y() + arrowLen);
        // Bottom arrow
        painter.drawLine(p2.x(), p2.y(), p2.x() - arrowLen * arrowAngle, p2.y() - arrowLen);
        painter.drawLine(p2.x(), p2.y(), p2.x() + arrowLen * arrowAngle, p2.y() - arrowLen);
        
        // Extension lines
        painter.drawLine(p1.x() - 4, p1.y(), p1.x() + 4, p1.y());
        painter.drawLine(p2.x() - 4, p2.y(), p2.x() + 4, p2.y());
    }
    
    // Text with background
    QFont dimFont = painter.font();
    dimFont.setPointSize(9);
    dimFont.setBold(true);
    painter.setFont(dimFont);
    
    QFontMetrics fm(dimFont);
    QPointF midpoint((p1.x() + p2.x()) / 2, (p1.y() + p2.y()) / 2);
    
    QRect textRect = fm.boundingRect(text);
    
    if (horizontal) {
        QRectF bgRect(midpoint.x() - textRect.width() / 2 - 3, 
                      midpoint.y() - textRect.height() - 2,
                      textRect.width() + 6, textRect.height() + 2);
        painter.fillRect(bgRect, QColor(255, 255, 255, 220));
        painter.drawText(midpoint.x() - fm.horizontalAdvance(text) / 2, 
                         midpoint.y() - 4, text);
    } else {
        painter.save();
        painter.translate(midpoint);
        painter.rotate(-90);
        QRectF bgRect(-textRect.width() / 2 - 3, -textRect.height() - 2,
                      textRect.width() + 6, textRect.height() + 2);
        painter.fillRect(bgRect, QColor(255, 255, 255, 220));
        painter.drawText(-fm.horizontalAdvance(text) / 2, -4, text);
        painter.restore();
    }
}

void HandrailPreviewWidget::drawDimensionLine(QPainter& painter, double x1, double y1, 
                                               double x2, double y2, const QString& text, 
                                               bool horizontal, bool outside)
{
    // Simple dimension with ticks
    drawArrowDimension(painter, x1, y1, x2, y2, text, horizontal);
}

void HandrailPreviewWidget::drawPost(QPainter& painter, double x, double y, 
                                      double w, double h, int index, bool selected)
{
    // Implementation moved inline to drawPlanView/drawElevationView for more control
}

void HandrailPreviewWidget::drawRail(QPainter& painter, double x1, double x2, double y,
                                      const QColor& color, const QString& label, bool selected)
{
    // Implementation moved inline
}

void HandrailPreviewWidget::drawPicket(QPainter& painter, double x, double yBottom, 
                                        double yTop, double w, int index, bool selected)
{
    // Implementation moved inline
}

void HandrailPreviewWidget::drawBasePlate(QPainter& painter, double x, double y, 
                                           double size, bool selected)
{
    // Implementation moved inline
}

void HandrailPreviewWidget::updateCache()
{
    // Currently not using cache - direct rendering for simplicity
    // Can be implemented if performance becomes an issue
    m_cacheValid = true;
}
