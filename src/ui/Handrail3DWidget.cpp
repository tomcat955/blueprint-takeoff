#include "Handrail3DWidget.h"
#include "HandrailPreviewWidget.h"  // For HandrailPreviewData
#include "CopeSolver.h"             // For canonical cope calculations
#include <QPainterPath>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QtMath>
#include <algorithm>

Handrail3DWidget::Handrail3DWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(300, 250);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    
    resetView();
}

void Handrail3DWidget::setData(const HandrailPreviewData& data)
{
    m_data = data;
    
    // Center the model
    m_center = QVector3D(data.runLengthIn / 2, 0, data.railHeightIn / 2);
    
    updateMatrices();
    update();
}

void Handrail3DWidget::setProjectionMode(ProjectionMode mode)
{
    m_projectionMode = mode;
    updateMatrices();
    update();
    emit viewChanged();
}

void Handrail3DWidget::resetView()
{
    m_rotationX = 25;   // Positive to look down at model from above
    m_rotationY = -35;  // Rotate to show front-left corner
    m_zoom = 1.0;
    m_panOffset = QPointF(0, 0);  // Reset pan
    updateMatrices();
    update();
    emit viewChanged();
}

void Handrail3DWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateMatrices();
}

void Handrail3DWidget::wheelEvent(QWheelEvent* event)
{
    double factor = (event->angleDelta().y() > 0) ? 1.1 : 0.9;
    m_zoom = qBound(m_minZoom, m_zoom * factor, m_maxZoom);
    updateMatrices();
    update();
    emit viewChanged();
    event->accept();
}

void Handrail3DWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_isRotating = true;
        m_isPanning = false;
        m_lastMousePos = event->pos();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
    } else if (event->button() == Qt::RightButton || event->button() == Qt::MiddleButton) {
        m_isPanning = true;
        m_isRotating = false;
        m_lastMousePos = event->pos();
        setCursor(Qt::SizeAllCursor);
        event->accept();
    }
}

void Handrail3DWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_isRotating) {
        QPoint delta = event->pos() - m_lastMousePos;
        m_rotationY += delta.x() * 0.5;
        m_rotationX += delta.y() * 0.5;
        
        // Clamp pitch to avoid flipping
        m_rotationX = qBound(-89.0, m_rotationX, 89.0);
        
        m_lastMousePos = event->pos();
        updateMatrices();
        update();
        emit viewChanged();
    } else if (m_isPanning) {
        QPoint delta = event->pos() - m_lastMousePos;
        m_panOffset += QPointF(delta.x(), delta.y());
        
        m_lastMousePos = event->pos();
        update();
        emit viewChanged();
    }
}

void Handrail3DWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_isRotating || m_isPanning) {
        m_isRotating = false;
        m_isPanning = false;
        setCursor(Qt::ArrowCursor);
        event->accept();
    }
}

void Handrail3DWidget::updateMatrices()
{
    m_modelMatrix.setToIdentity();
    m_viewMatrix.setToIdentity();
    m_projMatrix.setToIdentity();
    
    // Model: translate to center
    m_modelMatrix.translate(-m_center);
    
    // View: rotate around origin
    m_viewMatrix.rotate(m_rotationX, 1, 0, 0);
    m_viewMatrix.rotate(m_rotationY, 0, 0, 1);
    
    // Scale based on zoom and widget size
    double scale = m_zoom * std::min(width(), height()) / std::max(m_data.runLengthIn, m_data.railHeightIn + 20);
    m_viewMatrix.scale(scale, -scale, scale);  // Flip Y for screen coords
}

QVector3D Handrail3DWidget::transform(const QVector3D& point) const
{
    QVector4D p(point, 1.0f);
    p = m_viewMatrix * m_modelMatrix * p;
    return p.toVector3D();
}

QPointF Handrail3DWidget::project(const QVector3D& point) const
{
    QVector3D t = transform(point);
    
    // Simple parallel projection (orthographic-ish) with pan offset
    double x = t.x() + width() / 2 + m_panOffset.x();
    double y = t.y() + height() / 2 + m_panOffset.y();
    
    return QPointF(x, y);
}

double Handrail3DWidget::getDepth(const QVector3D& point) const
{
    QVector3D t = transform(point);
    return t.z();
}

QColor Handrail3DWidget::shadeColor(const QColor& base, const QVector3D& normal) const
{
    // Transform normal by view rotation
    QVector3D transformedNormal = m_viewMatrix.mapVector(normal).normalized();
    
    // Metallic shading with specular highlights
    float ambient = 0.35f;
    float diffuse = qMax(0.0f, QVector3D::dotProduct(transformedNormal, m_lightDir));
    
    // Add specular component for metallic look
    QVector3D viewDir(0, 0, 1);  // View direction (looking at screen)
    QVector3D halfDir = (m_lightDir + viewDir).normalized();
    float specular = qPow(qMax(0.0f, QVector3D::dotProduct(transformedNormal, halfDir)), 16.0f);
    
    float factor = ambient + diffuse * 0.5f + specular * 0.3f;
    
    // Add slight blue tint for galvanized steel look
    int r = qBound(0, static_cast<int>(base.red() * factor), 255);
    int g = qBound(0, static_cast<int>(base.green() * factor), 255);
    int b = qBound(0, static_cast<int>(base.blue() * factor + specular * 20), 255);
    
    return QColor(r, g, b);
}

void Handrail3DWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    
    // Background gradient
    QLinearGradient grad(0, 0, 0, height());
    grad.setColorAt(0, QColor(200, 210, 220));
    grad.setColorAt(1, QColor(240, 245, 250));
    painter.fillRect(rect(), grad);
    
    if (m_data.postPositions.empty()) {
        painter.setPen(QColor(150, 150, 150));
        painter.drawText(rect(), Qt::AlignCenter, "No data to display");
        return;
    }
    
    // Draw ground
    drawGround(painter);
    
    // Collect all drawable elements with depths for sorting
    struct DrawElement {
        enum Type { Ground, BasePlate, Post, Picket, Rail };
        Type type;
        int index;
        double depth;
        double x;
        double height;
        double size;
        QColor color;
        bool isEndPost = false;  // For posts: true if first or last
    };
    std::vector<DrawElement> elements;
    
    double firstPost = m_data.postPositions.front();
    double lastPost = m_data.postPositions.back();
    
    // Add posts
    for (size_t i = 0; i < m_data.postPositions.size(); i++) {
        double x = m_data.postPositions[i];
        DrawElement e;
        e.type = DrawElement::Post;
        e.index = static_cast<int>(i);
        e.x = x;
        e.height = m_data.railHeightIn;
        e.size = m_data.postWidth;
        e.depth = getDepth(QVector3D(x, 0, m_data.railHeightIn / 2));
        // Mark first and last posts as end posts
        e.isEndPost = (i == 0 || i == m_data.postPositions.size() - 1);
        elements.push_back(e);
        
        // Base plates
        if (m_data.basePlatesEnabled) {
            DrawElement bp;
            bp.type = DrawElement::BasePlate;
            bp.index = static_cast<int>(i);
            bp.x = x;
            bp.size = m_data.postWidth * 1.5;
            bp.depth = getDepth(QVector3D(x, 0, 0)) - 0.1;
            elements.push_back(bp);
        }
    }
    
    // Add pickets
    if (m_data.picketsEnabled && m_data.picketCount > 0) {
        double railSpan = lastPost - firstPost;
        double spacing = railSpan / (m_data.picketCount + 1);
        
        for (int i = 1; i <= m_data.picketCount; i++) {
            double px = firstPost + i * spacing;
            DrawElement e;
            e.type = DrawElement::Picket;
            e.index = i - 1;
            e.x = px;
            e.height = m_data.railHeightIn - 2;
            e.size = m_data.picketWidth;
            e.depth = getDepth(QVector3D(px, 0, m_data.railHeightIn / 2));
            elements.push_back(e);
        }
    }
    
    // Sort by depth (furthest first)
    std::sort(elements.begin(), elements.end(), [](const DrawElement& a, const DrawElement& b) {
        return a.depth > b.depth;
    });
    
    // Draw elements back to front
    for (const auto& e : elements) {
        switch (e.type) {
            case DrawElement::Post:
                drawPost3D(painter, e.x, e.height, e.size, e.isEndPost);
                break;
            case DrawElement::Picket:
                drawPicket3D(painter, e.x, e.height, 1, e.size);
                break;
            case DrawElement::BasePlate:
                drawBasePlate3D(painter, e.x, e.size, 0.5);
                break;
            default:
                break;
        }
    }
    
    // Draw rails (on top)
    // ALL rail sections are SEPARATE parts
    
    // Top rail - runs continuously, posts cope UP to it
    if (m_data.topRailEnabled && m_data.postPositions.size() >= 2) {
        double topRailDia = m_data.topRailDiameter > 0 ? m_data.topRailDiameter : 1.9;
        double topRailRadius = topRailDia / 2;
        
        // Draw continuous top rail from first to last post
        drawRail3D(painter, firstPost, lastPost, m_data.railHeightIn, topRailDia, m_topRailColor);
        
        // Draw 45° mitered end caps at start and end
        drawEndCap3D(painter, firstPost, m_data.railHeightIn, topRailRadius, m_topRailColor, true);   // Left end
        drawEndCap3D(painter, lastPost, m_data.railHeightIn, topRailRadius, m_topRailColor, false);  // Right end
    }
    
    // Mid rail - each section between posts is a separate piece (coped to fit)
    if (m_data.midRailEnabled && m_data.postPositions.size() >= 2) {
        double midRailDia = m_data.midRailDiameter > 0 ? m_data.midRailDiameter : 1.66;
        double midRailRadius = midRailDia / 2;
        double postRadius = m_data.postWidth / 2;
        
        // Draw each section between adjacent posts
        for (size_t i = 0; i < m_data.postPositions.size() - 1; i++) {
            double postX1 = m_data.postPositions[i];
            double postX2 = m_data.postPositions[i + 1];
            double x1 = postX1 + postRadius * 0.8;     // Start just inside post edge
            double x2 = postX2 - postRadius * 0.8;     // End just inside next post
            
            // Alternate slightly darker shade for visual distinction
            QColor sectionColor = (i % 2 == 0) ? m_midRailColor : m_midRailColor.darker(105);
            drawRail3D(painter, x1, x2, m_data.midRailHeightIn, midRailDia, sectionColor);
            
            // Draw cope cuts at each end (fishmouth profile)
            // The cope wraps around the post cylinder
            drawCope3D(painter, x1, m_data.midRailHeightIn, midRailRadius, postRadius, sectionColor, true);   // Left cope
            drawCope3D(painter, x2, m_data.midRailHeightIn, midRailRadius, postRadius, sectionColor, false);  // Right cope
        }
    }
    
    // Title and info
    painter.setPen(QColor(80, 80, 80));
    QFont font = painter.font();
    font.setBold(true);
    font.setPointSize(11);
    painter.setFont(font);
    painter.drawText(12, 22, "3D PREVIEW");
    
    font.setPointSize(8);
    font.setBold(false);
    painter.setFont(font);
    painter.setPen(QColor(120, 120, 120));
    painter.drawText(12, 36, QString("Left-drag: rotate | Right-drag: pan | Scroll: zoom"));
    
    // Projection mode indicator
    QString projText;
    switch (m_projectionMode) {
        case Perspective: projText = "Perspective"; break;
        case Orthographic: projText = "Orthographic"; break;
        case Isometric: projText = "Isometric"; break;
    }
    painter.drawText(width() - 80, 22, projText);
    
    // Draw collision warnings if any
    drawCollisionWarnings(painter);
    
    // Draw debug overlay if enabled
    drawDebugOverlay(painter);
}

void Handrail3DWidget::drawGround(QPainter& painter)
{
    // Ground plane (extend beyond the handrail)
    double margin = 20;
    double x1 = -margin;
    double x2 = m_data.runLengthIn + margin;
    double y1 = -20;
    double y2 = 20;
    
    QVector3D corners[4] = {
        QVector3D(x1, y1, 0),
        QVector3D(x2, y1, 0),
        QVector3D(x2, y2, 0),
        QVector3D(x1, y2, 0)
    };
    
    QPolygonF poly;
    for (int i = 0; i < 4; i++) {
        poly << project(corners[i]);
    }
    
    // Ground gradient
    QColor groundTop = shadeColor(m_groundColor, QVector3D(0, 0, 1));
    painter.setPen(Qt::NoPen);
    painter.setBrush(groundTop);
    painter.drawPolygon(poly);
    
    // Grid lines
    painter.setPen(QPen(m_groundColor.darker(110), 0.5));
    double gridSpacing = 12;  // 1 foot
    for (double x = 0; x <= m_data.runLengthIn; x += gridSpacing) {
        QPointF p1 = project(QVector3D(x, y1, 0));
        QPointF p2 = project(QVector3D(x, y2, 0));
        painter.drawLine(p1, p2);
    }
    for (double y = y1; y <= y2; y += gridSpacing) {
        QPointF p1 = project(QVector3D(x1, y, 0));
        QPointF p2 = project(QVector3D(x2, y, 0));
        painter.drawLine(p1, p2);
    }
}

void Handrail3DWidget::drawPost3D(QPainter& painter, double x, double h, double w, bool isEndPost)
{
    double postRadius = w / 2;
    const int segments = 12;
    double topRailRadius = m_data.topRailDiameter > 0 ? m_data.topRailDiameter / 2 : 0.95;
    
    // For interior posts with top rail: post body stops below rail to allow for cope
    // For end posts: post goes up to rail height with flat top
    double postTopZ;
    if (!isEndPost && m_data.topRailEnabled) {
        // Interior post - stops below rail centerline for cope
        postTopZ = h - topRailRadius;
    } else {
        // End post - full height with flat top
        postTopZ = h;
    }
    
    // Generate cylinder vertices
    std::vector<QVector3D> bottomCircle, topCircle;
    for (int i = 0; i < segments; i++) {
        double angle = 2.0 * M_PI * i / segments;
        double dx = postRadius * cos(angle);
        double dy = postRadius * sin(angle);
        bottomCircle.push_back(QVector3D(x + dx, dy, 0));
        topCircle.push_back(QVector3D(x + dx, dy, postTopZ));
    }
    
    // Collect faces with depths for sorting
    struct CylinderFace {
        QPolygonF poly;
        QColor color;
        double depth;
    };
    std::vector<CylinderFace> faces;
    
    // Side faces (quads between segments)
    for (int i = 0; i < segments; i++) {
        int next = (i + 1) % segments;
        
        QPolygonF quad;
        quad << project(bottomCircle[i]) << project(bottomCircle[next])
             << project(topCircle[next]) << project(topCircle[i]);
        
        double angle = 2.0 * M_PI * (i + 0.5) / segments;
        QVector3D normal(cos(angle), sin(angle), 0);
        QVector3D faceCenter = (bottomCircle[i] + topCircle[next]) * 0.5f;
        
        CylinderFace face;
        face.poly = quad;
        face.color = shadeColor(m_postColor, normal);
        face.depth = getDepth(faceCenter);
        faces.push_back(face);
    }
    
    // Sort by depth (back to front)
    std::sort(faces.begin(), faces.end(), [](const CylinderFace& a, const CylinderFace& b) {
        return a.depth > b.depth;
    });
    
    // Draw post body faces
    for (const auto& face : faces) {
        painter.setPen(QPen(m_postColor.darker(120), 0.3));
        painter.setBrush(face.color);
        painter.drawPolygon(face.poly);
    }
    
    // Draw top of post
    if (!isEndPost && m_data.topRailEnabled) {
        // Interior post: draw cope (saddle) wrapping up around top rail
        drawPostTopCope3D(painter, x, postTopZ, postRadius, topRailRadius, m_postColor);
    } else {
        // End post: flat top cap
        QPolygonF topCap;
        for (int i = 0; i < segments; i++) {
            topCap << project(topCircle[i]);
        }
        painter.setPen(QPen(m_postColor.darker(120), 0.3));
        painter.setBrush(shadeColor(m_postColor, QVector3D(0, 0, 1)));
        painter.drawPolygon(topCap);
    }
    
    // Add highlight for metallic look
    QVector3D topCenter(x, 0, postTopZ);
    QPointF centerProj = project(topCenter);
    QRadialGradient highlight(centerProj, postRadius * 2);
    highlight.setColorAt(0, QColor(255, 255, 255, 60));
    highlight.setColorAt(1, QColor(255, 255, 255, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(highlight);
    painter.drawEllipse(centerProj, postRadius * 1.5, postRadius * 1.5);
}

void Handrail3DWidget::drawRail3D(QPainter& painter, double x1, double x2, double z, double radius, const QColor& color)
{
    // Draw horizontal pipe rail as a cylinder
    const int segments = 10;  // Segments around the pipe circumference
    double r = radius / 2;    // Actual pipe radius
    
    // Generate circles at each end of the pipe
    std::vector<QVector3D> leftCircle, rightCircle;
    for (int i = 0; i < segments; i++) {
        double angle = 2.0 * M_PI * i / segments;
        double dy = r * cos(angle);
        double dz = r * sin(angle);
        leftCircle.push_back(QVector3D(x1, dy, z + dz));
        rightCircle.push_back(QVector3D(x2, dy, z + dz));
    }
    
    // Collect faces with depths for sorting
    struct PipeFace {
        QPolygonF poly;
        QColor faceColor;
        double depth;
    };
    std::vector<PipeFace> faces;
    
    // Side faces (quads along the pipe length)
    for (int i = 0; i < segments; i++) {
        int next = (i + 1) % segments;
        
        QPolygonF quad;
        quad << project(leftCircle[i]) << project(rightCircle[i])
             << project(rightCircle[next]) << project(leftCircle[next]);
        
        // Normal points outward from pipe center
        double angle = 2.0 * M_PI * (i + 0.5) / segments;
        QVector3D normal(0, cos(angle), sin(angle));
        
        // Face center for depth sorting
        QVector3D faceCenter = (leftCircle[i] + rightCircle[next]) * 0.5f;
        
        PipeFace face;
        face.poly = quad;
        face.faceColor = shadeColor(color, normal);
        face.depth = getDepth(faceCenter);
        faces.push_back(face);
    }
    
    // End caps (circles at pipe ends)
    // Left end cap
    QPolygonF leftCap;
    for (int i = 0; i < segments; i++) {
        leftCap << project(leftCircle[i]);
    }
    PipeFace leftFace;
    leftFace.poly = leftCap;
    leftFace.faceColor = shadeColor(color, QVector3D(-1, 0, 0));
    leftFace.depth = getDepth(QVector3D(x1, 0, z));
    faces.push_back(leftFace);
    
    // Right end cap
    QPolygonF rightCap;
    for (int i = 0; i < segments; i++) {
        rightCap << project(rightCircle[i]);
    }
    PipeFace rightFace;
    rightFace.poly = rightCap;
    rightFace.faceColor = shadeColor(color, QVector3D(1, 0, 0));
    rightFace.depth = getDepth(QVector3D(x2, 0, z));
    faces.push_back(rightFace);
    
    // Sort by depth (back to front)
    std::sort(faces.begin(), faces.end(), [](const PipeFace& a, const PipeFace& b) {
        return a.depth > b.depth;
    });
    
    // Draw faces
    for (const auto& face : faces) {
        painter.setPen(QPen(color.darker(110), 0.3));
        painter.setBrush(face.faceColor);
        painter.drawPolygon(face.poly);
    }
    
    // Add subtle highlight along the top of the pipe for metallic sheen
    QPointF p1 = project(QVector3D(x1, 0, z + r * 0.7));
    QPointF p2 = project(QVector3D(x2, 0, z + r * 0.7));
    QPen highlightPen(QColor(255, 255, 255, 80), 1.5);
    painter.setPen(highlightPen);
    painter.drawLine(p1, p2);
}

void Handrail3DWidget::drawPicket3D(QPainter& painter, double x, double zTop, double zBottom, double w)
{
    double hw = w / 2;
    
    // Thin rectangular bar for picket
    QVector3D corners[8] = {
        QVector3D(x - hw, -hw, zBottom),
        QVector3D(x + hw, -hw, zBottom),
        QVector3D(x + hw,  hw, zBottom),
        QVector3D(x - hw,  hw, zBottom),
        QVector3D(x - hw, -hw, zTop),
        QVector3D(x + hw, -hw, zTop),
        QVector3D(x + hw,  hw, zTop),
        QVector3D(x - hw,  hw, zTop),
    };
    
    // Draw only front and top faces for simplicity
    QPolygonF frontFace;
    frontFace << project(corners[0]) << project(corners[1]) 
              << project(corners[5]) << project(corners[4]);
    
    QColor faceColor = shadeColor(m_picketColor, QVector3D(0, -1, 0));
    painter.setPen(QPen(m_picketColor.darker(130), 0.3));
    painter.setBrush(faceColor);
    painter.drawPolygon(frontFace);
}

void Handrail3DWidget::drawBasePlate3D(QPainter& painter, double x, double size, double thickness)
{
    double hs = size / 2;
    
    QVector3D corners[8] = {
        QVector3D(x - hs, -hs, -thickness),
        QVector3D(x + hs, -hs, -thickness),
        QVector3D(x + hs,  hs, -thickness),
        QVector3D(x - hs,  hs, -thickness),
        QVector3D(x - hs, -hs, 0),
        QVector3D(x + hs, -hs, 0),
        QVector3D(x + hs,  hs, 0),
        QVector3D(x - hs,  hs, 0),
    };
    
    // Top face
    QPolygonF topFace;
    topFace << project(corners[4]) << project(corners[5])
            << project(corners[6]) << project(corners[7]);
    
    QColor faceColor = shadeColor(m_basePlateColor, QVector3D(0, 0, 1));
    painter.setPen(QPen(m_basePlateColor.darker(130), 0.5));
    painter.setBrush(faceColor);
    painter.drawPolygon(topFace);
}

void Handrail3DWidget::drawEndCap3D(QPainter& painter, double x, double z, double radius, const QColor& color, bool isLeft)
{
    // Draw a simple flat circular end cap on the rail
    const int segments = 12;
    Q_UNUSED(isLeft);
    
    std::vector<QPointF> capPoints;
    for (int i = 0; i <= segments; i++) {
        double angle = 2.0 * M_PI * i / segments;
        double dy = radius * cos(angle);
        double dz = radius * sin(angle);
        capPoints.push_back(project(QVector3D(x, dy, z + dz)));
    }
    
    // Draw the flat end cap
    painter.setPen(QPen(color.darker(130), 1.0));
    painter.setBrush(shadeColor(color.lighter(105), QVector3D(isLeft ? -1 : 1, 0, 0)));
    
    if (capPoints.size() >= 2) {
        QPolygonF capPoly;
        for (const auto& pt : capPoints) {
            capPoly << pt;
        }
        painter.drawPolygon(capPoly);
    }
}

void Handrail3DWidget::drawCope3D(QPainter& painter, double x, double z, double branchRadius, double postRadius, const QColor& color, bool facingLeft)
{
    // Mid-rail (horizontal) copes to post (vertical) using canonical geometry.
    //
    // COORDINATE SYSTEM:
    // - Mid-rail runs horizontally along X axis at height Z
    // - Post is vertical cylinder at X position (post center)
    // - Rail circumference is in the YZ plane (Y=cos, Z=sin relative to rail center)
    //
    // GEOMETRY (90-degree intersection):
    // - For point on rail circumference at angle t: ry = r*cos(t), rz = r*sin(t)
    // - Post surface at Y=ry: X = postCenterX ± sqrt(R² - ry²)
    // - Cope depth into rail = sqrt(R² - ry²)
    //
    // SADDLE SHAPE:
    // - DEEPEST at ry=0 (top/bottom of rail): depth = R (maximum cut)
    // - SHALLOWEST at ry=±r (sides of rail): depth = sqrt(R² - r²) (minimum cut)
    
    const int segments = 20;
    
    const double r = branchRadius;   // Rail radius (being cut)
    const double R = postRadius;     // Post radius (being wrapped around)
    
    // Validate geometry
    if (r >= R) {
        // Rail is too big to fit around post - draw error indicator
        QPointF center = project(QVector3D(x, 0, z));
        painter.setPen(QPen(Qt::red, 2));
        painter.setBrush(QColor(255, 0, 0, 100));
        painter.drawEllipse(center, 6, 6);
        return;
    }
    
    // Calculate cope surface points
    struct CopePoint {
        QVector3D pos;      // 3D position
        QVector3D normal;   // Surface normal for shading
    };
    std::vector<CopePoint> copeEdge;   // The cope curve (on post surface)
    std::vector<CopePoint> railEdge;   // The rail end (before cope)
    
    // Calculate the max depth first (at y=0, where depth = R)
    const double maxDepth = R;
    
    for (int i = 0; i <= segments; i++) {
        double t = 2.0 * M_PI * i / segments;
        
        // Position on rail circumference (in YZ plane, relative to rail center)
        double ry = r * cos(t);  // Y offset from rail center
        double rz = r * sin(t);  // Z offset from rail center
        
        // Calculate cope depth using canonical formula
        bool valid = false;
        double copeDepth = CopeSolver::calculate90DegCopeZ(R, ry, valid);
        if (!valid) copeDepth = 0;
        
        // Direction into the rail end (toward post)
        double dx = facingLeft ? -copeDepth : copeDepth;
        
        // Cope edge point (where rail surface meets post surface)
        CopePoint cp;
        cp.pos = QVector3D(x + dx, ry, z + rz);
        cp.normal = QVector3D(facingLeft ? -1 : 1, 0, 0);  // Points along rail axis
        copeEdge.push_back(cp);
        
        // Rail end point (outer edge of rail, no cope)
        CopePoint rp;
        rp.pos = QVector3D(x, ry, z + rz);
        rp.normal = QVector3D(facingLeft ? -1 : 1, cos(t), sin(t)).normalized();
        railEdge.push_back(rp);
    }
    
    // Draw the saddle surface as quads between railEdge and copeEdge
    for (size_t i = 0; i < copeEdge.size() - 1; i++) {
        QPolygonF quad;
        quad << project(railEdge[i].pos)
             << project(railEdge[i + 1].pos)
             << project(copeEdge[i + 1].pos)
             << project(copeEdge[i].pos);
        
        // Shading based on angle around the rail
        double t = 2.0 * M_PI * (i + 0.5) / segments;
        QVector3D avgNormal(facingLeft ? -0.5 : 0.5, cos(t) * 0.5, sin(t) * 0.5);
        
        painter.setPen(QPen(color.darker(120), 0.3));
        painter.setBrush(shadeColor(color.darker(108), avgNormal.normalized()));
        painter.drawPolygon(quad);
    }
    
    // Draw the cope edge curve with emphasis
    painter.setPen(QPen(color.darker(150), 1.5));
    for (size_t i = 0; i < copeEdge.size() - 1; i++) {
        painter.drawLine(project(copeEdge[i].pos), project(copeEdge[i + 1].pos));
    }
    
    // Draw radial lines at key points to show saddle shape
    painter.setPen(QPen(color.darker(135), 0.8));
    for (int i = 0; i <= segments; i += segments / 8) {
        if (i < static_cast<int>(railEdge.size())) {
            painter.drawLine(project(railEdge[i].pos), project(copeEdge[i].pos));
        }
    }
}

void Handrail3DWidget::drawPostTopCope3D(QPainter& painter, double x, double postTopZ,
                                          double postRadius, double railRadius, const QColor& color)
{
    // Draw cope (saddle cut) at top of interior post wrapping up around top rail.
    // The rail runs horizontally (X axis) at height h (railHeightIn).
    // The post is vertical (Z axis) at position x.
    // The cope curves up from postTopZ to wrap around the bottom of the rail.
    
    const int segments = 24;
    const double r_post = postRadius;
    const double r_rail = railRadius;
    
    // Rail center is at postTopZ + r_rail (rail sits on top of post body)
    const double railCenterZ = postTopZ + r_rail;
    
    // For each point around the post circumference, calculate where it meets the rail bottom
    struct CopePoint {
        QVector3D pos;
        QVector3D normal;
    };
    std::vector<CopePoint> copeEdge;
    std::vector<CopePoint> postEdge;
    
    for (int i = 0; i <= segments; i++) {
        double t = 2.0 * M_PI * i / segments;
        double px = r_post * cos(t);  // X offset on post (in post's local coords, mapped to world Y)
        double py = r_post * sin(t);  // Y offset on post
        
        // The cope height varies based on distance from rail centerline (in Y direction)
        // At py = 0 (front/back of post), the cope is highest
        // At py = ±r_post (sides of post), the cope is lowest
        
        // Formula: the rail bottom is at z = railCenterZ - sqrt(r_rail² - py²)
        // We need to find where post surface (radius r_post at angle t) meets this
        double insideRailSq = r_rail * r_rail - py * py;
        double copeZ;
        if (insideRailSq > 0 && std::abs(py) < r_rail) {
            // Point is under the rail - cope curves up
            copeZ = railCenterZ - std::sqrt(insideRailSq);
        } else {
            // Point is outside rail width - just stays at post top level
            copeZ = postTopZ;
        }
        
        // Ensure copeZ is at least postTopZ
        copeZ = std::max(copeZ, postTopZ);
        
        CopePoint cp;
        cp.pos = QVector3D(x + px, py, copeZ);
        cp.normal = QVector3D(cos(t) * 0.5, sin(t) * 0.5, 0.707).normalized();
        copeEdge.push_back(cp);
        
        CopePoint pp;
        pp.pos = QVector3D(x + px, py, postTopZ);
        pp.normal = QVector3D(cos(t), sin(t), 0);
        postEdge.push_back(pp);
    }
    
    // Draw the saddle surface (quads from post edge to cope edge)
    for (size_t i = 0; i < copeEdge.size() - 1; i++) {
        QPolygonF quad;
        quad << project(postEdge[i].pos)
             << project(postEdge[i + 1].pos)
             << project(copeEdge[i + 1].pos)
             << project(copeEdge[i].pos);
        
        QVector3D avgNormal = (copeEdge[i].normal + copeEdge[i + 1].normal).normalized();
        painter.setPen(QPen(color.darker(130), 0.5));
        painter.setBrush(shadeColor(color.darker(105), avgNormal));
        painter.drawPolygon(quad);
    }
    
    // Draw the cope edge curve with emphasis
    painter.setPen(QPen(color.darker(150), 1.5));
    for (size_t i = 0; i < copeEdge.size() - 1; i++) {
        painter.drawLine(project(copeEdge[i].pos), project(copeEdge[i + 1].pos));
    }
}

void Handrail3DWidget::drawLine3D(QPainter& painter, const QVector3D& p1, const QVector3D& p2, const QPen& pen)
{
    painter.setPen(pen);
    painter.drawLine(project(p1), project(p2));
}

void Handrail3DWidget::fillQuad(QPainter& painter, const QVector3D& p1, const QVector3D& p2,
                                 const QVector3D& p3, const QVector3D& p4, const QColor& color)
{
    QPolygonF poly;
    poly << project(p1) << project(p2) << project(p3) << project(p4);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPolygon(poly);
}

void Handrail3DWidget::drawCube(QPainter& painter, const QVector3D& center, const QVector3D& size, const QColor& color)
{
    // Not used but available for future
}

std::vector<Handrail3DWidget::CollisionInfo> Handrail3DWidget::checkCollisions() const
{
    std::vector<CollisionInfo> collisions;
    
    if (m_data.postPositions.empty()) {
        return collisions;
    }
    
    double topRailRadius = m_data.topRailDiameter > 0 ? m_data.topRailDiameter / 2 : 0.95;
    double midRailRadius = m_data.midRailDiameter > 0 ? m_data.midRailDiameter / 2 : 0.83;
    double postRadius = m_data.postWidth / 2;
    
    // Check 1: Post vs rail - both configurations are now valid:
    // - Post < Rail: Post copes up to rail (traditional)
    // - Post > Rail: Rail copes around post top (heavy construction like S-463)
    // Only warn if sizes are VERY different (more than 3x ratio)
    if (m_data.topRailEnabled) {
        double ratio = postRadius / topRailRadius;
        if (ratio > 3.0 || ratio < 0.33) {
            CollisionInfo info;
            info.hasCollision = true;
            info.description = QString("Unusual size ratio - Post OD (%1\") vs Rail OD (%2\")")
                                .arg(m_data.postWidth, 0, 'f', 2)
                                .arg(m_data.topRailDiameter, 0, 'f', 2);
            info.location = QVector3D(m_data.postPositions[0], 0, m_data.railHeightIn);
            collisions.push_back(info);
        }
    }
    
    // Check 2: Mid-rail to post clearance
    if (m_data.midRailEnabled && midRailRadius > postRadius) {
        CollisionInfo info;
        info.hasCollision = true;
        info.description = QString("Mid Rail OD (%1\") > Post OD (%2\") - cope interference")
                            .arg(m_data.midRailDiameter, 0, 'f', 2)
                            .arg(m_data.postWidth, 0, 'f', 2);
        info.location = QVector3D(m_data.postPositions[0], 0, m_data.midRailHeightIn);
        collisions.push_back(info);
    }
    
    // Check 3: Top rail vs mid rail vertical clearance at posts
    if (m_data.topRailEnabled && m_data.midRailEnabled) {
        double topRailBottom = m_data.railHeightIn - topRailRadius;
        double midRailTop = m_data.midRailHeightIn + midRailRadius;
        
        if (midRailTop > topRailBottom) {
            CollisionInfo info;
            info.hasCollision = true;
            info.description = QString("Rails overlap vertically: mid rail top (%1\") > top rail bottom (%2\")")
                                .arg(midRailTop, 0, 'f', 2)
                                .arg(topRailBottom, 0, 'f', 2);
            info.location = QVector3D(m_data.postPositions[0], 0, (topRailBottom + midRailTop) / 2);
            collisions.push_back(info);
        }
    }
    
    // Check 4: Post spacing - minimum clearance between posts
    for (size_t i = 1; i < m_data.postPositions.size(); i++) {
        double spacing = m_data.postPositions[i] - m_data.postPositions[i-1];
        double minSpacing = postRadius * 4;  // At least 2 post diameters apart
        
        if (spacing < minSpacing) {
            CollisionInfo info;
            info.hasCollision = true;
            info.description = QString("Posts %1-%2 too close: %3\" (min %4\")")
                                .arg(i).arg(i+1)
                                .arg(spacing, 0, 'f', 2)
                                .arg(minSpacing, 0, 'f', 2);
            info.location = QVector3D((m_data.postPositions[i] + m_data.postPositions[i-1]) / 2, 
                                       0, m_data.railHeightIn / 2);
            collisions.push_back(info);
        }
    }
    
    return collisions;
}

void Handrail3DWidget::drawCollisionWarnings(QPainter& painter)
{
    auto collisions = checkCollisions();
    
    if (collisions.empty()) {
        return;
    }
    
    // Draw warning indicators at collision locations
    QPen warningPen(QColor(255, 80, 80), 2);
    QBrush warningBrush(QColor(255, 80, 80, 100));
    
    for (const auto& collision : collisions) {
        QPointF screenPos = project(collision.location);
        
        // Draw warning circle
        painter.setPen(warningPen);
        painter.setBrush(warningBrush);
        painter.drawEllipse(screenPos, 12, 12);
        
        // Draw exclamation mark
        painter.setPen(QPen(Qt::white, 2));
        QFont font = painter.font();
        font.setBold(true);
        font.setPointSize(10);
        painter.setFont(font);
        painter.drawText(QRectF(screenPos.x() - 10, screenPos.y() - 10, 20, 20), 
                         Qt::AlignCenter, "!");
    }
    
    // Draw collision summary in corner
    painter.setPen(QColor(200, 60, 60));
    QFont summaryFont = painter.font();
    summaryFont.setPointSize(9);
    summaryFont.setBold(true);
    painter.setFont(summaryFont);
    
    int y = height() - 20 - (collisions.size() * 16);
    painter.drawText(12, y, QString("COLLISIONS DETECTED: %1").arg(collisions.size()));
    
    summaryFont.setBold(false);
    painter.setFont(summaryFont);
    painter.setPen(QColor(180, 60, 60));
    
    for (const auto& collision : collisions) {
        y += 16;
        painter.drawText(12, y, collision.description);
    }
}

void Handrail3DWidget::drawDebugOverlay(QPainter& painter)
{
    if (!m_debugMode || m_data.postPositions.empty()) {
        return;
    }
    
    double topRailRadius = m_data.topRailDiameter > 0 ? m_data.topRailDiameter / 2 : 0.95;
    double midRailRadius = m_data.midRailDiameter > 0 ? m_data.midRailDiameter / 2 : 0.83;
    double postRadius = m_data.postWidth / 2;
    double firstPost = m_data.postPositions.front();
    double lastPost = m_data.postPositions.back();
    
    // Draw top rail centerline
    if (m_data.topRailEnabled) {
        drawRailCenterline(painter, firstPost - 5, lastPost + 5, m_data.railHeightIn);
    }
    
    // Draw mid rail centerline  
    if (m_data.midRailEnabled) {
        drawRailCenterline(painter, firstPost, lastPost, m_data.midRailHeightIn);
    }
    
    // Draw ghost cylinders at first post for verification
    if (m_data.postPositions.size() > 0) {
        double x = m_data.postPositions[0];
        
        // Ghost of top rail at post location
        if (m_data.topRailEnabled) {
            drawGhostCylinder(painter, QVector3D(x, 0, m_data.railHeightIn), 
                             topRailRadius, postRadius * 3, true, QColor(100, 200, 100, 80));
        }
        
        // Ghost of post at top
        drawGhostCylinder(painter, QVector3D(x, 0, m_data.railHeightIn - topRailRadius), 
                         postRadius, topRailRadius * 2, false, QColor(100, 100, 200, 80));
    }
    
    // Draw cope verification points
    drawCopeVerificationPoints(painter);
    
    // Draw debug info text
    painter.setPen(QColor(100, 180, 100));
    QFont debugFont = painter.font();
    debugFont.setPointSize(8);
    painter.setFont(debugFont);
    
    int y = 50;
    painter.drawText(12, y, "DEBUG MODE");
    y += 14;
    painter.drawText(12, y, QString("Post R: %1\"  Rail R: %2\"").arg(postRadius, 0, 'f', 3).arg(topRailRadius, 0, 'f', 3));
    y += 14;
    painter.drawText(12, y, QString("Rail center Z: %1\"").arg(m_data.railHeightIn, 0, 'f', 2));
    y += 14;
    painter.drawText(12, y, QString("Post top Z: %1\"").arg(m_data.railHeightIn - topRailRadius, 0, 'f', 2));
    y += 14;
    
    // Cope geometry info
    if (postRadius < topRailRadius) {
        double copeMinZ = m_data.railHeightIn - topRailRadius;
        double copeMaxZ = m_data.railHeightIn - sqrt(topRailRadius * topRailRadius - postRadius * postRadius);
        painter.drawText(12, y, QString("Cope Z range: %1\" to %2\"").arg(copeMinZ, 0, 'f', 2).arg(copeMaxZ, 0, 'f', 2));
        y += 14;
        painter.drawText(12, y, QString("Cope height: %1\"").arg(copeMaxZ - copeMinZ, 0, 'f', 3));
    } else {
        painter.setPen(QColor(255, 100, 100));
        painter.drawText(12, y, "INVALID: Post too big for cope!");
    }
}

void Handrail3DWidget::drawRailCenterline(QPainter& painter, double x1, double x2, double z)
{
    // Draw a dashed line showing the rail centerline
    QPen centerPen(QColor(100, 200, 100), 1.5, Qt::DashLine);
    painter.setPen(centerPen);
    
    QPointF p1 = project(QVector3D(x1, 0, z));
    QPointF p2 = project(QVector3D(x2, 0, z));
    painter.drawLine(p1, p2);
    
    // Draw small markers at the ends
    painter.setBrush(QColor(100, 200, 100));
    painter.drawEllipse(p1, 3, 3);
    painter.drawEllipse(p2, 3, 3);
}

void Handrail3DWidget::drawGhostCylinder(QPainter& painter, const QVector3D& center, double radius, 
                                          double length, bool horizontal, const QColor& color)
{
    // Draw a semi-transparent cylinder outline for debugging
    const int segments = 12;
    QPen ghostPen(color.darker(120), 1, Qt::DotLine);
    painter.setPen(ghostPen);
    painter.setBrush(Qt::NoBrush);
    
    if (horizontal) {
        // Cylinder along X axis
        // Draw circles at ends
        std::vector<QPointF> leftCircle, rightCircle;
        for (int i = 0; i <= segments; i++) {
            double angle = 2.0 * M_PI * i / segments;
            double dy = radius * cos(angle);
            double dz = radius * sin(angle);
            leftCircle.push_back(project(QVector3D(center.x() - length/2, center.y() + dy, center.z() + dz)));
            rightCircle.push_back(project(QVector3D(center.x() + length/2, center.y() + dy, center.z() + dz)));
        }
        
        // Draw end circles
        for (size_t i = 0; i < leftCircle.size() - 1; i++) {
            painter.drawLine(leftCircle[i], leftCircle[i + 1]);
            painter.drawLine(rightCircle[i], rightCircle[i + 1]);
        }
        
        // Draw connecting lines at top and bottom
        painter.drawLine(leftCircle[0], rightCircle[0]);
        painter.drawLine(leftCircle[segments/2], rightCircle[segments/2]);
    } else {
        // Cylinder along Z axis (vertical)
        std::vector<QPointF> bottomCircle, topCircle;
        for (int i = 0; i <= segments; i++) {
            double angle = 2.0 * M_PI * i / segments;
            double dx = radius * cos(angle);
            double dy = radius * sin(angle);
            bottomCircle.push_back(project(QVector3D(center.x() + dx, center.y() + dy, center.z())));
            topCircle.push_back(project(QVector3D(center.x() + dx, center.y() + dy, center.z() + length)));
        }
        
        // Draw circles
        for (size_t i = 0; i < bottomCircle.size() - 1; i++) {
            painter.drawLine(bottomCircle[i], bottomCircle[i + 1]);
            painter.drawLine(topCircle[i], topCircle[i + 1]);
        }
        
        // Draw vertical lines at front and back
        painter.drawLine(bottomCircle[0], topCircle[0]);
        painter.drawLine(bottomCircle[segments/2], topCircle[segments/2]);
    }
}

void Handrail3DWidget::drawCopeVerificationPoints(QPainter& painter)
{
    if (m_data.postPositions.empty() || !m_data.topRailEnabled) {
        return;
    }
    
    double topRailRadius = m_data.topRailDiameter > 0 ? m_data.topRailDiameter / 2 : 0.95;
    double postRadius = m_data.postWidth / 2;
    
    if (postRadius >= topRailRadius) {
        return;  // Invalid geometry
    }
    
    // Draw verification points at first post only
    double x = m_data.postPositions[0];
    double railCenterZ = m_data.railHeightIn;
    
    // Points that should be exactly on both surfaces
    // These are at key angles around the post circumference
    QPen validPen(QColor(0, 255, 0), 1);
    painter.setPen(validPen);
    painter.setBrush(QColor(0, 255, 0, 150));
    
    const int checkPoints = 8;
    for (int i = 0; i < checkPoints; i++) {
        double t = 2.0 * M_PI * i / checkPoints;
        double px = postRadius * cos(t);
        double py = postRadius * sin(t);
        
        // Calculate cope Z
        bool valid = false;
        double copeHeight = CopeSolver::calculate90DegCopeZ(topRailRadius, py, valid);
        if (!valid) continue;
        
        double copeZ = railCenterZ - copeHeight;
        
        QVector3D copePoint(x + px, py, copeZ);
        QPointF screenPos = project(copePoint);
        
        // Draw small dot
        painter.drawEllipse(screenPos, 3, 3);
    }
    
    // Draw a line from post center to rail center at y=0 (reference line)
    painter.setPen(QPen(QColor(255, 255, 0), 1, Qt::DashDotLine));
    QPointF postTop = project(QVector3D(x, 0, railCenterZ - topRailRadius));
    QPointF railCenter = project(QVector3D(x, 0, railCenterZ));
    painter.drawLine(postTop, railCenter);
}

