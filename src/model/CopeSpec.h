#ifndef COPESPEC_H
#define COPESPEC_H

#include <QString>
#include <cmath>

/**
 * @brief Specification for a tube coping (fishmouth) joint.
 * 
 * Describes the geometry of a round tube-to-round tube intersection
 * for generating cope cutting templates.
 */
struct CopeSpec {
    double mainOD = 0.0;          ///< Main tube outer diameter (inches)
    double branchOD = 0.0;        ///< Branch tube outer diameter (inches)
    double angleDeg = 90.0;       ///< Intersection angle (degrees, 0-180)
    double axisOffsetIn = 0.0;    ///< Axis offset from center (inches)
    double clearanceIn = 0.0625;  ///< Fit clearance gap (inches, typically 1/16")
    int samples = 360;            ///< Number of profile points
    QString name;                 ///< Joint identifier for filename
    
    /**
     * @brief Default constructor.
     */
    CopeSpec() = default;
    
    /**
     * @brief Convenience constructor with all parameters.
     */
    CopeSpec(double mainOD, double branchOD, double angleDeg,
             double axisOffsetIn, double clearanceIn, int samples,
             const QString& name)
        : mainOD(mainOD)
        , branchOD(branchOD)
        , angleDeg(angleDeg)
        , axisOffsetIn(axisOffsetIn)
        , clearanceIn(clearanceIn)
        , samples(samples)
        , name(name)
    {}
    
    /**
     * @brief Validate the cope specification.
     * 
     * Checks:
     * - angleDeg must be > 5 and < 175 (sin(theta) != 0)
     * - mainOD > branchOD (branch fits around main)
     * - All dimensions > 0
     * - samples >= 8
     * 
     * @param errorMsg Optional pointer to receive error message
     * @return true if specification is valid
     */
    bool isValid(QString* errorMsg = nullptr) const;
    
    /**
     * @brief Get the effective main tube radius (with clearance applied).
     * @return (mainOD / 2) - clearanceIn
     */
    double effectiveMainRadius() const {
        return (mainOD / 2.0) - clearanceIn;
    }
    
    /**
     * @brief Get the branch tube radius.
     * @return branchOD / 2
     */
    double branchRadius() const {
        return branchOD / 2.0;
    }
    
    /**
     * @brief Get the intersection angle in radians.
     */
    double angleRad() const {
        return angleDeg * M_PI / 180.0;
    }
};

#endif // COPESPEC_H

