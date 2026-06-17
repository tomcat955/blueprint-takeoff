#ifndef OCCTVIEWERWIDGET_H
#define OCCTVIEWERWIDGET_H

#include <QWidget>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QColor>

// Forward declarations
#ifdef HAS_OPENCASCADE
class TopoDS_Shape;
#else
// Dummy type when OCCT not available — guarded so multiple OCCT-using
// headers can be included in the same translation unit.
#ifndef TOPODS_SHAPE_STUB_DEFINED
#define TOPODS_SHAPE_STUB_DEFINED
struct TopoDS_Shape {};
#endif
#endif

/**
 * @brief 3D viewer widget using OpenCASCADE's AIS (Application Interactive Services).
 * 
 * Provides interactive 3D visualization of CAD geometry with:
 * - Mouse rotation (orbit)
 * - Mouse wheel zoom
 * - Panning
 * - Proper shading and rendering
 */
class OCCTViewerWidget : public QWidget
{
    Q_OBJECT

public:
    explicit OCCTViewerWidget(QWidget* parent = nullptr);
    ~OCCTViewerWidget();
    
    /**
     * @brief Initialize OpenCASCADE viewer (must be called after widget is shown).
     */
    bool initialize();
    
    /**
     * @brief Check if OpenCASCADE is available.
     */
    bool isAvailable() const { return m_occtAvailable; }
    
    /**
     * @brief Display a shape in the viewer.
     * @param shape OCCT shape to display
     * @param color Optional color (default: gray)
     */
    void displayShape(const TopoDS_Shape& shape, const QColor& color = QColor(200, 200, 200));
    
    /**
     * @brief Clear all displayed shapes.
     */
    void clear();
    
    /**
     * @brief Fit all displayed objects to view.
     */
    void fitAll();
    
    /**
     * @brief Reset view to default orientation.
     */
    void resetView();

signals:
    void viewChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    bool m_occtAvailable = false;
    bool m_initialized = false;
    
    // Mouse interaction
    QPoint m_lastMousePos;
    bool m_isRotating = false;
    bool m_isPanning = false;
    
    // OCCT handles (only valid if HAS_OPENCASCADE)
    // Using void* in header to avoid including OCCT headers
    void* m_view = nullptr;
    void* m_context = nullptr;
    
#ifdef HAS_OPENCASCADE
    void updateView();
    void redraw();
#endif
};

#endif // OCCTVIEWERWIDGET_H

