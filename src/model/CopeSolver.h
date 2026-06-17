#ifndef COPESOLVER_H
#define COPESOLVER_H

#include "CopeSpec.h"
#include <QVector>
#include <QPointF>
#include <QStringList>
#include <vector>

/**
 * @brief Result of cope profile calculation.
 */
struct CopeResult {
    QVector<QPointF> profile;   ///< Unwrapped (x, y) points in inches
    double maxDepthIn = 0.0;    ///< Maximum cope depth in inches
    int invalidSamples = 0;     ///< Count of sqrt(negative) cases
    QStringList warnings;       ///< Any calculation warnings
    bool success = false;       ///< Whether calculation succeeded
    
    /**
     * @brief Check if there were any warnings during calculation.
     */
    bool hasWarnings() const { return !warnings.isEmpty(); }
};

/**
 * @brief 3D point on a cope surface for visualization.
 */
struct Cope3DPoint {
    double localX;    ///< Position on branch circumference (cos component)
    double localY;    ///< Position on branch circumference (sin component)
    double copeDepth; ///< Depth from zmax (0 = no cut, positive = into branch)
    double copeZ;     ///< Absolute Z coordinate where cope surface intersects main
    bool valid;       ///< Whether this point has valid geometry
};

/**
 * @brief Result of 3D cope calculation for visualization.
 */
struct Cope3DResult {
    std::vector<Cope3DPoint> points;
    double zMin;      ///< Minimum Z on cope surface (deepest point into branch)
    double zMax;      ///< Maximum Z on cope surface (shallowest cut)
    double maxDepth;  ///< Maximum cope depth (zMax - zMin)
    bool valid;       ///< Whether geometry is valid (branch fits in main)
    QString error;    ///< Error message if invalid
};

/**
 * @brief Calculates unwrapped cope (fishmouth) profiles for tube-to-tube joints.
 * 
 * The cope profile is "unwrapped" from the cylindrical branch tube surface
 * to a flat 2D template that can be wrapped around the tube for cutting.
 * 
 * Coordinate system:
 * - X axis: Arc length around the branch tube circumference (0 to 2*pi*r)
 * - Y axis: Cope depth from the maximum cutting point
 * 
 * The resulting profile can be printed, wrapped around the branch tube,
 * and used as a cutting template.
 */
class CopeSolver
{
public:
    /**
     * @brief Generate the unwrapped cope profile for a tube-to-tube joint.
     * 
     * Algorithm:
     * 1. For each sample point around the branch tube circumference:
     *    - Calculate the 3D intersection point with the main tube surface
     *    - Convert to Z (depth along branch axis)
     * 2. Find the maximum Z value (deepest cut point)
     * 3. Convert to unwrapped coordinates:
     *    - unwrapX = arc length = r * t
     *    - unwrapY = depth = zmax - z(t)
     * 
     * @param spec The cope specification
     * @return CopeResult containing the unwrapped profile points
     */
    static CopeResult generateUnwrappedCopeProfile(const CopeSpec& spec);
    
    /**
     * @brief Calculate 3D cope surface points for visualization.
     * 
     * This is the canonical cope calculator used by both DXF export and 3D visualization.
     * Returns points in the branch tube's local coordinate system where:
     * - Branch axis is along Z (branch tube extends in +Z direction)
     * - Main tube axis is along X (at 90 degrees)
     * - Origin is at the intersection point
     * 
     * @param branchRadius Radius of the branch tube (the one being cut)
     * @param mainRadius Radius of the main tube (the one being coped around)
     * @param angleDeg Intersection angle in degrees (90 for perpendicular)
     * @param segments Number of points around circumference
     * @return Cope3DResult with points in local coordinates
     */
    static Cope3DResult calculate3DCopeProfile(
        double branchRadius,
        double mainRadius,
        double angleDeg,
        int segments);
    
    /**
     * @brief Calculate cope Z for a 90-degree intersection (simplified formula).
     * 
     * For 90-degree joints: z = sqrt(R² - y²)
     * 
     * @param mainRadius Radius of main tube
     * @param yOffset Y position on branch circumference  
     * @param[out] valid True if geometry is valid (|yOffset| <= mainRadius)
     * @return Z coordinate on main tube surface
     */
    static double calculate90DegCopeZ(double mainRadius, double yOffset, bool& valid);
    
private:
    /**
     * @brief Calculate the Z coordinate (depth) for a given angle around the branch.
     * 
     * Uses the formula:
     *   inside = R² - (y - offset)²
     *   z = (r·cos(t)·cos(θ) + √inside) / sin(θ)
     * 
     * Where:
     *   r = branch radius
     *   R = effective main radius (with clearance)
     *   θ = intersection angle
     *   t = angle around branch circumference
     *   y = r·sin(t)
     * 
     * @param spec The cope specification
     * @param t Angle around branch circumference in radians
     * @param isValid Output: true if the calculation produced a valid result
     * @return Z coordinate in inches
     */
    static double calculateZ(const CopeSpec& spec, double t, bool& isValid);
};

#endif // COPESOLVER_H

