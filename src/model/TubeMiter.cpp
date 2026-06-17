#include "TubeMiter.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/**
 * SYMMETRIC MITER GEOMETRY DERIVATION
 * ===================================
 * 
 * Problem: Two tubes of the same OD meet at corner angle theta (e.g., 90°).
 * Each tube gets a symmetric miter cut at angle beta = theta/2.
 * 
 * For a PLANAR cut through a cylinder tilted at angle beta from perpendicular:
 * 
 * Consider a tube with centerline along Z axis, radius R = od/2.
 * A point on the tube surface: (R*cos(phi), R*sin(phi), z)
 * 
 * The miter plane passes through the origin and is tilted by beta.
 * Plane equation: z = x * tan(beta) = R * cos(phi) * tan(beta)
 * 
 * But we want setback from the "nose" (minimum z point), not from z=0.
 * The nose is at phi=0 where z_plane = R * tan(beta) (maximum z on plane).
 * 
 * Wait - let me reconsider the geometry:
 * - At phi=0 (front of tube), the cut is at its shortest setback.
 * - At phi=pi (back of tube), the cut is at its longest setback.
 * 
 * For a plane tilted by beta with nose at phi=0:
 *   z_cut(phi) = R * (1 - cos(phi)) * tan(beta)
 * 
 * Verification:
 * - z_cut(0) = R * (1 - 1) * tan(beta) = 0  ✓ (nose)
 * - z_cut(pi) = R * (1 - (-1)) * tan(beta) = 2R * tan(beta) = od * tan(beta) ✓ (heel)
 * 
 * For 90° corner: beta = 45°, tan(beta) = 1
 * - z_cut(pi) = od * 1 = od ✓
 * - deltaL = od * tan(45°) = od ✓
 */

TubeMiterResult TubeMiter::computeSymmetricTubeMiter(double od, double thetaDeg)
{
    TubeMiterResult result;
    
    // Convert corner angle to radians
    double thetaRad = thetaDeg * M_PI / 180.0;
    
    // Symmetric miter: each piece is cut at half the corner angle
    result.betaRad = thetaRad / 2.0;
    result.betaDeg = thetaDeg / 2.0;
    
    // Peak-to-valley axial length difference
    // This is the distance from the shortest point (nose) to the longest point (heel)
    // Formula: deltaL = od * tan(beta)
    // For 90° corner: deltaL = od * tan(45°) = od * 1 = od
    result.deltaL = od * std::tan(result.betaRad);
    
    return result;
}

double TubeMiter::miterSetbackAtWrap(double od, double thetaDeg, double phiRad)
{
    // Get miter parameters
    double thetaRad = thetaDeg * M_PI / 180.0;
    double betaRad = thetaRad / 2.0;
    double R = od / 2.0;
    
    // Axial setback formula:
    // z(phi) = R * (1 - cos(phi)) * tan(beta)
    //
    // This gives:
    // - z=0 at phi=0 (nose - shortest point on miter)
    // - z=2R*tan(beta) at phi=pi (heel - longest point on miter)
    //
    // The formula derives from the intersection of:
    // 1. A cylinder of radius R centered on Z axis
    // 2. A plane tilted by angle beta from horizontal
    //
    // The (1 - cos(phi)) term creates the sinusoidal variation
    // around the circumference that is characteristic of a planar miter cut.
    
    double setback = R * (1.0 - std::cos(phiRad)) * std::tan(betaRad);
    
    return setback;
}

std::vector<MiterPoint2D> TubeMiter::generateMiterWrapPolyline(
    double od,
    double thetaDeg,
    int samples,
    double phiPhaseOffsetRad)
{
    std::vector<MiterPoint2D> points;
    points.reserve(samples + 1);
    
    // Full circumference for unwrapped template
    double circumference = M_PI * od;
    
    for (int i = 0; i <= samples; i++) {
        // phi ranges from 0 to 2*pi around the tube circumference
        double phi = (2.0 * M_PI * i) / samples;
        
        // X coordinate: wrap distance along circumference
        // At phi=0, x=0; at phi=2*pi, x=circumference
        double x = (phi / (2.0 * M_PI)) * circumference;
        
        // Y coordinate: axial setback with phase offset applied
        // The phase offset rotates the reference frame for left/right corner handling
        double phiWithOffset = phi + phiPhaseOffsetRad;
        double y = miterSetbackAtWrap(od, thetaDeg, phiWithOffset);
        
        points.push_back({x, y});
    }
    
    return points;
}

double TubeMiter::cornerPhaseOffsetRad(CornerSide side)
{
    /**
     * CORNER ORIENTATION CONVENTION
     * =============================
     * 
     * For a handrail running along the X axis:
     * - TopRight corner: rail turns from +X to +Y direction
     *   The miter "nose" (shortest point) faces the outside of the turn (+X direction)
     *   Phase offset = 0 (phi=0 aligns with +X)
     * 
     * - TopLeft corner: rail turns from +X to -Y direction  
     *   The miter "nose" faces the outside of the turn (-X direction when looking from above)
     *   Phase offset = pi (phi=0 reference is rotated 180°)
     * 
     * The phase offset rotates which point on the tube circumference
     * corresponds to phi=0 (the nose of the miter).
     * 
     * In practice, this affects how the wrap template is oriented when
     * marking the tube for cutting.
     */
    switch (side) {
        case CornerSide::TopRight:
            return 0.0;
        case CornerSide::TopLeft:
            return M_PI;
        default:
            return 0.0;
    }
}

std::vector<MiterPoint2D> TubeMiter::generateCornerMiterTemplate(
    double od,
    double thetaDeg,
    int samples,
    CornerSide side)
{
    double phaseOffset = cornerPhaseOffsetRad(side);
    return generateMiterWrapPolyline(od, thetaDeg, samples, phaseOffset);
}

