#include "CopeSolver.h"
#include <cmath>
#include <limits>
#include <algorithm>

CopeResult CopeSolver::generateUnwrappedCopeProfile(const CopeSpec& spec)
{
    CopeResult result;
    result.success = false;
    
    // Validate input
    QString validationError;
    if (!spec.isValid(&validationError)) {
        result.warnings.append(QString("Invalid spec: %1").arg(validationError));
        return result;
    }
    
    const double r = spec.branchRadius();
    const int samples = spec.samples;
    
    // First pass: calculate all Z values and find zmax
    QVector<double> zValues(samples);
    QVector<bool> validFlags(samples);
    double zmax = -std::numeric_limits<double>::infinity();
    
    for (int i = 0; i < samples; ++i) {
        double t = 2.0 * M_PI * static_cast<double>(i) / static_cast<double>(samples);
        bool isValid = false;
        double z = calculateZ(spec, t, isValid);
        
        zValues[i] = z;
        validFlags[i] = isValid;
        
        if (!isValid) {
            result.invalidSamples++;
        } else if (z > zmax) {
            zmax = z;
        }
    }
    
    // Check if we have any valid samples
    if (result.invalidSamples == samples) {
        result.warnings.append("All samples produced invalid results. "
                              "Check that the axis offset and tube sizes are compatible.");
        return result;
    }
    
    // Add warning if some samples were invalid
    if (result.invalidSamples > 0) {
        result.warnings.append(QString("%1 of %2 samples produced invalid results "
                                       "(sqrt of negative value). These points were clamped to 0.")
                                   .arg(result.invalidSamples).arg(samples));
    }
    
    // Handle invalid samples by clamping to zmax (zero depth)
    for (int i = 0; i < samples; ++i) {
        if (!validFlags[i]) {
            zValues[i] = zmax;
        }
    }
    
    // Second pass: generate unwrapped profile
    result.profile.reserve(samples);
    result.maxDepthIn = 0.0;
    
    for (int i = 0; i < samples; ++i) {
        double t = 2.0 * M_PI * static_cast<double>(i) / static_cast<double>(samples);
        
        // Unwrap coordinates
        double unwrapX = r * t;                  // Arc length around circumference
        double depth = zmax - zValues[i];       // Depth from maximum point
        double unwrapY = depth;
        
        result.profile.append(QPointF(unwrapX, unwrapY));
        
        if (depth > result.maxDepthIn) {
            result.maxDepthIn = depth;
        }
    }
    
    result.success = true;
    return result;
}

double CopeSolver::calculateZ(const CopeSpec& spec, double t, bool& isValid)
{
    const double r = spec.branchRadius();
    const double R = spec.effectiveMainRadius();
    const double theta = spec.angleRad();
    const double offset = spec.axisOffsetIn;
    
    // Position on branch tube circumference
    double x = r * std::cos(t);
    double y = r * std::sin(t);
    
    // Calculate term under the square root
    double yOffset = y - offset;
    double inside = R * R - yOffset * yOffset;
    
    if (inside < 0.0) {
        // Point is outside the main tube cylinder
        isValid = false;
        return 0.0;
    }
    
    isValid = true;
    
    // Calculate Z coordinate
    // z = (r·cos(t)·cos(θ) + √inside) / sin(θ)
    double sinTheta = std::sin(theta);
    double cosTheta = std::cos(theta);
    
    double z = (x * cosTheta + std::sqrt(inside)) / sinTheta;
    
    return z;
}

double CopeSolver::calculate90DegCopeZ(double mainRadius, double yOffset, bool& valid)
{
    // For 90-degree intersection: z = sqrt(R² - y²)
    double inside = mainRadius * mainRadius - yOffset * yOffset;
    
    if (inside < 0.0) {
        valid = false;
        return 0.0;
    }
    
    valid = true;
    return std::sqrt(inside);
}

Cope3DResult CopeSolver::calculate3DCopeProfile(
    double branchRadius,
    double mainRadius,
    double angleDeg,
    int segments)
{
    Cope3DResult result;
    result.valid = false;
    result.zMin = std::numeric_limits<double>::max();
    result.zMax = -std::numeric_limits<double>::max();
    
    // Validate inputs
    if (branchRadius <= 0 || mainRadius <= 0) {
        result.error = "Radii must be positive";
        return result;
    }
    
    if (branchRadius > mainRadius) {
        result.error = QString("Branch radius (%1) > main radius (%2) - branch won't fit")
                        .arg(branchRadius).arg(mainRadius);
        return result;
    }
    
    if (segments < 8) {
        segments = 8;
    }
    
    const double r = branchRadius;
    const double R = mainRadius;
    const double theta = angleDeg * M_PI / 180.0;
    const double sinTheta = std::sin(theta);
    const double cosTheta = std::cos(theta);
    
    // Check for degenerate angle
    if (std::abs(sinTheta) < 1e-10) {
        result.error = "Angle too close to 0 or 180 degrees";
        return result;
    }
    
    result.points.reserve(segments);
    
    // First pass: calculate all Z values
    for (int i = 0; i < segments; ++i) {
        double t = 2.0 * M_PI * static_cast<double>(i) / static_cast<double>(segments);
        
        Cope3DPoint pt;
        pt.localX = r * std::cos(t);
        pt.localY = r * std::sin(t);
        
        // Calculate Z where branch surface meets main surface
        // Formula: z = (r·cos(t)·cos(θ) + √(R² - y²)) / sin(θ)
        double inside = R * R - pt.localY * pt.localY;
        
        if (inside < 0.0) {
            pt.valid = false;
            pt.copeZ = 0.0;
            pt.copeDepth = 0.0;
        } else {
            pt.valid = true;
            pt.copeZ = (pt.localX * cosTheta + std::sqrt(inside)) / sinTheta;
            
            if (pt.copeZ < result.zMin) result.zMin = pt.copeZ;
            if (pt.copeZ > result.zMax) result.zMax = pt.copeZ;
        }
        
        result.points.push_back(pt);
    }
    
    // Check if we got any valid points
    if (result.zMax < result.zMin) {
        result.error = "No valid cope points calculated";
        return result;
    }
    
    // Second pass: calculate depths relative to zMax
    for (auto& pt : result.points) {
        if (pt.valid) {
            pt.copeDepth = result.zMax - pt.copeZ;
        } else {
            // Invalid points get zero depth (no cut)
            pt.copeZ = result.zMax;
            pt.copeDepth = 0.0;
        }
    }
    
    result.maxDepth = result.zMax - result.zMin;
    result.valid = true;
    return result;
}

