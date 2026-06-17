#include "ZoomTestHarness.h"
#include "../ui/BlueprintView.h"
#include "../core/DebugLogger.h"

#include <QGraphicsView>
#include <QFile>
#include <QTextStream>
#include <cmath>

ZoomTestHarness::ZoomTestHarness(BlueprintView* view, QObject* parent)
    : QObject(parent)
    , m_view(view)
{
}

QVector<ZoomTestHarness::TestResult> ZoomTestHarness::runAllTests()
{
    QVector<TestResult> results;
    
    DEBUG_LOG("TEST", "Starting zoom test suite");
    
    // Test 1: Zoom to small rect (simulating single word highlight)
    results.append(testZoomToRect(
        "Small rect (word)",
        QRectF(500, 500, 50, 20),  // Small word-sized rect
        0.35,
        -1  // -1 = calculate expected
    ));
    
    // Test 2: Zoom to medium rect (simulating line of text)
    results.append(testZoomToRect(
        "Medium rect (line)",
        QRectF(200, 300, 300, 25),
        0.35,
        -1
    ));
    
    // Test 3: Zoom to large rect (simulating paragraph)
    results.append(testZoomToRect(
        "Large rect (paragraph)",
        QRectF(100, 100, 600, 200),
        0.35,
        -1
    ));
    
    // Test 4: Zoom to very small rect (single character)
    results.append(testZoomToRect(
        "Tiny rect (character)",
        QRectF(800, 600, 10, 15),
        0.35,
        -1
    ));
    
    // Count results
    int passed = 0, failed = 0;
    for (const auto& r : results) {
        if (r.passed) passed++;
        else failed++;
    }
    
    DebugLogger::instance().log("TEST", "Test suite completed", 
        QVariantMap{{"passed", passed}, {"failed", failed}});
    
    emit allTestsCompleted(passed, failed);
    
    return results;
}

ZoomTestHarness::TestResult ZoomTestHarness::testZoomToRect(
    const QString& testName, const QRectF& rect, 
    double fillRatio, double expectedScale)
{
    TestResult result;
    result.testName = testName;
    result.inputRect = rect;
    
    emit testStarted(testName);
    
    DebugLogger::instance().log("TEST", "Running test", QVariantMap{
        {"name", testName},
        {"rect", QString("%1,%2,%3,%4").arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height())},
        {"fillRatio", fillRatio}
    });
    
    // Capture before state
    ZoomState before = captureState();
    
    // Perform zoom
    m_view->zoomToRect(rect, fillRatio);
    
    // Capture after state
    ZoomState after = captureState();
    result.actualScale = after.scale;
    result.actualVisibleArea = after.visibleSceneRect;
    
    // Calculate expected scale
    QSize viewportSize = m_view->viewport()->size();
    double scaleX = (viewportSize.width() * fillRatio) / rect.width();
    double scaleY = (viewportSize.height() * fillRatio) / rect.height();
    double calcExpectedScale = qMin(scaleX, scaleY);
    calcExpectedScale = qBound(0.5, calcExpectedScale, 4.0);
    
    result.expectedScale = (expectedScale > 0) ? expectedScale : calcExpectedScale;
    
    // Validation
    result.passed = validateZoom(rect, fillRatio);
    
    if (result.passed) {
        result.message = QString("Zoom correct: scale=%1, rect visible and properly sized")
            .arg(after.scale, 0, 'f', 2);
    } else {
        result.message = QString("Zoom incorrect: expected scale ~%1, got %2")
            .arg(result.expectedScale, 0, 'f', 2)
            .arg(result.actualScale, 0, 'f', 2);
    }
    
    DebugLogger::instance().log("TEST", result.passed ? "PASS" : "FAIL", QVariantMap{
        {"name", testName},
        {"message", result.message},
        {"expectedScale", result.expectedScale},
        {"actualScale", result.actualScale}
    });
    
    emit testCompleted(result);
    
    return result;
}

ZoomTestHarness::ZoomState ZoomTestHarness::captureState() const
{
    ZoomState state;
    
    if (!m_view) return state;
    
    // Get current transform
    QTransform t = m_view->transform();
    state.scale = t.m11();  // Assuming uniform scaling
    
    // Get visible scene rect
    state.visibleSceneRect = m_view->mapToScene(m_view->viewport()->rect()).boundingRect();
    
    // Get center point
    state.centerPoint = state.visibleSceneRect.center();
    
    // Get viewport size
    state.viewportSize = m_view->viewport()->size();
    
    return state;
}

bool ZoomTestHarness::validateZoom(const QRectF& rect, double fillRatio) const
{
    if (!m_view) return false;
    
    ZoomState state = captureState();
    
    // Check 1: Target rect is fully visible
    if (!state.visibleSceneRect.contains(rect)) {
        DEBUG_LOG("TEST", "FAIL: Target rect not fully visible");
        return false;
    }
    
    // Check 2: Scale is within expected range
    QSize viewportSize = m_view->viewport()->size();
    double expectedScaleX = (viewportSize.width() * fillRatio) / rect.width();
    double expectedScaleY = (viewportSize.height() * fillRatio) / rect.height();
    double expectedScale = qMin(expectedScaleX, expectedScaleY);
    expectedScale = qBound(0.5, expectedScale, 4.0);
    
    double tolerance = 0.1;  // 10% tolerance
    if (std::abs(state.scale - expectedScale) / expectedScale > tolerance) {
        DebugLogger::instance().log("TEST", "FAIL: Scale outside tolerance", QVariantMap{
            {"expected", expectedScale},
            {"actual", state.scale},
            {"tolerance", tolerance}
        });
        return false;
    }
    
    // Check 3: Target rect is reasonably centered
    QPointF visibleCenter = state.visibleSceneRect.center();
    QPointF targetCenter = rect.center();
    double maxOffset = qMin(state.visibleSceneRect.width(), state.visibleSceneRect.height()) * 0.3;
    
    double offsetX = std::abs(visibleCenter.x() - targetCenter.x());
    double offsetY = std::abs(visibleCenter.y() - targetCenter.y());
    
    if (offsetX > maxOffset || offsetY > maxOffset) {
        DebugLogger::instance().log("TEST", "FAIL: Target not centered", QVariantMap{
            {"offsetX", offsetX},
            {"offsetY", offsetY},
            {"maxAllowed", maxOffset}
        });
        return false;
    }
    
    return true;
}

QString ZoomTestHarness::generateReport(const QVector<TestResult>& results) const
{
    QString report;
    QTextStream stream(&report);
    
    stream << "========================================\n";
    stream << "         ZOOM TEST REPORT\n";
    stream << "========================================\n\n";
    
    int passed = 0, failed = 0;
    
    for (const auto& r : results) {
        stream << (r.passed ? "[PASS]" : "[FAIL]") << " " << r.testName << "\n";
        stream << "  " << r.message << "\n";
        stream << "  Input: " << r.inputRect.x() << "," << r.inputRect.y() 
               << " " << r.inputRect.width() << "x" << r.inputRect.height() << "\n";
        stream << "  Scale: expected=" << r.expectedScale 
               << ", actual=" << r.actualScale << "\n\n";
        
        if (r.passed) passed++;
        else failed++;
    }
    
    stream << "========================================\n";
    stream << "SUMMARY: " << passed << " passed, " << failed << " failed\n";
    stream << "========================================\n";
    
    return report;
}

void ZoomTestHarness::writeReportToFile(const QVector<TestResult>& results, const QString& path)
{
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream stream(&file);
        stream << generateReport(results);
        file.close();
        
        DebugLogger::instance().log("TEST", "Report written", QVariantMap{{"path", path}});
    }
}

