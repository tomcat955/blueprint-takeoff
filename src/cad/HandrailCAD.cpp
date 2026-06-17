#include "HandrailCAD.h"
#include "HandrailPreviewWidget.h"  // For HandrailPreviewData

#ifdef HAS_OPENCASCADE
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <gp_Pnt.hxx>
#include <gp_Ax2.hxx>
#include <gp_Dir.hxx>
#include <STEPControl_Writer.hxx>
#include <Interface_Static.hxx>
#include <TopoDS_Shape.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <BRep_Builder.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <HLRBRep_Algo.hxx>
#include <HLRBRep_HLRToShape.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>
#endif

HandrailCAD::HandrailCAD()
    : m_occtAvailable(false)
{
}

HandrailCAD::~HandrailCAD()
{
}

bool HandrailCAD::initialize()
{
#ifdef HAS_OPENCASCADE
    try {
        // Initialize OpenCASCADE
        // OCCT doesn't require explicit initialization in modern versions
        m_occtAvailable = true;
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

TopoDS_Shape HandrailCAD::createPost(double x, double height, double od)
{
#ifdef HAS_OPENCASCADE
    return createPostImpl(x, height, od);
#else
    Q_UNUSED(x);
    Q_UNUSED(height);
    Q_UNUSED(od);
    return TopoDS_Shape();
#endif
}

TopoDS_Shape HandrailCAD::createRail(double x1, double x2, double z, double od)
{
#ifdef HAS_OPENCASCADE
    return createRailImpl(x1, x2, z, od);
#else
    Q_UNUSED(x1);
    Q_UNUSED(x2);
    Q_UNUSED(z);
    Q_UNUSED(od);
    return TopoDS_Shape();
#endif
}

TopoDS_Shape HandrailCAD::createPipe(double centerX, double centerY, double centerZ,
                                     double length, double od,
                                     double dirX, double dirY, double dirZ)
{
#ifdef HAS_OPENCASCADE
    gp_Pnt center(centerX, centerY, centerZ);
    gp_Dir direction(dirX, dirY, dirZ);
    gp_Ax2 axis(center, direction);
    
    double radius = od / 2.0;
    BRepPrimAPI_MakeCylinder cylinder(axis, radius, length);
    return cylinder.Shape();
#else
    Q_UNUSED(centerX);
    Q_UNUSED(centerY);
    Q_UNUSED(centerZ);
    Q_UNUSED(length);
    Q_UNUSED(od);
    Q_UNUSED(dirX);
    Q_UNUSED(dirY);
    Q_UNUSED(dirZ);
    return TopoDS_Shape();
#endif
}

TopoDS_Shape HandrailCAD::copeRailToPost(const TopoDS_Shape& rail, const TopoDS_Shape& post)
{
#ifdef HAS_OPENCASCADE
    return copeRailToPostImpl(rail, post);
#else
    Q_UNUSED(rail);
    Q_UNUSED(post);
    return TopoDS_Shape();
#endif
}

TopoDS_Shape HandrailCAD::copePostToRail(const TopoDS_Shape& post, const TopoDS_Shape& rail)
{
#ifdef HAS_OPENCASCADE
    return copePostToRailImpl(post, rail);
#else
    Q_UNUSED(post);
    Q_UNUSED(rail);
    return TopoDS_Shape();
#endif
}

TopoDS_Shape HandrailCAD::fuseAll(const std::vector<TopoDS_Shape>& shapes)
{
#ifdef HAS_OPENCASCADE
    if (shapes.empty()) {
        return TopoDS_Shape();
    }
    
    if (shapes.size() == 1) {
        return shapes[0];
    }
    
    // Fuse shapes one by one
    TopoDS_Shape result = shapes[0];
    for (size_t i = 1; i < shapes.size(); i++) {
        BRepAlgoAPI_Fuse fuse(result, shapes[i]);
        if (fuse.IsDone()) {
            result = fuse.Shape();
        }
    }
    
    return result;
#else
    Q_UNUSED(shapes);
    return TopoDS_Shape();
#endif
}

TopoDS_Shape HandrailCAD::buildHandrail(const HandrailPreviewData& params)
{
#ifdef HAS_OPENCASCADE
    std::vector<TopoDS_Shape> allParts;
    
    // Build posts
    for (size_t i = 0; i < params.postPositions.size(); i++) {
        double x = params.postPositions[i];
        TopoDS_Shape post = createPost(x, params.railHeightIn, params.postWidth);
        allParts.push_back(post);
    }
    
    // Build top rail
    if (params.topRailEnabled && params.postPositions.size() >= 2) {
        double firstPost = params.postPositions.front();
        double lastPost = params.postPositions.back();
        TopoDS_Shape rail = createRail(firstPost, lastPost, params.railHeightIn, params.topRailDiameter);
        allParts.push_back(rail);
    }
    
    // Build mid rail sections
    if (params.midRailEnabled && params.postPositions.size() >= 2) {
        for (size_t i = 0; i < params.postPositions.size() - 1; i++) {
            double x1 = params.postPositions[i];
            double x2 = params.postPositions[i + 1];
            TopoDS_Shape midRail = createRail(x1, x2, params.midRailHeightIn, params.midRailDiameter);
            allParts.push_back(midRail);
        }
    }
    
    // Fuse all parts together
    return fuseAll(allParts);
#else
    Q_UNUSED(params);
    return TopoDS_Shape();
#endif
}

std::vector<HandrailCAD::Part> HandrailCAD::buildPartsList(const HandrailPreviewData& params)
{
    std::vector<Part> parts;
    
#ifdef HAS_OPENCASCADE
    // Build individual posts
    for (size_t i = 0; i < params.postPositions.size(); i++) {
        Part p;
        TopoDS_Shape shape = createPost(params.postPositions[i], params.railHeightIn, params.postWidth);
        p.setShape(shape);
        p.label = QString("Post %1").arg(i + 1);
        p.profile = "POST";  // Will be set from actual profile
        p.length = params.railHeightIn;
        parts.push_back(p);
    }
    
    // Build top rail sections
    if (params.topRailEnabled && params.postPositions.size() >= 2) {
        double firstPost = params.postPositions.front();
        double lastPost = params.postPositions.back();
        Part p;
        TopoDS_Shape shape = createRail(firstPost, lastPost, params.railHeightIn, params.topRailDiameter);
        p.setShape(shape);
        p.label = "Top Rail";
        p.profile = "TOP_RAIL";
        p.length = lastPost - firstPost;
        parts.push_back(p);
    }
    
    // Build mid rail sections
    if (params.midRailEnabled && params.postPositions.size() >= 2) {
        for (size_t i = 0; i < params.postPositions.size() - 1; i++) {
            double x1 = params.postPositions[i];
            double x2 = params.postPositions[i + 1];
            Part p;
            TopoDS_Shape shape = createRail(x1, x2, params.midRailHeightIn, params.midRailDiameter);
            p.setShape(shape);
            p.label = QString("Mid Rail MR%1").arg(i + 1);
            p.profile = "MID_RAIL";
            p.length = x2 - x1;
            parts.push_back(p);
        }
    }
#else
    Q_UNUSED(params);
#endif
    
    return parts;
}

#ifdef HAS_OPENCASCADE
TopoDS_Shape HandrailCAD::Part::shape() const
{
    if (shapePtr) {
        return *static_cast<TopoDS_Shape*>(shapePtr);
    }
    return TopoDS_Shape();
}

void HandrailCAD::Part::setShape(const TopoDS_Shape& s)
{
    if (!shapePtr) {
        shapePtr = new TopoDS_Shape(s);
    } else {
        *static_cast<TopoDS_Shape*>(shapePtr) = s;
    }
}
#endif

bool HandrailCAD::exportSTEP(const TopoDS_Shape& shape, const QString& filePath)
{
#ifdef HAS_OPENCASCADE
    try {
        STEPControl_Writer writer;
        Interface_Static::SetCVal("write.step.schema", "AP203");
        IFSelect_ReturnStatus status = writer.Transfer(shape, STEPControl_AsIs);
        if (status != IFSelect_RetDone) {
            return false;
        }
        status = writer.Write(filePath.toStdString().c_str());
        return (status == IFSelect_RetDone);
    } catch (...) {
        return false;
    }
#else
    Q_UNUSED(shape);
    Q_UNUSED(filePath);
    return false;
#endif
}

bool HandrailCAD::exportDXF(const TopoDS_Shape& shape, const QString& filePath)
{
    // DXF export is more complex - for now, use 2D projection
    return export2DProjection(shape, filePath, 1);  // Side view
}

bool HandrailCAD::export2DProjection(const TopoDS_Shape& shape, const QString& filePath, int viewDirection)
{
#ifdef HAS_OPENCASCADE
    Q_UNUSED(shape);
    Q_UNUSED(filePath);
    Q_UNUSED(viewDirection);
    // TODO: Implement HLR (Hidden Line Removal) projection
    // This requires HLRBRep_Algo and projection to 2D curves
    return false;
#else
    Q_UNUSED(shape);
    Q_UNUSED(filePath);
    Q_UNUSED(viewDirection);
    return false;
#endif
}

#ifdef HAS_OPENCASCADE
TopoDS_Shape HandrailCAD::createPostImpl(double x, double height, double od)
{
    double radius = od / 2.0;
    gp_Pnt center(x, 0, 0);
    gp_Dir up(0, 0, 1);
    gp_Ax2 axis(center, up);
    
    BRepPrimAPI_MakeCylinder cylinder(axis, radius, height);
    return cylinder.Shape();
}

TopoDS_Shape HandrailCAD::createRailImpl(double x1, double x2, double z, double od)
{
    double radius = od / 2.0;
    double length = x2 - x1;
    gp_Pnt center((x1 + x2) / 2.0, 0, z);
    gp_Dir direction(1, 0, 0);  // Horizontal along X axis
    gp_Ax2 axis(center, direction);
    
    BRepPrimAPI_MakeCylinder cylinder(axis, radius, length);
    return cylinder.Shape();
}

TopoDS_Shape HandrailCAD::copeRailToPostImpl(const TopoDS_Shape& rail, const TopoDS_Shape& post)
{
    // Boolean cut: rail minus post = coped rail end
    BRepAlgoAPI_Cut cut(rail, post);
    if (cut.IsDone()) {
        return cut.Shape();
    }
    return rail;  // Return original if cut fails
}

TopoDS_Shape HandrailCAD::copePostToRailImpl(const TopoDS_Shape& post, const TopoDS_Shape& rail)
{
    // Boolean cut: post minus rail = coped post top (saddle cut)
    BRepAlgoAPI_Cut cut(post, rail);
    if (cut.IsDone()) {
        return cut.Shape();
    }
    return post;  // Return original if cut fails
}
#endif

