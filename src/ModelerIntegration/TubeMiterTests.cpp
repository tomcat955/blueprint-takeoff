#include "TubeMiter.h"
#include <QtTest/QtTest>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/**
 * @brief Unit tests for TubeMiter symmetric miter calculations.
 */
class TubeMiterTests : public QObject
{
    Q_OBJECT

private:
    static constexpr double TOLERANCE = 1e-9;
    
    bool fuzzyCompare(double a, double b, double tol = TOLERANCE) {
        return std::abs(a - b) < tol;
    }

private slots:
    /**
     * Test: 90° corner produces 45° miter angle
     */
    void test_90DegCornerMiterAngle()
    {
        double od = 2.0;  // 2" OD tube
        double thetaDeg = 90.0;
        
        TubeMiterResult result = TubeMiter::computeSymmetricTubeMiter(od, thetaDeg);
        
        QVERIFY2(fuzzyCompare(result.betaDeg, 45.0),
                 qPrintable(QString("Expected betaDeg=45, got %1").arg(result.betaDeg)));
        QVERIFY2(fuzzyCompare(result.betaRad, M_PI / 4.0),
                 qPrintable(QString("Expected betaRad=pi/4, got %1").arg(result.betaRad)));
    }
    
    /**
     * Test: deltaL equals OD for 90° corner (tan(45°) = 1)
     */
    void test_90DegDeltaLEqualsOD()
    {
        double od = 1.9;  // 1-1/2" Sch 40 pipe OD
        double thetaDeg = 90.0;
        
        TubeMiterResult result = TubeMiter::computeSymmetricTubeMiter(od, thetaDeg);
        
        // For 90° corner: deltaL = od * tan(45°) = od * 1 = od
        QVERIFY2(fuzzyCompare(result.deltaL, od),
                 qPrintable(QString("Expected deltaL=%1, got %2").arg(od).arg(result.deltaL)));
    }
    
    /**
     * Test: Setback at phi=0 equals zero (nose - shortest point)
     */
    void test_SetbackAtNoseIsZero()
    {
        double od = 2.0;
        double thetaDeg = 90.0;
        double phiRad = 0.0;  // Nose position
        
        double z = TubeMiter::miterSetbackAtWrap(od, thetaDeg, phiRad);
        
        QVERIFY2(fuzzyCompare(z, 0.0),
                 qPrintable(QString("Expected z(0)=0, got %1").arg(z)));
    }
    
    /**
     * Test: Setback at phi=pi equals OD for 90° corner (heel - longest point)
     */
    void test_SetbackAtHeelEqualsOD()
    {
        double od = 2.375;  // 2" Sch 40 pipe OD
        double thetaDeg = 90.0;
        double phiRad = M_PI;  // Heel position
        
        double z = TubeMiter::miterSetbackAtWrap(od, thetaDeg, phiRad);
        
        // For 90° corner: z(pi) = od * tan(45°) = od
        QVERIFY2(fuzzyCompare(z, od),
                 qPrintable(QString("Expected z(pi)=%1, got %2").arg(od).arg(z)));
    }
    
    /**
     * Test: Peak-to-valley difference in setback equals deltaL
     */
    void test_PeakToValleyEqualsDeltaL()
    {
        double od = 1.66;  // 1-1/4" Sch 40 pipe OD
        double thetaDeg = 90.0;
        
        TubeMiterResult params = TubeMiter::computeSymmetricTubeMiter(od, thetaDeg);
        
        double zMin = TubeMiter::miterSetbackAtWrap(od, thetaDeg, 0.0);      // phi=0
        double zMax = TubeMiter::miterSetbackAtWrap(od, thetaDeg, M_PI);     // phi=pi
        double difference = zMax - zMin;
        
        QVERIFY2(fuzzyCompare(difference, params.deltaL),
                 qPrintable(QString("Expected max-min=%1, got %2").arg(params.deltaL).arg(difference)));
    }
    
    /**
     * Test: Polyline has correct number of points (samples + 1 for closure)
     */
    void test_PolylinePointCount()
    {
        double od = 2.0;
        double thetaDeg = 90.0;
        int samples = 360;
        
        auto polyline = TubeMiter::generateMiterWrapPolyline(od, thetaDeg, samples);
        
        QVERIFY2(polyline.size() == static_cast<size_t>(samples + 1),
                 qPrintable(QString("Expected %1 points, got %2")
                           .arg(samples + 1).arg(polyline.size())));
    }
    
    /**
     * Test: Polyline is closed in phi space (first and last Y values match)
     */
    void test_PolylineIsClosed()
    {
        double od = 2.0;
        double thetaDeg = 90.0;
        int samples = 360;
        
        auto polyline = TubeMiter::generateMiterWrapPolyline(od, thetaDeg, samples);
        
        // At phi=0 and phi=2*pi, the setback should be the same (both are "nose")
        double yFirst = polyline.front().y;
        double yLast = polyline.back().y;
        
        QVERIFY2(fuzzyCompare(yFirst, yLast),
                 qPrintable(QString("Polyline not closed: y(0)=%1, y(2pi)=%2")
                           .arg(yFirst).arg(yLast)));
    }
    
    /**
     * Test: X coordinates span full circumference
     */
    void test_PolylineXSpansCircumference()
    {
        double od = 2.0;
        double thetaDeg = 90.0;
        int samples = 100;
        
        auto polyline = TubeMiter::generateMiterWrapPolyline(od, thetaDeg, samples);
        
        double expectedCircumference = M_PI * od;
        double xFirst = polyline.front().x;
        double xLast = polyline.back().x;
        
        QVERIFY2(fuzzyCompare(xFirst, 0.0),
                 qPrintable(QString("Expected x(0)=0, got %1").arg(xFirst)));
        QVERIFY2(fuzzyCompare(xLast, expectedCircumference),
                 qPrintable(QString("Expected x(2pi)=%1, got %2")
                           .arg(expectedCircumference).arg(xLast)));
    }
    
    /**
     * Test: Phase offset for TopRight is 0
     */
    void test_TopRightPhaseOffset()
    {
        double offset = TubeMiter::cornerPhaseOffsetRad(CornerSide::TopRight);
        
        QVERIFY2(fuzzyCompare(offset, 0.0),
                 qPrintable(QString("Expected TopRight offset=0, got %1").arg(offset)));
    }
    
    /**
     * Test: Phase offset for TopLeft is pi
     */
    void test_TopLeftPhaseOffset()
    {
        double offset = TubeMiter::cornerPhaseOffsetRad(CornerSide::TopLeft);
        
        QVERIFY2(fuzzyCompare(offset, M_PI),
                 qPrintable(QString("Expected TopLeft offset=pi, got %1").arg(offset)));
    }
    
    /**
     * Test: TopLeft and TopRight templates are phase-shifted versions of each other
     */
    void test_LeftRightTemplatesArePhaseShifted()
    {
        double od = 2.0;
        double thetaDeg = 90.0;
        int samples = 360;
        
        auto templateRight = TubeMiter::generateCornerMiterTemplate(od, thetaDeg, samples, CornerSide::TopRight);
        auto templateLeft = TubeMiter::generateCornerMiterTemplate(od, thetaDeg, samples, CornerSide::TopLeft);
        
        // At phi=0 for TopRight, y=0 (nose)
        // At phi=0 for TopLeft (which is phi=pi in base frame), y should be at heel
        double yRightAtNose = templateRight[0].y;
        double yLeftAtNose = templateLeft[0].y;
        
        QVERIFY2(fuzzyCompare(yRightAtNose, 0.0),
                 qPrintable(QString("Expected TopRight y(0)=0, got %1").arg(yRightAtNose)));
        QVERIFY2(fuzzyCompare(yLeftAtNose, od),
                 qPrintable(QString("Expected TopLeft y(0)=%1 (heel), got %2").arg(od).arg(yLeftAtNose)));
    }
    
    /**
     * Test: Different corner angles produce correct miter angles
     */
    void test_VariousCornerAngles()
    {
        double od = 2.0;
        
        // 60° corner -> 30° miter
        TubeMiterResult result60 = TubeMiter::computeSymmetricTubeMiter(od, 60.0);
        QVERIFY2(fuzzyCompare(result60.betaDeg, 30.0),
                 qPrintable(QString("60° corner: expected beta=30°, got %1").arg(result60.betaDeg)));
        
        // 120° corner -> 60° miter
        TubeMiterResult result120 = TubeMiter::computeSymmetricTubeMiter(od, 120.0);
        QVERIFY2(fuzzyCompare(result120.betaDeg, 60.0),
                 qPrintable(QString("120° corner: expected beta=60°, got %1").arg(result120.betaDeg)));
        
        // 45° corner -> 22.5° miter
        TubeMiterResult result45 = TubeMiter::computeSymmetricTubeMiter(od, 45.0);
        QVERIFY2(fuzzyCompare(result45.betaDeg, 22.5),
                 qPrintable(QString("45° corner: expected beta=22.5°, got %1").arg(result45.betaDeg)));
    }
    
    /**
     * Test: deltaL formula for non-90° angles
     */
    void test_DeltaLForVariousAngles()
    {
        double od = 2.0;
        
        // 60° corner: deltaL = od * tan(30°) = od * 0.57735...
        TubeMiterResult result60 = TubeMiter::computeSymmetricTubeMiter(od, 60.0);
        double expected60 = od * std::tan(30.0 * M_PI / 180.0);
        QVERIFY2(fuzzyCompare(result60.deltaL, expected60, 1e-6),
                 qPrintable(QString("60° corner: expected deltaL=%1, got %2")
                           .arg(expected60).arg(result60.deltaL)));
        
        // 120° corner: deltaL = od * tan(60°) = od * 1.732...
        TubeMiterResult result120 = TubeMiter::computeSymmetricTubeMiter(od, 120.0);
        double expected120 = od * std::tan(60.0 * M_PI / 180.0);
        QVERIFY2(fuzzyCompare(result120.deltaL, expected120, 1e-6),
                 qPrintable(QString("120° corner: expected deltaL=%1, got %2")
                           .arg(expected120).arg(result120.deltaL)));
    }
    
    /**
     * Test: Setback is symmetric around phi=pi
     * z(pi - alpha) should equal z(pi + alpha) for any alpha
     */
    void test_SetbackSymmetryAroundHeel()
    {
        double od = 2.0;
        double thetaDeg = 90.0;
        
        // Test several alpha values
        for (double alpha : {0.1, 0.5, 1.0, M_PI/4, M_PI/3}) {
            double z1 = TubeMiter::miterSetbackAtWrap(od, thetaDeg, M_PI - alpha);
            double z2 = TubeMiter::miterSetbackAtWrap(od, thetaDeg, M_PI + alpha);
            
            QVERIFY2(fuzzyCompare(z1, z2, 1e-9),
                     qPrintable(QString("Asymmetry at alpha=%1: z(pi-%1)=%2, z(pi+%1)=%3")
                               .arg(alpha).arg(z1).arg(z2)));
        }
    }
};

QTEST_MAIN(TubeMiterTests)
#include "TubeMiterTests.moc"

