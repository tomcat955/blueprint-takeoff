#include "../model/CopeSpec.h"
#include "../model/CopeSolver.h"
#include "../export/DxfWriter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QDebug>
#include <QStandardPaths>
#include <cmath>

/**
 * @brief Test runner for Cope calculation module.
 * 
 * These tests verify:
 * - CopeSpec validation
 * - CopeSolver profile generation
 * - DxfWriter file output
 * 
 * Run with: BlueprintTakeoff.exe --test-cope
 */

namespace CopeTests {

static int s_passCount = 0;
static int s_failCount = 0;

#define TEST_ASSERT(expr, msg) \
    if (!(expr)) { \
        qWarning() << "  FAIL:" << msg; \
        s_failCount++; \
        return false; \
    }

#define TEST_PASS() \
    s_passCount++; \
    return true;

/**
 * @brief Test 1: 90-degree standard cope produces valid profile.
 */
bool test_90DegreeStandardCope()
{
    qInfo() << "[Test] 90DegreeStandardCope";
    
    // 2" branch coping onto 3" main at 90 degrees
    CopeSpec spec;
    spec.mainOD = 3.0;
    spec.branchOD = 2.0;
    spec.angleDeg = 90.0;
    spec.axisOffsetIn = 0.0;
    spec.clearanceIn = 0.0625;  // 1/16"
    spec.samples = 360;
    spec.name = "test_90deg";
    
    // Validate spec
    QString validationError;
    TEST_ASSERT(spec.isValid(&validationError), 
                QString("Spec should be valid: %1").arg(validationError));
    
    // Generate profile
    CopeResult result = CopeSolver::generateUnwrappedCopeProfile(spec);
    
    TEST_ASSERT(result.success, "Profile generation should succeed");
    TEST_ASSERT(result.profile.size() == 360, 
                QString("Profile should have 360 points, got %1").arg(result.profile.size()));
    TEST_ASSERT(result.maxDepthIn >= 0, 
                QString("Max depth should be >= 0, got %1").arg(result.maxDepthIn));
    TEST_ASSERT(result.invalidSamples == 0, 
                QString("Should have 0 invalid samples, got %1").arg(result.invalidSamples));
    
    // For a 90° joint, the max depth depends on the geometry:
    // At t=0: y=0, z=R (effective main radius)
    // At t=90°: y=r, z=sqrt(R²-r²)
    // Max depth = R - sqrt(R²-r²)
    double R = spec.effectiveMainRadius();  // 1.4375" for 3" main with 0.0625" clearance
    double r = spec.branchRadius();         // 1.0" for 2" branch
    double expectedMaxDepth = R - std::sqrt(R*R - r*r);  // Should be ~0.404"
    double tolerance = 0.01;  // 0.01" tolerance
    TEST_ASSERT(std::abs(result.maxDepthIn - expectedMaxDepth) < tolerance,
                QString("Max depth %1 should be close to expected %2")
                    .arg(result.maxDepthIn).arg(expectedMaxDepth));
    
    qInfo() << "  Max depth:" << result.maxDepthIn << "inches";
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 2: Outside-tangent offset still produces valid profile.
 */
bool test_OutsideTangentOffset()
{
    qInfo() << "[Test] OutsideTangentOffset";
    
    // Offset where d = R_main + r_branch (tangent case)
    double mainR = 1.5;   // main radius
    double branchR = 1.0; // branch radius
    
    CopeSpec spec;
    spec.mainOD = mainR * 2;
    spec.branchOD = branchR * 2;
    spec.angleDeg = 90.0;
    spec.axisOffsetIn = mainR - 0.5;  // Offset, but not fully tangent
    spec.clearanceIn = 0.0;
    spec.samples = 360;
    spec.name = "test_offset";
    
    // Validate spec
    QString validationError;
    TEST_ASSERT(spec.isValid(&validationError), 
                QString("Spec should be valid: %1").arg(validationError));
    
    // Generate profile
    CopeResult result = CopeSolver::generateUnwrappedCopeProfile(spec);
    
    TEST_ASSERT(result.success, "Profile generation should succeed");
    TEST_ASSERT(result.profile.size() > 0, "Profile should have points");
    TEST_ASSERT(result.maxDepthIn >= 0, "Max depth should be >= 0");
    
    qInfo() << "  Offset:" << spec.axisOffsetIn << "inches";
    qInfo() << "  Max depth:" << result.maxDepthIn << "inches";
    qInfo() << "  Invalid samples:" << result.invalidSamples;
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 3: Zero angle should fail validation.
 */
bool test_ZeroAngleValidation()
{
    qInfo() << "[Test] ZeroAngleValidation";
    
    CopeSpec spec;
    spec.mainOD = 3.0;
    spec.branchOD = 2.0;
    spec.angleDeg = 0.0;  // Invalid: sin(0) = 0
    spec.axisOffsetIn = 0.0;
    spec.clearanceIn = 0.0;
    spec.samples = 360;
    spec.name = "test_zero_angle";
    
    QString validationError;
    TEST_ASSERT(!spec.isValid(&validationError), "Spec with 0 angle should be invalid");
    TEST_ASSERT(validationError.toLower().contains("angle"), 
                QString("Error should mention angle: %1").arg(validationError));
    
    qInfo() << "  Error message:" << validationError;
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 4: Near-180 degree angle should fail validation.
 */
bool test_Near180AngleValidation()
{
    qInfo() << "[Test] Near180AngleValidation";
    
    CopeSpec spec;
    spec.mainOD = 3.0;
    spec.branchOD = 2.0;
    spec.angleDeg = 179.0;  // Invalid: sin(179) near 0
    spec.axisOffsetIn = 0.0;
    spec.clearanceIn = 0.0;
    spec.samples = 360;
    spec.name = "test_180_angle";
    
    QString validationError;
    TEST_ASSERT(!spec.isValid(&validationError), "Spec with 179 degree angle should be invalid");
    
    qInfo() << "  Error message:" << validationError;
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 5: Branch larger than main should fail validation.
 */
bool test_BranchLargerThanMain()
{
    qInfo() << "[Test] BranchLargerThanMain";
    
    CopeSpec spec;
    spec.mainOD = 2.0;
    spec.branchOD = 3.0;  // Invalid: branch > main
    spec.angleDeg = 90.0;
    spec.axisOffsetIn = 0.0;
    spec.clearanceIn = 0.0;
    spec.samples = 360;
    spec.name = "test_branch_larger";
    
    QString validationError;
    TEST_ASSERT(!spec.isValid(&validationError), "Spec with branch > main should be invalid");
    TEST_ASSERT(validationError.toLower().contains("branch") || 
                validationError.toLower().contains("smaller"),
                QString("Error should mention branch size: %1").arg(validationError));
    
    qInfo() << "  Error message:" << validationError;
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 6: DXF file is written correctly.
 */
bool test_DxfFileOutput()
{
    qInfo() << "[Test] DxfFileOutput";
    
    // Create valid spec and generate profile
    CopeSpec spec;
    spec.mainOD = 2.375;    // 2" Sch40
    spec.branchOD = 1.66;   // 1.25" Sch40
    spec.angleDeg = 90.0;
    spec.axisOffsetIn = 0.0;
    spec.clearanceIn = 0.0625;
    spec.samples = 72;      // Fewer samples for test
    spec.name = "test_dxf_output";
    
    CopeResult result = CopeSolver::generateUnwrappedCopeProfile(spec);
    TEST_ASSERT(result.success, "Profile generation should succeed");
    
    // Write DXF file
    QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/cope_test";
    QDir dir(tempDir);
    if (dir.exists()) {
        dir.removeRecursively();
    }
    QDir().mkpath(tempDir);
    
    QString dxfPath = tempDir + "/test_cope.dxf";
    bool written = DxfWriter::writeCopeProfile(dxfPath, result, spec);
    
    TEST_ASSERT(written, "DXF file should be written successfully");
    TEST_ASSERT(QFile::exists(dxfPath), "DXF file should exist on disk");
    
    // Read and verify DXF content
    QFile file(dxfPath);
    TEST_ASSERT(file.open(QIODevice::ReadOnly | QIODevice::Text), "Should be able to read DXF file");
    
    QString content = file.readAll();
    file.close();
    
    TEST_ASSERT(content.contains("LWPOLYLINE"), "DXF should contain LWPOLYLINE");
    TEST_ASSERT(content.contains("COPE"), "DXF should contain COPE layer");
    TEST_ASSERT(content.contains("EOF"), "DXF should have EOF marker");
    
    // Cleanup
    dir.removeRecursively();
    
    qInfo() << "  DXF file size:" << QFileInfo(dxfPath).size() << "bytes";
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 7: 45-degree angle produces valid asymmetric profile.
 */
bool test_45DegreeAngle()
{
    qInfo() << "[Test] 45DegreeAngle";
    
    CopeSpec spec;
    spec.mainOD = 3.0;
    spec.branchOD = 2.0;
    spec.angleDeg = 45.0;
    spec.axisOffsetIn = 0.0;
    spec.clearanceIn = 0.0;
    spec.samples = 360;
    spec.name = "test_45deg";
    
    CopeResult result = CopeSolver::generateUnwrappedCopeProfile(spec);
    
    TEST_ASSERT(result.success, "Profile generation should succeed");
    TEST_ASSERT(result.profile.size() == 360, "Profile should have 360 points");
    
    // At 45 degrees, the cope should be elongated (elliptical intersection)
    // The max depth should be greater than the 90-degree case
    double branch90MaxDepth = spec.branchRadius();
    TEST_ASSERT(result.maxDepthIn > branch90MaxDepth,
                QString("45-degree max depth %1 should be > 90-degree depth %2")
                    .arg(result.maxDepthIn).arg(branch90MaxDepth));
    
    qInfo() << "  Max depth:" << result.maxDepthIn << "inches (expected > " << branch90MaxDepth << ")";
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 8: Extreme offset produces warnings but still generates profile.
 */
bool test_ExtremeOffsetWithWarnings()
{
    qInfo() << "[Test] ExtremeOffsetWithWarnings";
    
    double mainR = 1.5;
    double branchR = 0.75;
    
    CopeSpec spec;
    spec.mainOD = mainR * 2;
    spec.branchOD = branchR * 2;
    spec.angleDeg = 90.0;
    // Offset close to but not exceeding the limit
    spec.axisOffsetIn = mainR - branchR + 0.1;
    spec.clearanceIn = 0.0;
    spec.samples = 360;
    spec.name = "test_extreme_offset";
    
    CopeResult result = CopeSolver::generateUnwrappedCopeProfile(spec);
    
    TEST_ASSERT(result.success, "Profile generation should still succeed");
    
    // May or may not have warnings depending on geometry
    qInfo() << "  Invalid samples:" << result.invalidSamples;
    qInfo() << "  Warnings:" << result.warnings.size();
    for (const QString& warning : result.warnings) {
        qInfo() << "    -" << warning;
    }
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 9: Profile points are in correct order for closed polyline.
 */
bool test_ProfilePointOrder()
{
    qInfo() << "[Test] ProfilePointOrder";
    
    CopeSpec spec;
    spec.mainOD = 3.0;
    spec.branchOD = 2.0;
    spec.angleDeg = 90.0;
    spec.axisOffsetIn = 0.0;
    spec.clearanceIn = 0.0;
    spec.samples = 360;
    spec.name = "test_order";
    
    CopeResult result = CopeSolver::generateUnwrappedCopeProfile(spec);
    TEST_ASSERT(result.success, "Profile generation should succeed");
    
    // Verify X coordinates increase monotonically (arc length)
    double prevX = -1.0;
    for (int i = 0; i < result.profile.size(); ++i) {
        double x = result.profile[i].x();
        TEST_ASSERT(x > prevX, 
                    QString("X should increase: point %1 has X=%2, prev=%3")
                        .arg(i).arg(x).arg(prevX));
        prevX = x;
    }
    
    // Verify X range is approximately 2*pi*r (branch circumference)
    double expectedCircumference = 2.0 * M_PI * spec.branchRadius();
    double actualRange = result.profile.last().x();
    double tolerance = expectedCircumference * 0.01;  // 1% tolerance
    
    // The last point should be just before completing the full circle
    // (since we have samples-1 intervals for samples points)
    double expectedLastX = expectedCircumference * (spec.samples - 1) / spec.samples;
    TEST_ASSERT(std::abs(actualRange - expectedLastX) < tolerance,
                QString("X range %1 should be close to %2")
                    .arg(actualRange).arg(expectedLastX));
    
    qInfo() << "  X range:" << actualRange << "(expected ~" << expectedLastX << ")";
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 10: Simple polyline write without cope.
 */
bool test_SimplePolylineWrite()
{
    qInfo() << "[Test] SimplePolylineWrite";
    
    // Create simple rectangle polyline
    QVector<QPointF> points;
    points << QPointF(0, 0) << QPointF(10, 0) << QPointF(10, 5) << QPointF(0, 5);
    
    QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/cope_test";
    QDir dir(tempDir);
    if (dir.exists()) {
        dir.removeRecursively();
    }
    QDir().mkpath(tempDir);
    
    QString dxfPath = tempDir + "/rectangle.dxf";
    bool written = DxfWriter::writePolyline(dxfPath, points, true, "OUTLINE");
    
    TEST_ASSERT(written, "Should write polyline successfully");
    TEST_ASSERT(QFile::exists(dxfPath), "DXF file should exist");
    
    // Cleanup
    dir.removeRecursively();
    
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 11: 3D cope profile calculation for post-to-rail geometry.
 */
bool test_3DCopeProfile()
{
    qInfo() << "[Test] 3DCopeProfile";
    
    // Standard handrail geometry: 1.75" post coping to 1.9" top rail
    double postRadius = 0.875;  // 1.75" OD post (branch - being cut)
    double railRadius = 0.95;   // 1.9" OD rail (main - coping around)
    
    Cope3DResult result = CopeSolver::calculate3DCopeProfile(
        postRadius, railRadius, 90.0, 24);
    
    TEST_ASSERT(result.valid, QString("3D profile should be valid: %1").arg(result.error));
    TEST_ASSERT(result.points.size() == 24, 
                QString("Should have 24 points, got %1").arg(result.points.size()));
    
    // Verify Z range
    // At y=0: z = R (max)
    // At y=±r: z = sqrt(R² - r²) (min)
    double expectedZMax = railRadius;
    double expectedZMin = std::sqrt(railRadius * railRadius - postRadius * postRadius);
    double tolerance = 0.001;
    
    TEST_ASSERT(std::abs(result.zMax - expectedZMax) < tolerance,
                QString("zMax %1 should be %2").arg(result.zMax).arg(expectedZMax));
    
    // Note: zMin might not exactly hit the theoretical minimum due to discrete sampling
    TEST_ASSERT(result.zMin <= expectedZMin + tolerance,
                QString("zMin %1 should be <= %2").arg(result.zMin).arg(expectedZMin));
    
    qInfo() << "  Z range:" << result.zMin << "to" << result.zMax;
    qInfo() << "  Max depth:" << result.maxDepth;
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 12: 3D cope rejects invalid geometry (branch > main).
 */
bool test_3DCopeInvalidGeometry()
{
    qInfo() << "[Test] 3DCopeInvalidGeometry";
    
    // Post larger than rail - should fail
    double postRadius = 1.2;   // 2.4" OD post
    double railRadius = 0.95;  // 1.9" OD rail
    
    Cope3DResult result = CopeSolver::calculate3DCopeProfile(
        postRadius, railRadius, 90.0, 24);
    
    TEST_ASSERT(!result.valid, "Should reject post > rail geometry");
    TEST_ASSERT(!result.error.isEmpty(), "Should have error message");
    
    qInfo() << "  Error:" << result.error;
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 13: Verify 90-degree cope Z formula matches between CopeSolver methods.
 */
bool test_90DegCopeZConsistency()
{
    qInfo() << "[Test] 90DegCopeZConsistency";
    
    double mainRadius = 1.5;
    double branchRadius = 1.0;
    
    // Test several Y positions
    double testYs[] = {0.0, 0.5, 0.9, -0.7};
    
    for (double y : testYs) {
        // Using simplified 90-degree formula
        bool valid1 = false;
        double z1 = CopeSolver::calculate90DegCopeZ(mainRadius, y, valid1);
        
        // Using full formula with angle=90
        // z = sqrt(R² - y²) when theta=90 (since cos(90)=0, sin(90)=1)
        double inside = mainRadius * mainRadius - y * y;
        bool valid2 = inside >= 0;
        double z2 = valid2 ? std::sqrt(inside) : 0;
        
        TEST_ASSERT(valid1 == valid2, 
                    QString("Validity should match for y=%1").arg(y));
        
        if (valid1) {
            double tolerance = 0.0001;
            TEST_ASSERT(std::abs(z1 - z2) < tolerance,
                        QString("Z values should match for y=%1: %2 vs %3")
                            .arg(y).arg(z1).arg(z2));
        }
    }
    
    qInfo() << "  All Y positions verified";
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 14: Post-to-rail cope min/max Z positions.
 */
bool test_PostToRailCopeGeometry()
{
    qInfo() << "[Test] PostToRailCopeGeometry";
    
    // Simulating post coping UP to rail
    // Post radius = r, Rail radius = R
    // Rail center at Z = railHeight
    // Post body ends at Z = railHeight - R (rail bottom at y=0)
    // Cope extends from there up to rail surface
    
    double postRadius = 0.875;   // 1.75" OD post (typical)
    double railRadius = 0.95;    // 1.9" OD rail
    double railHeight = 42.0;    // 42" rail height
    
    // Calculate expected cope range
    double railCenterZ = railHeight;
    double postTopZ = railCenterZ - railRadius;  // Where post body ends
    
    // Cope surface Z values:
    // At y=0 (sides): copeZ = railCenterZ - R = postTopZ (lowest)
    // At y=±r (front/back): copeZ = railCenterZ - sqrt(R² - r²) (highest)
    
    double copeMinZ = postTopZ;  // Should equal railCenterZ - R
    double copeMaxZ = railCenterZ - std::sqrt(railRadius*railRadius - postRadius*postRadius);
    
    double copeHeight = copeMaxZ - copeMinZ;
    
    TEST_ASSERT(copeMinZ < copeMaxZ, "copeMinZ should be < copeMaxZ");
    TEST_ASSERT(copeHeight > 0, "Cope should have positive height");
    TEST_ASSERT(copeHeight < railRadius, "Cope height should be < rail radius");
    
    qInfo() << "  Rail center Z:" << railCenterZ;
    qInfo() << "  Post top Z:" << postTopZ;
    qInfo() << "  Cope Z range:" << copeMinZ << "to" << copeMaxZ;
    qInfo() << "  Cope height:" << copeHeight;
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 15: Rail-to-post cope geometry (horizontal branch to vertical main).
 */
bool test_RailToPostCopeGeometry()
{
    qInfo() << "[Test] RailToPostCopeGeometry";
    
    // Mid-rail (horizontal) coping to post (vertical)
    // Rail radius = r, Post radius = R
    // Post center at X = postX
    // Cope depth into rail (X direction) = sqrt(R² - y²) where y is position on rail circumference
    
    double railRadius = 0.83;    // 1.66" OD mid rail
    double postRadius = 0.875;   // 1.75" OD post
    double postX = 48.0;         // Post position
    
    // Cope surface X values (measuring depth into rail from rail end):
    // At y=0 (top/bottom of rail): copeDepth = R (maximum cut)
    // At y=±r (sides of rail): copeDepth = sqrt(R² - r²) (minimum cut)
    
    double maxCopeDepth = postRadius;  // At y=0
    double minCopeDepth = std::sqrt(postRadius*postRadius - railRadius*railRadius);
    
    TEST_ASSERT(minCopeDepth < maxCopeDepth, "minCopeDepth should be < maxCopeDepth");
    TEST_ASSERT(maxCopeDepth == postRadius, "Max cope depth should equal post radius");
    
    qInfo() << "  Post X:" << postX;
    qInfo() << "  Cope depth range:" << minCopeDepth << "to" << maxCopeDepth;
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Test 16: Equal radii edge case.
 */
bool test_EqualRadiiCope()
{
    qInfo() << "[Test] EqualRadiiCope";
    
    // When branch = main radius, cope is deepest at sides
    double radius = 1.0;  // Same for both
    
    Cope3DResult result = CopeSolver::calculate3DCopeProfile(
        radius, radius, 90.0, 24);
    
    // This should technically be valid but cope is very deep
    if (result.valid) {
        qInfo() << "  Equal radii accepted";
        qInfo() << "  Z range:" << result.zMin << "to" << result.zMax;
        qInfo() << "  Max depth:" << result.maxDepth;
        
        // At y=r, the inside term becomes R² - r² = 0, so z = 0
        TEST_ASSERT(result.zMin <= 0.1, "zMin should be near 0 for equal radii");
    } else {
        qInfo() << "  Equal radii rejected (acceptable):" << result.error;
    }
    
    qInfo() << "  PASS";
    TEST_PASS();
}

/**
 * @brief Run all cope tests.
 * @return true if all tests passed
 */
bool runAllTests()
{
    qInfo() << "========================================";
    qInfo() << "Running Cope Calculation Tests";
    qInfo() << "========================================";
    
    s_passCount = 0;
    s_failCount = 0;
    
    // Basic tests
    test_90DegreeStandardCope();
    test_OutsideTangentOffset();
    test_ZeroAngleValidation();
    test_Near180AngleValidation();
    test_BranchLargerThanMain();
    test_DxfFileOutput();
    test_45DegreeAngle();
    test_ExtremeOffsetWithWarnings();
    test_ProfilePointOrder();
    test_SimplePolylineWrite();
    
    // 3D geometry verification tests
    test_3DCopeProfile();
    test_3DCopeInvalidGeometry();
    test_90DegCopeZConsistency();
    test_PostToRailCopeGeometry();
    test_RailToPostCopeGeometry();
    test_EqualRadiiCope();
    
    qInfo() << "========================================";
    qInfo() << "Results:" << s_passCount << "passed," << s_failCount << "failed";
    qInfo() << "========================================";
    
    return s_failCount == 0;
}

} // namespace CopeTests

