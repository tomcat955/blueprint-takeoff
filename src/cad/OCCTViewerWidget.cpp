#include "OCCTViewerWidget.h"

#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QWheelEvent>
#include <QMouseEvent>

#ifdef HAS_OPENCASCADE
#include <V3d_View.hxx>
#include <AIS_InteractiveContext.hxx>
#include <AIS_Shape.hxx>
#include <V3d_Viewer.hxx>
#include <Graphic3d_GraphicDriver.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <Aspect_DisplayConnection.hxx>
#include <Quantity_Color.hxx>
#include <AIS_DisplayMode.hxx>
#include <Prs3d_Drawer.hxx>
#include <Prs3d_ShadingAspect.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>

// Type aliases for cleaner code
typedef Handle(V3d_View) OCCT_View;
typedef Handle(AIS_InteractiveContext) OCCT_Context;
#endif

OCCTViewerWidget::OCCTViewerWidget(QWidget* parent)
    : QWidget(parent)
    , m_occtAvailable(false)
    , m_initialized(false)
    , m_isRotating(false)
    , m_isPanning(false)
{
    setMinimumSize(400, 300);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

OCCTViewerWidget::~OCCTViewerWidget()
{
#ifdef HAS_OPENCASCADE
    // OCCT handles will be automatically cleaned up
#endif
}

bool OCCTViewerWidget::initialize()
{
#ifdef HAS_OPENCASCADE
    if (m_initialized) {
        return true;
    }
    
    try {
        // Note: OpenCASCADE's native viewer requires OpenGL context
        // For Qt integration, we typically need QOpenGLWidget or similar
        // This is a simplified version - full integration requires more setup
        
        // For now, mark as available but note that full 3D rendering
        // requires additional OpenGL/Qt integration work
        m_occtAvailable = true;
        m_initialized = true;
        
        // TODO: Full initialization requires:
        // 1. Create OpenGL context
        // 2. Create Graphic3d_GraphicDriver
        // 3. Create V3d_Viewer
        // 4. Create V3d_View
        // 5. Create AIS_InteractiveContext
        
        return true;
    } catch (...) {
        m_occtAvailable = false;
        return false;
    }
#else
    m_occtAvailable = false;
    return false;
#endif
}

void OCCTViewerWidget::displayShape(const TopoDS_Shape& shape, const QColor& color)
{
#ifdef HAS_OPENCASCADE
    if (!m_initialized || !m_context) {
        return;
    }
    
    try {
        OCCT_Context* ctx = static_cast<OCCT_Context*>(m_context);
        if (!ctx || ctx->IsNull()) {
            return;
        }
        
        Handle(AIS_Shape) aisShape = new AIS_Shape(shape);
        
        // Set color
        Quantity_Color occtColor(color.redF(), color.greenF(), color.blueF(), Quantity_TOC_RGB);
        aisShape->SetColor(occtColor);
        aisShape->SetDisplayMode(AIS_Shaded);
        
        (*ctx)->Display(aisShape, Standard_True);
        (*ctx)->UpdateCurrentViewer();
        
        update();
    } catch (...) {
        // Handle error
    }
#else
    Q_UNUSED(shape);
    Q_UNUSED(color);
#endif
}

void OCCTViewerWidget::clear()
{
#ifdef HAS_OPENCASCADE
    if (m_context) {
        OCCT_Context* ctx = static_cast<OCCT_Context*>(m_context);
        if (ctx && !ctx->IsNull()) {
            (*ctx)->EraseAll(Standard_True);
            (*ctx)->UpdateCurrentViewer();
            update();
        }
    }
#endif
}

void OCCTViewerWidget::fitAll()
{
#ifdef HAS_OPENCASCADE
    if (m_view) {
        OCCT_View* view = static_cast<OCCT_View*>(m_view);
        if (view && !view->IsNull()) {
            (*view)->FitAll();
            (*view)->Redraw();
            update();
        }
    }
#endif
}

void OCCTViewerWidget::resetView()
{
#ifdef HAS_OPENCASCADE
    if (m_view) {
        OCCT_View* view = static_cast<OCCT_View*>(m_view);
        if (view && !view->IsNull()) {
            (*view)->Reset();
            (*view)->FitAll();
            (*view)->Redraw();
            update();
        }
    }
#endif
}

void OCCTViewerWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    
    QPainter painter(this);
    painter.fillRect(rect(), QColor(50, 50, 50));
    
#ifdef HAS_OPENCASCADE
    if (m_initialized && m_view) {
        // OCCT's native rendering requires OpenGL context
        // For now, draw a placeholder
        painter.setPen(QColor(200, 200, 200));
        painter.setFont(QFont("Arial", 12));
        painter.drawText(rect(), Qt::AlignCenter, 
                        "OpenCASCADE 3D Viewer\n(Full rendering requires OpenGL integration)");
    } else {
#endif
        painter.setPen(QColor(150, 150, 150));
        painter.setFont(QFont("Arial", 12));
        painter.drawText(rect(), Qt::AlignCenter, 
                        "OpenCASCADE not available\nInstall OCCT to enable 3D CAD viewer");
#ifdef HAS_OPENCASCADE
    }
#endif
}

void OCCTViewerWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    
#ifdef HAS_OPENCASCADE
    if (m_view) {
        OCCT_View* view = static_cast<OCCT_View*>(m_view);
        if (view && !view->IsNull()) {
            (*view)->MustBeResized();
            update();
        }
    }
#endif
}

void OCCTViewerWidget::mousePressEvent(QMouseEvent* event)
{
    m_lastMousePos = event->pos();
    
    if (event->button() == Qt::LeftButton) {
        m_isRotating = true;
    } else if (event->button() == Qt::RightButton || event->button() == Qt::MiddleButton) {
        m_isPanning = true;
    }
}

void OCCTViewerWidget::mouseMoveEvent(QMouseEvent* event)
{
#ifdef HAS_OPENCASCADE
    if (m_view) {
        OCCT_View* view = static_cast<OCCT_View*>(m_view);
        if (view && !view->IsNull()) {
            if (m_isRotating) {
                QPoint delta = event->pos() - m_lastMousePos;
                // Rotate view
                (*view)->Rotate(delta.x(), delta.y());
                (*view)->Redraw();
                update();
            } else if (m_isPanning) {
                QPoint delta = event->pos() - m_lastMousePos;
                // Pan view
                (*view)->Pan(delta.x(), -delta.y());
                (*view)->Redraw();
                update();
            }
        }
    }
#endif
    
    m_lastMousePos = event->pos();
}

void OCCTViewerWidget::mouseReleaseEvent(QMouseEvent* event)
{
    Q_UNUSED(event);
    m_isRotating = false;
    m_isPanning = false;
}

void OCCTViewerWidget::wheelEvent(QWheelEvent* event)
{
#ifdef HAS_OPENCASCADE
    if (m_view) {
        OCCT_View* view = static_cast<OCCT_View*>(m_view);
        if (view && !view->IsNull()) {
            double zoomFactor = 1.0 + (event->angleDelta().y() / 1200.0);
            (*view)->SetZoom(zoomFactor);
            (*view)->Redraw();
            update();
        }
    }
#endif
}

#ifdef HAS_OPENCASCADE
void OCCTViewerWidget::updateView()
{
    if (m_view) {
        OCCT_View* view = static_cast<OCCT_View*>(m_view);
        if (view && !view->IsNull()) {
            (*view)->Redraw();
            update();
        }
    }
}

void OCCTViewerWidget::redraw()
{
    updateView();
}
#endif

