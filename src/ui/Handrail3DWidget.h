#ifndef HANDRAIL3DWIDGET_H
#define HANDRAIL3DWIDGET_H

#include <QWidget>
#include <QPainter>
#include <QVector3D>
#include <QMatrix4x4>
#include <vector>

#include "HandrailPreviewWidget.h"  // For HandrailPreviewData

/**
 * @brief Widget for rendering 3D perspective view of handrail using QPainter.
 * 
 * Provides an isometric/perspective view of the handrail with:
 * - Mouse rotation (orbit around model)
 * - Mouse wheel zoom
 * - Simple shading for depth perception
 * - Toggle between orthographic and perspective projection
 */
class Handrail3DWidget : public QWidget
{
    Q_OBJECT

public:
    enum ProjectionMode {
        Perspective,
        Orthographic,
        Isometric
    };
    
    explicit Handrail3DWidget(QWidget* parent = nullptr);
    
    void setData(const HandrailPreviewData& data);
    void setProjectionMode(ProjectionMode mode);
    ProjectionMode projectionMode() const { return m_projectionMode; }
    
    void resetView();
    
    // Debug visualization
    void setDebugMode(bool enabled) { m_debugMode = enabled; update(); }
    bool debugMode() const { return m_debugMode; }

signals:
    void viewChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    // 3D to 2D projection
    QPointF project(const QVector3D& point) const;
    QVector3D transform(const QVector3D& point) const;
    double getDepth(const QVector3D& point) const;
    void updateMatrices();
    
    // Drawing helpers
    void drawGround(QPainter& painter);
    void drawPost3D(QPainter& painter, double x, double height, double width, bool isEndPost = false);
    void drawRail3D(QPainter& painter, double x1, double x2, double z, double diameter, const QColor& color);
    void drawEndCap3D(QPainter& painter, double x, double z, double radius, const QColor& color, bool isLeft);
    void drawCope3D(QPainter& painter, double x, double z, double branchRadius, double postRadius, const QColor& color, bool facingLeft);
    void drawPostTopCope3D(QPainter& painter, double x, double postTopZ, double postRadius, double railRadius, const QColor& color);
    void drawPicket3D(QPainter& painter, double x, double yTop, double yBottom, double width);
    void drawBasePlate3D(QPainter& painter, double x, double size, double thickness);
    void drawCube(QPainter& painter, const QVector3D& center, const QVector3D& size, const QColor& color);
    void drawLine3D(QPainter& painter, const QVector3D& p1, const QVector3D& p2, const QPen& pen);
    void fillQuad(QPainter& painter, const QVector3D& p1, const QVector3D& p2, 
                  const QVector3D& p3, const QVector3D& p4, const QColor& color);
    
    // Collision detection
    struct CollisionInfo {
        bool hasCollision = false;
        QString description;
        QVector3D location;
    };
    std::vector<CollisionInfo> checkCollisions() const;
    void drawCollisionWarnings(QPainter& painter);
    
    // Debug visualization
    void drawDebugOverlay(QPainter& painter);
    void drawRailCenterline(QPainter& painter, double x1, double x2, double z);
    void drawGhostCylinder(QPainter& painter, const QVector3D& center, double radius, 
                           double length, bool horizontal, const QColor& color);
    void drawCopeVerificationPoints(QPainter& painter);
    
    // Shading
    QColor shadeColor(const QColor& base, const QVector3D& normal) const;
    
    HandrailPreviewData m_data;
    ProjectionMode m_projectionMode = Isometric;
    bool m_debugMode = false;  // Show debug visualization (centerlines, ghost cylinders)
    
    // View parameters
    double m_rotationX = 25;      // Pitch (tilt - positive looks down from above)
    double m_rotationY = -35;     // Yaw (rotate around vertical)
    double m_zoom = 1.0;
    double m_minZoom = 0.2;
    double m_maxZoom = 4.0;
    QVector3D m_center;           // Center of the model
    
    // Mouse interaction
    bool m_isRotating = false;
    bool m_isPanning = false;
    QPoint m_lastMousePos;
    QPointF m_panOffset;  // Pan offset in screen coordinates
    
    // Transformation matrices
    QMatrix4x4 m_modelMatrix;
    QMatrix4x4 m_viewMatrix;
    QMatrix4x4 m_projMatrix;
    
    // Light direction (normalized) - strong directional light for metallic sheen
    QVector3D m_lightDir = QVector3D(0.6f, 0.7f, 0.4f).normalized();
    
    // Colors - galvanized steel pipe aesthetic
    QColor m_groundColor = QColor(190, 185, 175);      // Concrete
    QColor m_postColor = QColor(175, 180, 185);        // Galvanized steel
    QColor m_topRailColor = QColor(170, 175, 180);     // Galvanized steel (top rail)
    QColor m_midRailColor = QColor(165, 170, 175);     // Galvanized steel (mid rail)
    QColor m_picketColor = QColor(160, 165, 170);      // Steel
    QColor m_basePlateColor = QColor(130, 130, 135);   // Dark steel plate
};

#endif // HANDRAIL3DWIDGET_H

