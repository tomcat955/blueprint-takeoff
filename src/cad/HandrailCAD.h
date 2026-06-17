#ifndef HANDRAILCAD_H
#define HANDRAILCAD_H

#include <QString>
#include <vector>

// Forward declarations to avoid requiring OCCT headers in header file
// This allows the code to compile even if OpenCASCADE is not installed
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

// Forward declaration
struct HandrailPreviewData;

/**
 * @brief OpenCASCADE-based CAD geometry builder for handrails.
 * 
 * This class uses OpenCASCADE (OCCT) to create proper 3D geometry
 * for pipe handrails with mathematically correct intersections,
 * copes, and joints.
 */
class HandrailCAD
{
public:
    HandrailCAD();
    ~HandrailCAD();
    
    /**
     * @brief Initialize OpenCASCADE (must be called before use).
     * @return true if OCCT is available and initialized
     */
    bool initialize();
    
    /**
     * @brief Check if OpenCASCADE is available.
     */
    bool isAvailable() const { return m_occtAvailable; }
    
    // ========================================================================
    // Primitive Creation
    // ========================================================================
    
    /**
     * @brief Create a vertical post (cylinder).
     * @param x X position of post center
     * @param height Post height
     * @param od Outside diameter
     * @return OCCT shape (empty if OCCT not available)
     */
    TopoDS_Shape createPost(double x, double height, double od);
    
    /**
     * @brief Create a horizontal rail (cylinder).
     * @param x1 Start X position
     * @param x2 End X position
     * @param z Height (Z coordinate)
     * @param od Outside diameter
     * @return OCCT shape
     */
    TopoDS_Shape createRail(double x1, double x2, double z, double od);
    
    /**
     * @brief Create a pipe cylinder at arbitrary position/orientation.
     * @param centerX Center X coordinate
     * @param centerY Center Y coordinate
     * @param centerZ Center Z coordinate
     * @param length Pipe length
     * @param od Outside diameter
     * @param dirX Direction X component (normalized)
     * @param dirY Direction Y component (normalized)
     * @param dirZ Direction Z component (normalized)
     * @return OCCT shape
     */
    TopoDS_Shape createPipe(double centerX, double centerY, double centerZ,
                           double length, double od,
                           double dirX, double dirY, double dirZ);
    
    // ========================================================================
    // Boolean Operations
    // ========================================================================
    
    /**
     * @brief Cope a rail end to fit around a post (fishmouth cut).
     * @param rail Rail shape to be coped
     * @param post Post shape (rail wraps around this)
     * @return Coped rail shape
     */
    TopoDS_Shape copeRailToPost(const TopoDS_Shape& rail, const TopoDS_Shape& post);
    
    /**
     * @brief Cope post top to fit around rail (saddle cut).
     * @param post Post shape to be coped
     * @param rail Rail shape (post wraps around this)
     * @return Coped post shape
     */
    TopoDS_Shape copePostToRail(const TopoDS_Shape& post, const TopoDS_Shape& rail);
    
    /**
     * @brief Fuse multiple shapes together.
     * @param shapes Vector of shapes to fuse
     * @return Combined shape
     */
    TopoDS_Shape fuseAll(const std::vector<TopoDS_Shape>& shapes);
    
    // ========================================================================
    // High-Level Build Functions
    // ========================================================================
    
    /**
     * @brief Build complete handrail assembly.
     * @param params Handrail parameters
     * @return Complete handrail shape
     */
    TopoDS_Shape buildHandrail(const HandrailPreviewData& params);
    
    /**
     * @brief Get all individual parts (for cut list).
     * @param params Handrail parameters
     * @return Vector of part shapes with labels
     */
    struct Part {
        // Using void* to avoid incomplete type issues in header
        void* shapePtr = nullptr;  // Points to TopoDS_Shape when OCCT available
        QString label;  // e.g., "Post 1", "Top Rail Section 1", "Mid Rail MR1"
        QString profile; // Material profile ID
        double length = 0.0;
        
#ifdef HAS_OPENCASCADE
        // Helper to get shape (defined in .cpp)
        TopoDS_Shape shape() const;
        void setShape(const TopoDS_Shape& s);
#else
        TopoDS_Shape shape() const { return TopoDS_Shape(); }
        void setShape(const TopoDS_Shape& s) { Q_UNUSED(s); }
#endif
    };
    std::vector<Part> buildPartsList(const HandrailPreviewData& params);
    
    // ========================================================================
    // Export Functions
    // ========================================================================
    
    /**
     * @brief Export shape to STEP file (ISO 10303).
     * @param shape Shape to export
     * @param filePath Output file path
     * @return true on success
     */
    bool exportSTEP(const TopoDS_Shape& shape, const QString& filePath);
    
    /**
     * @brief Export shape to DXF file.
     * @param shape Shape to export
     * @param filePath Output file path
     * @return true on success
     */
    bool exportDXF(const TopoDS_Shape& shape, const QString& filePath);
    
    /**
     * @brief Export 2D projection to DXF (for blueprints).
     * @param shape 3D shape to project
     * @param filePath Output file path
     * @param viewDirection View direction (0=front, 1=side, 2=top)
     * @return true on success
     */
    bool export2DProjection(const TopoDS_Shape& shape, const QString& filePath, int viewDirection);

private:
    bool m_occtAvailable = false;
    
    // Helper functions (OCCT-specific implementations)
    TopoDS_Shape createPostImpl(double x, double height, double od);
    TopoDS_Shape createRailImpl(double x1, double x2, double z, double od);
    TopoDS_Shape copeRailToPostImpl(const TopoDS_Shape& rail, const TopoDS_Shape& post);
    TopoDS_Shape copePostToRailImpl(const TopoDS_Shape& post, const TopoDS_Shape& rail);
};

#endif // HANDRAILCAD_H

