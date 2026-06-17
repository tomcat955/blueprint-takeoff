#ifndef HANDRAILPREVIEWWIDGET_H
#define HANDRAILPREVIEWWIDGET_H

#include <QWidget>
#include <QPainter>
#include <QPixmap>
#include <vector>

/**
 * @brief Corner/connection method for rail joints.
 */
enum class RailCornerMethod {
    WELD_ELBOWS,        // Premade weld-in 45° or 90° elbows (no cope - factory fitting)
    BENT_PIPE,          // Pipe bent on a bender (no weld at corner)
    MITER_WELD          // Mitered cuts welded together (for corners, not T-joints)
};

/**
 * @brief Corner/bend point in a handrail run.
 */
struct CornerPoint {
    double position = 0;        // Position along run in inches
    double angle = 90.0;        // Corner angle in degrees (90 = right angle)
    RailCornerMethod method = RailCornerMethod::WELD_ELBOWS;
};

/**
 * @brief Data structure for handrail preview rendering.
 * 
 * Each rail section between posts is a SEPARATE part.
 * Top rail sections connect via elbows at corners.
 * Mid rail sections are coped to posts at each end.
 */
struct HandrailPreviewData {
    double runLengthIn = 240.0;
    double railHeightIn = 42.0;
    std::vector<double> postPositions;
    double postWidth = 2.0;          // Post OD in inches
    double postWallThickness = 0.154; // Post wall thickness
    int picketCount = 0;
    double picketSpacing = 4.0;
    double picketWidth = 0.5;
    bool topRailEnabled = true;
    bool midRailEnabled = false;
    double midRailHeightIn = 21.0;
    double topRailDiameter = 1.9;    // Top rail OD (1.5" Sch40 = 1.9" OD)
    double midRailDiameter = 1.66;   // Mid rail OD (1.25" Sch40 = 1.66" OD)
    bool picketsEnabled = false;
    bool basePlatesEnabled = false;
    double endPostOffsetIn = 4.0;
    
    // Corner/bend points (for L-shaped or multi-segment runs)
    std::vector<CornerPoint> corners;
    
    // Construction type - ALL sections are separate parts
    bool topRailSectioned = true;    // Top rail is separate pieces (joined at posts)
    bool midRailSectioned = true;    // Mid rail is cut/coped between posts
    
    // Corner/connection method for where rails meet at posts
    RailCornerMethod cornerMethod = RailCornerMethod::WELD_ELBOWS;
    
    // Helper: get number of bays (sections between posts)
    int bayCount() const { 
        return postPositions.size() > 1 ? static_cast<int>(postPositions.size()) - 1 : 0; 
    }
    
    // Helper: get section length for a specific bay
    double getSectionLength(int bayIndex, double railDiameter) const {
        if (bayIndex < 0 || bayIndex >= bayCount()) return 0;
        double postRadius = postWidth / 2;
        double x1 = postPositions[bayIndex] + postRadius;
        double x2 = postPositions[bayIndex + 1] - postRadius;
        return x2 - x1;
    }
};

/**
 * @brief Hit test result for interactive selection.
 */
struct HitTestResult {
    enum Type { None, Post, Picket, TopRail, MidRail, BasePlate, Baseline };
    Type type = None;
    int index = -1;
    QPointF worldPos;
    QString description;
};

/**
 * @brief Widget for rendering 2D handrail preview with zoom/pan.
 * 
 * Supports two view modes:
 * - PlanView: Top-down view showing post positions along X axis
 * - ElevationView: Side view showing height, posts, rails, pickets
 * 
 * Features:
 * - Mouse wheel zoom (centered on cursor)
 * - Middle-click or Ctrl+drag to pan
 * - Click to select elements
 * - Hover tooltips
 * - Export to image
 */
class HandrailPreviewWidget : public QWidget
{
    Q_OBJECT

public:
    enum ViewMode {
        PlanView,
        ElevationView
    };

    explicit HandrailPreviewWidget(ViewMode mode, QWidget* parent = nullptr);
    
    void setData(const HandrailPreviewData& data);
    ViewMode viewMode() const { return m_viewMode; }
    
    // Zoom/Pan
    void zoomIn();
    void zoomOut();
    void zoomToFit();
    void setZoom(double zoom);
    double zoom() const { return m_userZoom; }
    
    // Selection
    HitTestResult hitTest(const QPoint& screenPos) const;
    void setSelectedElement(const HitTestResult& element);
    void clearSelection();
    
    // Export
    QPixmap renderToPixmap(int width = 0, int height = 0, int dpi = 96);

signals:
    void zoomChanged(double zoom);
    void elementSelected(const HitTestResult& element);
    void elementHovered(const HitTestResult& element);
    void postDragged(int postIndex, double newPosition);
    void endpointDragged(bool isEnd, double newPosition);
    void runLengthChanged(double newLength);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void drawPlanView(QPainter& painter);
    void drawElevationView(QPainter& painter);
    void drawGrid(QPainter& painter);
    void drawDimensionLine(QPainter& painter, double x1, double y1, double x2, double y2, 
                           const QString& text, bool horizontal, bool outside = false);
    void drawArrowDimension(QPainter& painter, double x1, double y1, double x2, double y2,
                            const QString& text, bool horizontal);
    void drawPost(QPainter& painter, double x, double y, double width, double height, 
                  int index, bool selected);
    void drawRail(QPainter& painter, double x1, double x2, double y, 
                  const QColor& color, const QString& label, bool selected);
    void drawPicket(QPainter& painter, double x, double yBottom, double yTop, 
                    double width, int index, bool selected);
    void drawBasePlate(QPainter& painter, double x, double y, double size, bool selected);
    void drawZoomIndicator(QPainter& painter);
    void drawViewTitle(QPainter& painter);
    
    // Coordinate transformation
    QPointF toScreen(double x, double y) const;
    QPointF toWorld(const QPoint& screen) const;
    double toScreenX(double x) const;
    double toScreenY(double y) const;
    double toScreenLength(double len) const;
    void calculateTransform();
    void updateCache();
    
    ViewMode m_viewMode;
    HandrailPreviewData m_data;
    
    // Zoom and pan
    double m_baseScale = 1.0;      // Scale to fit content
    double m_userZoom = 1.0;       // User zoom factor (1.0 = 100%)
    double m_panX = 0.0;           // Pan offset in screen coords
    double m_panY = 0.0;
    double m_minZoom = 0.1;
    double m_maxZoom = 5.0;
    
    // Panning state
    bool m_isPanning = false;
    QPoint m_lastMousePos;
    
    // Selection and hover
    HitTestResult m_selectedElement;
    HitTestResult m_hoveredElement;
    
    // Dragging state
    bool m_isDragging = false;
    HitTestResult m_dragElement;
    double m_dragStartWorldX = 0;
    double m_dragOriginalValue = 0;
    
    // Rendering cache
    QPixmap m_cache;
    bool m_cacheValid = false;
    
    // Transform parameters
    double m_offsetX = 0.0;
    double m_offsetY = 0.0;
    double m_margin = 50.0;
    
    // Colors
    QColor m_backgroundColor = QColor(250, 250, 252);
    QColor m_gridColor = QColor(230, 230, 235);
    QColor m_gridColorMajor = QColor(210, 210, 215);
    QColor m_baselineColor = QColor(100, 100, 100);
    QColor m_postColor = QColor(70, 70, 75);
    QColor m_postFillColor = QColor(180, 180, 185);
    QColor m_topRailColor = QColor(41, 128, 185);
    QColor m_midRailColor = QColor(39, 174, 96);
    QColor m_picketColor = QColor(60, 60, 65);
    QColor m_dimensionColor = QColor(180, 50, 50);
    QColor m_basePlateColor = QColor(140, 140, 145);
    QColor m_selectionColor = QColor(255, 165, 0);
    QColor m_hoverColor = QColor(100, 180, 255, 100);
};

#endif // HANDRAILPREVIEWWIDGET_H
