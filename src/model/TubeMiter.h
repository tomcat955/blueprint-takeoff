#ifndef TUBEMITER_H
#define TUBEMITER_H

#include <vector>
#include <cmath>

/**
 * @brief Result of symmetric tube miter calculation.
 * 
 * For two tubes meeting at angle theta, each tube is cut at beta = theta/2
 * so the miters combine to form the full corner angle.
 */
struct TubeMiterResult {
    double betaDeg;     ///< Miter angle in degrees (half of corner angle)
    double betaRad;     ///< Miter angle in radians
    double deltaL;      ///< Peak-to-valley axial length difference (od * tan(beta))
};

/**
 * @brief 2D point for wrap template polylines.
 */
struct MiterPoint2D {
    double x;   ///< Wrap distance along circumference (0 to pi*od)
    double y;   ///< Axial setback from nose
};

/**
 * @brief Corner side for handrail terminations.
 */
enum class CornerSide {
    TopRight,   ///< Top-right corner termination
    TopLeft     ///< Top-left corner termination
};

/**
 * @brief Tube miter geometry calculator for symmetric miter cuts.
 * 
 * GEOMETRY EXPLANATION:
 * =====================
 * When two tubes meet at a corner angle theta (e.g., 90° for a right-angle turn),
 * each tube is cut at a miter angle beta = theta/2 (e.g., 45° for a 90° corner).
 * 
 * The miter is a PLANAR cut (not a fishmouth cope). When the tube is "unwrapped"
 * into a flat template, the cut line forms a sinusoidal curve.
 * 
 * COORDINATE SYSTEM:
 * - phi: wrap angle around tube circumference (0 to 2*pi radians)
 * - phi=0 is the "nose" - the point where the cut is shortest (closest to tube end)
 * - phi=pi is the "heel" - the point where the cut is longest (deepest setback)
 * - R = od/2 = tube radius
 * 
 * CORE FORMULA:
 * For a planar miter cut at angle beta:
 *   z(phi) = R * (1 - cos(phi)) * tan(beta)
 * 
 * Where z(phi) is the axial setback from the nose at wrap angle phi.
 * 
 * SANITY CHECKS for beta=45° (90° corner):
 * - z(0) = 0 (nose - shortest point)
 * - z(pi) = R * 2 * tan(45°) = 2R = od (heel - longest point)
 * - deltaL = od * tan(45°) = od (peak-to-valley difference)
 */
class TubeMiter
{
public:
    /**
     * @brief Compute symmetric tube miter parameters.
     * 
     * @param od Tube outside diameter
     * @param thetaDeg Included angle between tube centerlines (e.g., 90 for right angle)
     * @return TubeMiterResult containing beta angle and deltaL
     */
    static TubeMiterResult computeSymmetricTubeMiter(double od, double thetaDeg);
    
    /**
     * @brief Calculate axial setback at a given wrap angle.
     * 
     * Formula: z(phi) = R * (1 - cos(phi)) * tan(beta)
     * 
     * @param od Tube outside diameter
     * @param thetaDeg Corner angle (e.g., 90)
     * @param phiRad Wrap angle in radians (0 to 2*pi)
     * @return Axial setback from nose in same units as od
     */
    static double miterSetbackAtWrap(double od, double thetaDeg, double phiRad);
    
    /**
     * @brief Generate unwrapped miter polyline for DXF template or plotting.
     * 
     * The polyline represents the miter cut line when the tube surface is
     * "unwrapped" into a flat template.
     * 
     * Output coordinates:
     * - x: wrap distance along circumference = (phi / 2*pi) * (pi * od)
     *      Range: 0 to pi*od (half circumference, since miter is symmetric)
     * - y: axial setback = z(phi + phaseOffset)
     * 
     * @param od Tube outside diameter
     * @param thetaDeg Corner angle (e.g., 90)
     * @param samples Number of sample points (output has samples+1 points for closure)
     * @param phiPhaseOffsetRad Phase offset for left/right orientation (default 0)
     * @return Vector of 2D points forming the unwrapped miter profile
     */
    static std::vector<MiterPoint2D> generateMiterWrapPolyline(
        double od,
        double thetaDeg,
        int samples,
        double phiPhaseOffsetRad = 0.0
    );
    
    /**
     * @brief Get phase offset for a corner side.
     * 
     * CONVENTION:
     * - TopRight: phaseOffset = 0 (nose points in +X direction)
     * - TopLeft:  phaseOffset = pi (nose points in -X direction)
     * 
     * This assumes the rail runs along the X axis and the corner turns
     * in the XY plane. Adjust based on your coordinate system.
     * 
     * @param side Corner side (TopLeft or TopRight)
     * @return Phase offset in radians
     */
    static double cornerPhaseOffsetRad(CornerSide side);
    
    /**
     * @brief Generate miter profile for a specific corner type.
     * 
     * Convenience function that combines generateMiterWrapPolyline with
     * the appropriate phase offset for the corner side.
     * 
     * @param od Tube outside diameter
     * @param thetaDeg Corner angle
     * @param samples Number of sample points
     * @param side Corner side (TopLeft or TopRight)
     * @return Vector of 2D points for the unwrapped miter template
     */
    static std::vector<MiterPoint2D> generateCornerMiterTemplate(
        double od,
        double thetaDeg,
        int samples,
        CornerSide side
    );
};

#endif // TUBEMITER_H

