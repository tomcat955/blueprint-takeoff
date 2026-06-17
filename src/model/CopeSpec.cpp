#include "CopeSpec.h"
#include <cmath>

bool CopeSpec::isValid(QString* errorMsg) const
{
    // Check angle validity (sin(theta) must not be near zero)
    if (angleDeg <= 5.0 || angleDeg >= 175.0) {
        if (errorMsg) {
            *errorMsg = QString("Intersection angle must be between 5 and 175 degrees (got %1). "
                               "Angles near 0 or 180 degrees result in invalid cope geometry.")
                           .arg(angleDeg);
        }
        return false;
    }
    
    // Check main tube OD
    if (mainOD <= 0.0) {
        if (errorMsg) {
            *errorMsg = QString("Main tube OD must be greater than 0 (got %1)").arg(mainOD);
        }
        return false;
    }
    
    // Check branch tube OD
    if (branchOD <= 0.0) {
        if (errorMsg) {
            *errorMsg = QString("Branch tube OD must be greater than 0 (got %1)").arg(branchOD);
        }
        return false;
    }
    
    // Branch must fit around main tube
    if (branchOD >= mainOD) {
        if (errorMsg) {
            *errorMsg = QString("Branch tube OD (%1) must be smaller than main tube OD (%2)")
                           .arg(branchOD).arg(mainOD);
        }
        return false;
    }
    
    // Check clearance is non-negative
    if (clearanceIn < 0.0) {
        if (errorMsg) {
            *errorMsg = QString("Clearance must be non-negative (got %1)").arg(clearanceIn);
        }
        return false;
    }
    
    // Check samples
    if (samples < 8) {
        if (errorMsg) {
            *errorMsg = QString("Samples must be at least 8 (got %1)").arg(samples);
        }
        return false;
    }
    
    // Check that effective main radius is still positive after clearance
    double effectiveR = effectiveMainRadius();
    if (effectiveR <= 0.0) {
        if (errorMsg) {
            *errorMsg = QString("Clearance (%1) is too large for main tube OD (%2). "
                               "Effective radius would be %3")
                           .arg(clearanceIn).arg(mainOD).arg(effectiveR);
        }
        return false;
    }
    
    return true;
}

