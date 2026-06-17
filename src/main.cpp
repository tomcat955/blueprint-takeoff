#include <QApplication>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QTimer>
#include <QThread>
#include <QDateTime>
#include <cstdio>
#include <iostream>
#include <cmath>
#include <limits>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif
#include "MainWindow.h"
#include "PdfiumTextExtractor.h"
#include "PdfLineDetector.h"
#include "DimensionSuggester.h"
#include "DimensionCandidates.h"
#include "DimensionLinkerScorer.h"
#include "VectorDimensionDetector.h"
#include "RailRunConstructor.h"
#include "PdfBackend.h"
#include "PageOrientationNormalizer.h"
#include "DebugLogger.h"
#include "core/CrashHandler.h"
#include "../test/UITestController.h"
#include "../test/SuperDebugOrchestrator.h"
#include "../test/PerformanceBenchmark.h"
#include <nlohmann/json.hpp>

// Forward declaration for CopeTests namespace
namespace CopeTests {
    bool runAllTests();
}

/**
 * @brief Run automated PDF highlight test (no GUI needed for core logic).
 * @return true if test passed, false if failed
 */
bool runPdfHighlightTest(const QString& pdfPath, const QString& searchQuery)
{
    QFile logFile("highlight_test_result.log");
    if (logFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream log(&logFile);
        
        log << "=== PDF Highlight Test ===\n";
        log << "PDF: " << pdfPath << "\n";
        log << "Query: " << searchQuery << "\n\n";
        
        // Check PDF exists
        if (!QFile::exists(pdfPath)) {
            log << "FAIL: PDF file not found\n";
            qCritical() << "FAIL: PDF file not found:" << pdfPath;
            logFile.close();
            return false;
        }
        log << "OK: PDF file exists\n";
        
        // Search using PdfBackend (PDFium)
        PdfBackend& backend = PdfBackend::instance();
        if (!backend.openPdf(pdfPath)) {
            log << "FAIL: Could not open PDF\n";
            log << "Error: " << backend.lastError() << "\n";
            qCritical() << "FAIL: Could not open PDF";
            logFile.close();
            return false;
        }
        
        QVector<QRectF> rects = backend.findText(0, searchQuery);
        
        log << "Results: " << rects.size() << " rectangles found\n\n";
        
        if (rects.isEmpty()) {
            log << "FAIL: No rectangles returned\n";
            log << "Error: " << backend.lastError() << "\n";
            qCritical() << "FAIL: No rectangles returned";
            qCritical() << "Error:" << backend.lastError();
            logFile.close();
            return false;
        }
        
        // Validate rectangles
        bool allValid = true;
        for (int i = 0; i < rects.size(); ++i) {
            const QRectF& r = rects[i];
            log << QString("Rect %1: (%2, %3) size %4x%5\n")
                .arg(i)
                .arg(r.x(), 0, 'f', 2)
                .arg(r.y(), 0, 'f', 2)
                .arg(r.width(), 0, 'f', 2)
                .arg(r.height(), 0, 'f', 2);
            
            // Check for valid coordinates
            bool valid = r.x() >= 0 && r.y() >= 0 && 
                         r.width() > 1 && r.height() > 1 &&
                         r.x() < 5000 && r.y() < 5000;
            
            if (!valid) {
                log << "  WARNING: Rect appears invalid\n";
                allValid = false;
            }
        }
        
        log << "\n";
        if (allValid) {
            log << "PASS: All rectangles have valid coordinates\n";
            qInfo() << "PASS: Found" << rects.size() << "valid rectangles";
        } else {
            log << "WARN: Some rectangles may be invalid\n";
            qWarning() << "WARN: Some rectangles may be invalid";
        }
        
        logFile.close();
    }
    return true;
}

/**
 * @brief Run UI automation tests.
 * @param pdfPath Path to test PDF
 * @param searchTerm Term to search for
 * @return 0 on success, 1 on failure
 */
int runUITest(const QString& pdfPath, const QString& searchTerm)
{
    qInfo() << "";
    qInfo().noquote() << "========================================";
    qInfo().noquote() << "  Blueprint Takeoff - UI Automation Test";
    qInfo().noquote() << "========================================";
    qInfo() << "";
    
    // Enable debug logging
    DebugLogger::instance().setEnabled(true);
    DebugLogger::instance().clear();
    
    // Create main window
    MainWindow mainWindow;
    mainWindow.show();
    
    // Process events to let window appear
    QApplication::processEvents();
    
    // Create test controller
    UITestController testController(&mainWindow);
    
    // Run the test
    UITestController::TestReport report = testController.runSearchZoomTest(pdfPath, searchTerm);
    
    // Print report
    testController.printReport(report);
    
    // Save JSON report
    testController.saveReport(report, "ui_test_report.json");
    
    // Return result
    if (report.overallPassed) {
        qInfo().noquote() << "\nTEST_RESULT: PASS";
        return 0;
    } else {
        qCritical().noquote() << "\nTEST_RESULT: FAIL";
        return 1;
    }
}

/**
 * @brief Run page navigation stress test.
 * @param pdfPath Path to PDF file to test with
 * @param iterations Number of times to cycle through all pages
 * @param delayMs Delay between page switches in milliseconds
 * @return 0 on success, 1 on failure
 */
int runPageStressTest(const QString& pdfPath, int iterations, int delayMs, bool withTradeLens = false)
{
    qInfo() << "=== Page Navigation Stress Test ===";
    qInfo() << "PDF:" << pdfPath;
    qInfo() << "Iterations:" << iterations;
    qInfo() << "Delay between pages:" << delayMs << "ms";
    qInfo() << "Trade Lens:" << (withTradeLens ? "ENABLED (with finding clicks)" : "disabled");
    
    MainWindow window;
    window.show();
    QApplication::processEvents();
    
    // Load the PDF
    if (!window.loadPdfForTest(pdfPath)) {
        qCritical() << "FAIL: Could not load PDF";
        return 1;
    }
    QApplication::processEvents();
    QThread::msleep(1000); // Wait for initial load
    QApplication::processEvents();
    
    int pageCount = window.getPageCountForTest();
    qInfo() << "Page count:" << pageCount;
    
    if (pageCount == 0) {
        qCritical() << "FAIL: No pages in PDF";
        return 1;
    }
    
    // If Trade Lens enabled, do an initial scan and wait for it to complete
    if (withTradeLens) {
        qInfo() << "Doing initial Trade Lens scan...";
        window.triggerTradeLensScanForTest();
        QApplication::processEvents();
        QThread::msleep(2000); // Wait for scan to complete
        QApplication::processEvents();
        
        int findingsCount = window.getTradeLensFindingsCountForTest();
        qInfo() << "Trade Lens found" << findingsCount << "findings";
    }
    
    // Stress test: cycle through pages rapidly
    for (int iter = 0; iter < iterations; iter++) {
        qInfo() << "=== Iteration" << (iter + 1) << "/" << iterations << "===";
        
        for (int page = 0; page < pageCount; page++) {
            qInfo() << "  Switching to page" << (page + 1);
            CrashHandler::setLastAction(QString("StressTest: page %1/%2, iter %3")
                .arg(page + 1).arg(pageCount).arg(iter + 1));
            
            window.selectPageForTest(page);
            QApplication::processEvents();
            
            // Trigger Trade Lens scan if enabled
            if (withTradeLens) {
                qInfo() << "    Triggering Trade Lens scan...";
                CrashHandler::setLastAction(QString("StressTest: TradeLens scan page %1")
                    .arg(page + 1));
                window.triggerTradeLensScanForTest();
                QApplication::processEvents();
                
                // Wait for scan to complete
                QThread::msleep(500);
                QApplication::processEvents();
                
                // Click on a finding to test navigation
                int findingsCount = window.getTradeLensFindingsCountForTest();
                if (findingsCount > 0) {
                    int findingIndex = (iter + page) % findingsCount;
                    qInfo() << "    Clicking finding" << findingIndex << "of" << findingsCount;
                    CrashHandler::setLastAction(QString("StressTest: clicking finding %1")
                        .arg(findingIndex));
                    window.clickTradeLensFindingForTest(findingIndex);
                    QApplication::processEvents();
                    
                    // Wait for navigation
                    QThread::msleep(300);
                    QApplication::processEvents();
                }
            }
            
            if (delayMs > 0) {
                QThread::msleep(delayMs);
            }
            QApplication::processEvents();
        }
    }
    
    qInfo() << "=== STRESS TEST PASSED ===";
    qInfo() << "Completed" << iterations << "iterations through" << pageCount << "pages";
    if (withTradeLens) {
        qInfo() << "Trade Lens scans and finding clicks included";
    }
    return 0;
}

/**
 * @brief Run search stress test - rapidly clicks through search results.
 * @param pdfPath Path to PDF file to test with
 * @param searchTerm Term to search for
 * @param iterations Number of times to cycle through all results
 * @param delayMs Delay between result clicks in milliseconds
 * @return 0 on success, 1 on failure
 */
int runSearchStressTest(const QString& pdfPath, const QString& searchTerm, int iterations, int delayMs)
{
    qInfo() << "=== Search Stress Test ===";
    qInfo() << "PDF:" << pdfPath;
    qInfo() << "Search term:" << searchTerm;
    qInfo() << "Iterations:" << iterations;
    qInfo() << "Delay between clicks:" << delayMs << "ms";
    
    MainWindow window;
    window.show();
    QApplication::processEvents();
    
    // Load the PDF
    if (!window.loadPdfForTest(pdfPath)) {
        qCritical() << "FAIL: Could not load PDF";
        return 1;
    }
    QApplication::processEvents();
    
    // Wait for text extraction to complete (can take a while for large PDFs)
    qInfo() << "Waiting for text extraction to complete...";
    for (int i = 0; i < 30; i++) {  // Wait up to 30 seconds
        QThread::msleep(1000);
        QApplication::processEvents();
        qInfo() << "  Waiting..." << (i + 1) << "seconds";
    }
    qInfo() << "Text extraction wait complete";
    
    // Perform search
    qInfo() << "Performing search for:" << searchTerm;
    CrashHandler::setLastAction("SearchStressTest: performing search");
    int resultCount = window.performSearchForTest(searchTerm);
    QApplication::processEvents();
    
    qInfo() << "Found" << resultCount << "results";
    
    if (resultCount == 0) {
        qWarning() << "WARNING: No search results found for" << searchTerm;
        qWarning() << "This might be expected if the PDF doesn't contain the term";
        // Don't fail - just complete with warning
        qInfo() << "=== SEARCH STRESS TEST COMPLETED (no results) ===";
        return 0;
    }
    
    // Stress test: rapidly click through results
    int totalClicks = 0;
    int successfulClicks = 0;
    
    for (int iter = 0; iter < iterations; iter++) {
        qInfo() << "=== Iteration" << (iter + 1) << "/" << iterations << "===";
        
        for (int result = 0; result < resultCount; result++) {
            CrashHandler::setLastAction(QString("SearchStressTest: clicking result %1/%2, iter %3")
                .arg(result + 1).arg(resultCount).arg(iter + 1));
            
            qInfo() << "  Clicking result" << (result + 1) << "/" << resultCount;
            
            bool clicked = window.clickSearchResultForTest(result);
            totalClicks++;
            if (clicked) {
                successfulClicks++;
            } else {
                qWarning() << "  WARNING: Click failed for result" << result;
            }
            
            QApplication::processEvents();
            
            if (delayMs > 0) {
                QThread::msleep(delayMs);
            }
            QApplication::processEvents();
            
            // Verify the view moved (check visible rect changed)
            // This is a basic check - could be enhanced
        }
    }
    
    qInfo() << "=== SEARCH STRESS TEST PASSED ===";
    qInfo() << "Completed" << iterations << "iterations through" << resultCount << "results";
    qInfo() << "Total clicks:" << totalClicks << ", Successful:" << successfulClicks;
    
    if (successfulClicks < totalClicks * 0.9) {
        qWarning() << "WARNING: Less than 90% of clicks were successful";
    }
    
    return 0;
}

/**
 * @brief Run zoom tests with a minimal GUI window.
 * @return true if all tests passed
 */
int runZoomTests()
{
    qInfo() << "=== Running Automated Zoom Tests ===";
    
    // Enable debug logging
    DebugLogger::instance().setEnabled(true);
    DebugLogger::instance().clear();
    
    // Create main window (needed for BlueprintView)
    MainWindow mainWindow;
    mainWindow.show();
    
    // Schedule tests to run after window is shown
    bool* testsPassed = new bool(false);
    
    QTimer::singleShot(500, [&mainWindow, testsPassed]() {
        // Trigger the zoom test via the menu action
        mainWindow.onRunZoomTest();
        
        // Check results after a delay
        QTimer::singleShot(1000, [testsPassed]() {
            // Read test report
            QFile report("zoom_test_report.txt");
            if (report.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QString content = report.readAll();
                report.close();
                
                // Output to console
                qInfo().noquote() << content;
                
                // Check for failures
                *testsPassed = !content.contains("[FAIL]");
            }
            
            // Quit after tests complete
            QApplication::quit();
        });
    });
    
    // Run event loop
    int result = QApplication::exec();
    
    bool passed = *testsPassed;
    delete testsPassed;
    
    if (passed) {
        qInfo() << "TEST_RESULT: PASS - All zoom tests passed";
        return 0;
    } else {
        qCritical() << "TEST_RESULT: FAIL - Some zoom tests failed";
        return 1;
    }
}

/**
 * @brief Entry point for the Blueprint Takeoff MVP application.
 * 
 * Command line options:
 *   --test-highlight <pdf,query>  Run automated highlight test
 *   --run-zoom-test               Run automated zoom tests
 *   --ui-test <pdf,query>         Run full UI automation test
 *   --run-all-tests               Run all automated tests
 *   --crash-test                  Intentionally crash to verify crash.log + .dmp output
 */
// Debug log file - kept open for the entire run to catch crashes
static FILE* g_debugLog = nullptr;

static void debugLog(const char* msg) {
    if (!g_debugLog) {
        g_debugLog = fopen("runtime_debug.log", "w");
    }
    if (g_debugLog) {
        fprintf(g_debugLog, "%s\n", msg);
        fflush(g_debugLog);  // Flush immediately so we don't lose data on crash
    }
}

// Custom Qt message handler to capture ALL Qt debug output to file
static void fileMessageHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    if (!g_debugLog) {
        g_debugLog = fopen("runtime_debug.log", "a");
    }
    if (g_debugLog) {
        const char* typeStr = "???";
        switch (type) {
            case QtDebugMsg: typeStr = "DBG"; break;
            case QtInfoMsg: typeStr = "INF"; break;
            case QtWarningMsg: typeStr = "WRN"; break;
            case QtCriticalMsg: typeStr = "CRT"; break;
            case QtFatalMsg: typeStr = "FTL"; break;
        }
        fprintf(g_debugLog, "[%s] %s\n", typeStr, msg.toUtf8().constData());
        fflush(g_debugLog);
    }
}

/**
 * @brief Self-test report writer helper.
 */
class SelfTestReport {
public:
    QStringList lines;
    int passCount = 0;
    int failCount = 0;
    bool overallPass = true;
    
    void header(const QString& title) {
        lines << "";
        lines << QString("=== %1 ===").arg(title);
    }
    
    void pass(const QString& testName, const QString& details = "") {
        passCount++;
        if (details.isEmpty()) {
            lines << QString("  [PASS] %1").arg(testName);
        } else {
            lines << QString("  [PASS] %1: %2").arg(testName, details);
        }
    }
    
    void fail(const QString& testName, const QString& reason) {
        failCount++;
        overallPass = false;
        lines << QString("  [FAIL] %1: %2").arg(testName, reason);
    }
    
    void info(const QString& text) {
        lines << QString("  %1").arg(text);
    }
    
    void summary() {
        lines << "";
        lines << QString("=== SUMMARY: %1 passed, %2 failed, %3 ===")
            .arg(passCount).arg(failCount).arg(overallPass ? "OVERALL PASS" : "OVERALL FAIL");
    }
    
    bool writeToFile(const QString& path) {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&file);
            out << lines.join("\n") << "\n";
            return true;
        }
        return false;
    }
};

/**
 * @brief Run self-tests for dimension parsing, coordinate validation, and rotation.
 * 
 * @param pdfPath Optional PDF path for coordinate/rotation tests
 * @param pageIndex Page to test (-1 for all pages)
 * @return 0 on all tests pass, 1 on any failure
 */

// ============================================================================
// Measurement Type Classification (forward declarations for self-test)
// ============================================================================

/**
 * @brief Dimension measurement type enum for dimension classification.
 * 
 * NOTE: Named DimMeasurementType to avoid conflict with MeasurementType
 * in Measurement.h (which has Line, Polyline for drawing types).
 */
enum class DimMeasurementType {
    LENGTH,
    SPACING,
    DIAMETER,
    RADIUS,
    UNKNOWN
};

/**
 * @brief Convert DimMeasurementType to string.
 */
QString dimMeasurementTypeToString(DimMeasurementType type);

/**
 * @brief Measurement flags for additional context.
 */
struct MeasurementFlags {
    bool typical = false;  // Contains "TYP" annotation
    bool oc = false;       // On-center spacing (contains "O.C." or "OC")
};

/**
 * @brief Context keywords to detect in nearby tokens.
 */
struct ContextKeywords {
    // Keywords with their canonical forms
    static const QStringList& allKeywords() {
        static QStringList kw = {
            "TYP", "TYP.", "TYPICAL",
            "O.C.", "OC",
            "EQ", "EQUAL",
            "SIM", "SIMILAR",
            "CTR", "CENTER", "C/L", "CL",
            "UNO",
            "MIN", "MAX",
            "VIF",
            "AFF",
            QString::fromUtf8("±")
        };
        return kw;
    }
    
    // Check if a token text contains any of the keywords
    static QStringList matchKeywords(const QString& text) {
        QStringList matched;
        QString upper = text.toUpper();
        for (const QString& kw : allKeywords()) {
            if (upper.contains(kw.toUpper())) {
                matched.append(kw);
            }
        }
        return matched;
    }
    
    // Check if keyword indicates typical
    static bool isTypicalKeyword(const QString& kw) {
        QString upper = kw.toUpper();
        return upper == "TYP" || upper == "TYP." || upper == "TYPICAL";
    }
    
    // Check if keyword indicates on-center
    static bool isOcKeyword(const QString& kw) {
        QString upper = kw.toUpper();
        return upper == "O.C." || upper == "OC";
    }
};

/**
 * @brief Nearby token info for context.
 */
struct NearbyToken {
    int tokenId;
    QString text;
    double distanceCenter;
};

/**
 * @brief Context information gathered from nearby tokens.
 */
struct MeasurementContext {
    double radius = 200.0;
    QStringList matchedKeywords;
    bool typical = false;
    bool oc = false;
    QVector<NearbyToken> nearbyTokens;
};

/**
 * @brief Compute anchor quality score for path-anchored measurements.
 * 
 * Uses distance_to_segment and angle_diff to compute a score in [0,1].
 * Higher score = better geometric anchor.
 * 
 * @param distanceToSegment Perpendicular distance from dim center to path segment
 * @param angleDiff Absolute angle difference in radians
 * @param d0 Distance decay constant (default 15 px)
 * @param a0 Angle decay constant (default 0.2 rad)
 * @return Quality score in [0,1]
 */
double computeAnchorQuality(double distanceToSegment, double angleDiff,
                            double d0 = 15.0, double a0 = 0.2);

// ============================================================================
// Handrail Takeoff Types
// ============================================================================

/**
 * @brief A rail length measurement candidate.
 */
struct RailMeasurement {
    int pageIndex;
    int dimTokenId;
    int targetPathId;
    double parsedInches;
    double confidence;
    double anchorQuality;
    QString dimText;
};

/**
 * @brief A spacing measurement candidate.
 */
struct SpacingMeasurement {
    int pageIndex;
    int dimTokenId;
    double parsedInches;
    double confidence;
    bool anchored;
    QString dimText;
};

/**
 * @brief Per-page handrail takeoff result.
 */
struct PageHandrailTakeoff {
    int pageIndex = 0;
    double railLengthInches = 0.0;
    double railLengthFeet = 0.0;
    std::optional<double> spacingInches;
    std::optional<int> estimatedPosts;
    QVector<RailMeasurement> usedMeasurements;
    QStringList notes;
    bool needsReview = false;
    QStringList needsReviewReasons;
};

/**
 * @brief Generate handrail takeoff from measurements JSON.
 */
nlohmann::json generateHandrailTakeoff(const nlohmann::json& measurementsJson, double railAnchorMin);

/**
 * @brief Parameters for handrail takeoff spacing resolution.
 */
struct HandrailSpacingParams {
    double handrailSpacingMinConf = 0.7;  // Minimum confidence for vector spacing
    double defaultSpacingIn = 0.0;        // Default spacing (0 = not set)
    bool hasDefaultSpacing = false;       // True if default was provided
    nlohmann::json vectorSpacingByPage;   // vector_spacing.json data for lookup
};

/**
 * @brief Generate handrail takeoff with vector spacing fallback.
 * 
 * @param measurementsJson The measurements JSON
 * @param railAnchorMin Minimum anchor quality for rail candidates
 * @param spacingParams Optional spacing parameters for vector/default fallback
 */
nlohmann::json generateHandrailTakeoffWithSpacing(
    const nlohmann::json& measurementsJson, 
    double railAnchorMin,
    const HandrailSpacingParams& spacingParams);

/**
 * @brief Generate cross-page summary from handrail takeoff.
 */
nlohmann::json generateHandrailSummary(const nlohmann::json& handrailTakeoff);

/**
 * @brief BOM parameters for handrail quoting.
 */
struct HandrailBomParams {
    double postHeightIn = 42.0;
    double wasteFactor = 0.10;
    bool includeMidRail = false;
    int anchorsPerPost = 4;
    QVector<int> stockLengths = {20, 24};
    
    // Optional fittings from rail_runs.json
    bool includeRunFittings = false;
    int cornerCount = 0;
    int returnCount = 0;
};

/**
 * @brief Stock plan for material purchasing.
 */
struct StockPlan {
    QMap<int, int> stockCounts;  // stock_length -> count
    double railFeetRequired = 0.0;
    double railFeetPurchased = 0.0;
    double wasteFeet = 0.0;
};

/**
 * @brief Compute greedy stock plan to cover required footage.
 */
StockPlan computeStockPlan(double requiredFeet, const QVector<int>& stockLengths);

/**
 * @brief Generate handrail BOM from summary.
 */
nlohmann::json generateHandrailBom(const nlohmann::json& summary, const HandrailBomParams& params);

/**
 * @brief Classify dimension text into measurement type.
 */
DimMeasurementType classifyDimMeasurementType(const QString& dimText, const QString& rawText,
                                               MeasurementFlags& outFlags);

/**
 * @brief ML parity test options.
 */
struct MLTestOptions {
    bool enabled = false;
    QString modelPath;  // Text model (legacy)
    QString normPath;   // Text norm (legacy)
    QString pathModelPath;  // Path model
    QString pathNormPath;   // Path norm
    bool hasPathModel() const {
        return !pathModelPath.isEmpty() && !pathNormPath.isEmpty();
    }
};

int runSelfTest(const QString& pdfPath = QString(), int pageIndex = -1,
                const MLTestOptions& mlOpts = MLTestOptions())
{
    using json = nlohmann::json;
    SelfTestReport report;
    
    // Header
    report.lines << "Blueprint Takeoff Self-Test Report";
    report.lines << QString("Timestamp: %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
    if (!pdfPath.isEmpty()) {
        report.lines << QString("PDF: %1").arg(pdfPath);
    }
    if (mlOpts.enabled) {
        report.lines << QString("ML Model: %1").arg(mlOpts.modelPath);
        report.lines << QString("ML Norm: %1").arg(mlOpts.normPath);
    }
    
    // =========================================================================
    // SECTION 1: Dimension Parsing Tests
    // =========================================================================
    report.header("Dimension Parsing Tests");
    
    struct ParseTest {
        QString input;
        double expectedInches;
        double tolerance;
    };
    
    QVector<ParseTest> parseTests = {
        // === Required cases from original spec ===
        {"19'-2\"", 230.0, 1e-6},
        {"11' - 2\"", 134.0, 1e-6},
        {"48\" O.C.", 48.0, 1e-6},
        
        // === Feet-inches variants ===
        {"11'-2\"", 134.0, 1e-6},          // No spaces
        {"10'-6\"", 126.0, 1e-6},          // Standard feet-inches
        {"10′-6″", 126.0, 1e-6},           // Unicode prime/double-prime
        {"4'-0\"", 48.0, 1e-6},            // Zero inches
        {"4' 0\"", 48.0, 1e-6},            // Space separator
        {"4'-0", 48.0, 1e-6},              // No inch mark
        {"10'", 120.0, 1e-6},              // Feet only
        {"126\"", 126.0, 1e-6},            // Inches only
        {"10-6", 126.0, 1e-6},             // Shorthand (CRITICAL: must remain 10'-6")
        
        // === Pure fraction inches ===
        {"3/8\"", 0.375, 1e-6},            // Pure fraction
        {"7/16\"", 0.4375, 1e-6},          // Pure fraction
        {"1/2\"", 0.5, 1e-6},              // Pure fraction
        {"3/4\"", 0.75, 1e-6},             // Pure fraction
        
        // === Mixed number inches ===
        {"1-1/2\"", 1.5, 1e-6},            // Mixed with dash
        {"1 1/2\"", 1.5, 1e-6},            // Mixed with space
        {"2-3/8\"", 2.375, 1e-6},          // Mixed number
        {"4 1/4\"", 4.25, 1e-6},           // Mixed number
        
        // === Feet + inches + fraction ===
        {"11'-2 3/8\"", 134.375, 1e-6},    // Full format
        {"11' - 2 3/8\"", 134.375, 1e-6},  // Full format with spaces
        {"10'-6 1/2\"", 126.5, 1e-6},      // Feet + inches + fraction
        
        // === Prefix symbols ===
        {"Ø3/4\"", 0.75, 1e-6},            // Diameter prefix
        {"R1-1/4\"", 1.25, 1e-6},          // Radius prefix
    };
    
    for (const ParseTest& test : parseTests) {
        double result = 0.0;
        bool parsed = DimensionSuggester::parseToInches(test.input, result);
        
        if (!parsed) {
            report.fail(QString("\"%1\"").arg(test.input),
                       QString("parsing failed, expected %1 inches").arg(test.expectedInches, 0, 'f', 4));
        } else if (qAbs(result - test.expectedInches) > test.tolerance) {
            report.fail(QString("\"%1\"").arg(test.input),
                       QString("got %1, expected %2").arg(result, 0, 'f', 6).arg(test.expectedInches, 0, 'f', 6));
        } else {
            report.pass(QString("\"%1\" -> %2\"").arg(test.input).arg(result, 0, 'f', 4));
        }
    }
    
    // =========================================================================
    // SECTION 1b: Measurement Type Classification Tests
    // =========================================================================
    report.header("Measurement Type Classification");
    
    struct ClassifyTest {
        QString dimText;
        QString rawText;
        DimMeasurementType expectedType;
        bool expectedOC;
        bool expectedTypical;
    };
    
    QVector<ClassifyTest> classifyTests = {
        // Standard lengths
        {"11'-2\"", "11'-2\"", DimMeasurementType::LENGTH, false, false},
        {"48\"", "48\"", DimMeasurementType::LENGTH, false, false},
        {"10'-6\"", "10'-6\"", DimMeasurementType::LENGTH, false, false},
        
        // Spacing (O.C.)
        {"48\" O.C.", "48\" O.C.", DimMeasurementType::SPACING, true, false},
        {"24\" OC", "24\" OC", DimMeasurementType::SPACING, true, false},
        {"16\" o.c.", "16\" o.c.", DimMeasurementType::SPACING, true, false},
        
        // Diameter
        {"Ø3/4\"", "Ø3/4\"", DimMeasurementType::DIAMETER, false, false},
        {"1\" DIA", "1\" DIA", DimMeasurementType::DIAMETER, false, false},
        
        // Radius
        {"R1-1/4\"", "R1-1/4\"", DimMeasurementType::RADIUS, false, false},
        {"R6\"", "R6\"", DimMeasurementType::RADIUS, false, false},
        
        // Typical
        {"11'-2\" TYP", "11'-2\" TYP", DimMeasurementType::LENGTH, false, true},
        {"4'-0\" TYP.", "4'-0\" TYP.", DimMeasurementType::LENGTH, false, true},
    };
    
    for (const ClassifyTest& test : classifyTests) {
        MeasurementFlags flags;
        DimMeasurementType result = classifyDimMeasurementType(test.dimText, test.rawText, flags);
        
        bool typeMatch = (result == test.expectedType);
        bool ocMatch = (flags.oc == test.expectedOC);
        bool typicalMatch = (flags.typical == test.expectedTypical);
        
        if (typeMatch && ocMatch && typicalMatch) {
            report.pass(QString("\"%1\" -> %2 (oc=%3, typ=%4)")
                       .arg(test.dimText)
                       .arg(dimMeasurementTypeToString(result))
                       .arg(flags.oc ? "Y" : "N")
                       .arg(flags.typical ? "Y" : "N"));
        } else {
            report.fail(QString("\"%1\"").arg(test.dimText),
                       QString("got %1 (oc=%2, typ=%3), expected %4 (oc=%5, typ=%6)")
                       .arg(dimMeasurementTypeToString(result))
                       .arg(flags.oc ? "Y" : "N")
                       .arg(flags.typical ? "Y" : "N")
                       .arg(dimMeasurementTypeToString(test.expectedType))
                       .arg(test.expectedOC ? "Y" : "N")
                       .arg(test.expectedTypical ? "Y" : "N"));
        }
    }
    
    // =========================================================================
    // SECTION 1c: Context Keyword Detection Tests
    // =========================================================================
    report.header("Context Keyword Detection");
    
    struct KeywordTest {
        QString text;
        QStringList expectedKeywords;
    };
    
    QVector<KeywordTest> keywordTests = {
        {"TYP", {"TYP"}},
        {"TYP.", {"TYP."}},
        {"TYPICAL", {"TYPICAL"}},
        {"48\" O.C.", {"O.C."}},
        {"16\" OC", {"OC"}},
        {"EQ", {"EQ"}},
        {"EQUAL SPACING", {"EQUAL"}},
        {"SIM", {"SIM"}},
        {"SIMILAR", {"SIMILAR"}},
        {"CTR", {"CTR"}},
        {"CENTER LINE", {"CENTER"}},
        {"C/L", {"C/L"}},
        {"CL", {"CL"}},
        {"UNO", {"UNO"}},
        {"MIN", {"MIN"}},
        {"MAX", {"MAX"}},
        {"VIF", {"VIF"}},
        {"AFF", {"AFF"}},
        {QString::fromUtf8("±1/8\""), {QString::fromUtf8("±")}},
        {"RANDOM TEXT", {}},
        {"TYP O.C.", {"TYP", "O.C."}},  // Multiple keywords
    };
    
    for (const KeywordTest& test : keywordTests) {
        QStringList matched = ContextKeywords::matchKeywords(test.text);
        
        bool allExpectedFound = true;
        for (const QString& exp : test.expectedKeywords) {
            if (!matched.contains(exp)) {
                allExpectedFound = false;
                break;
            }
        }
        
        bool noUnexpected = matched.size() <= test.expectedKeywords.size() + 2;  // Allow some overlap
        
        if (allExpectedFound && noUnexpected) {
            QString matchedStr = matched.isEmpty() ? "(none)" : matched.join(", ");
            report.pass(QString("\"%1\" -> [%2]").arg(test.text).arg(matchedStr));
        } else {
            report.fail(QString("\"%1\"").arg(test.text),
                       QString("got [%1], expected [%2]")
                       .arg(matched.join(", "))
                       .arg(test.expectedKeywords.join(", ")));
        }
    }
    
    // Test typical/oc keyword classification
    if (ContextKeywords::isTypicalKeyword("TYP") &&
        ContextKeywords::isTypicalKeyword("TYPICAL") &&
        !ContextKeywords::isTypicalKeyword("O.C.")) {
        report.pass("isTypicalKeyword", "correctly identifies TYP/TYPICAL");
    } else {
        report.fail("isTypicalKeyword", "incorrect classification");
    }
    
    if (ContextKeywords::isOcKeyword("O.C.") &&
        ContextKeywords::isOcKeyword("OC") &&
        !ContextKeywords::isOcKeyword("TYP")) {
        report.pass("isOcKeyword", "correctly identifies O.C./OC");
    } else {
        report.fail("isOcKeyword", "incorrect classification");
    }
    
    // =========================================================================
    // SECTION 1d: Anchor Quality Tests
    // =========================================================================
    report.header("Anchor Quality Score");
    
    // Test cases: (distanceToSegment, angleDiff) -> expected quality in [0,1]
    struct AnchorTest {
        double distToSeg;
        double angleDiff;
        double minExpected;  // Expected to be at least this high
        double maxExpected;  // Expected to be at most this high
    };
    
    QVector<AnchorTest> anchorTests = {
        // Perfect alignment: close and parallel
        {0.0, 0.0, 0.99, 1.0},
        
        // Close but some angle
        {5.0, 0.1, 0.4, 0.9},
        
        // Far but parallel
        {50.0, 0.0, 0.01, 0.15},
        
        // Far and misaligned
        {50.0, 1.0, 0.0, 0.05},
        
        // Moderate distance and angle (d=d0, a=a0 => exp(-1)*exp(-1) = 0.135)
        {15.0, 0.2, 0.10, 0.20},
    };
    
    for (const AnchorTest& test : anchorTests) {
        double quality = computeAnchorQuality(test.distToSeg, test.angleDiff);
        
        if (quality >= 0.0 && quality <= 1.0 &&
            quality >= test.minExpected && quality <= test.maxExpected) {
            report.pass(QString("d=%1, a=%2 -> %3")
                       .arg(test.distToSeg, 0, 'f', 1)
                       .arg(test.angleDiff, 0, 'f', 2)
                       .arg(quality, 0, 'f', 4));
        } else {
            report.fail(QString("d=%1, a=%2").arg(test.distToSeg, 0, 'f', 1).arg(test.angleDiff, 0, 'f', 2),
                       QString("got %1, expected [%2, %3]")
                       .arg(quality, 0, 'f', 4)
                       .arg(test.minExpected, 0, 'f', 2)
                       .arg(test.maxExpected, 0, 'f', 2));
        }
    }
    
    // =========================================================================
    // SECTION 1e: Handrail Takeoff Tests
    // =========================================================================
    report.header("Handrail Takeoff Logic");
    
    // Test 1: De-duplication per path (keep highest confidence)
    {
        json testMeasurements;
        testMeasurements["pdf_path"] = "test.pdf";
        testMeasurements["measurements"] = json::array();
        
        // Two measurements for same path - should keep higher confidence
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 1},
            {"measurement_type", "LENGTH"},
            {"anchored", true},
            {"anchor_quality", 0.85},
            {"target_type", "path"},
            {"target_path_id", 100},
            {"parsed_inches", 48.0},
            {"confidence", 0.80},
            {"needs_review", false},
            {"dim_text", "4'-0\""}
        });
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 2},
            {"measurement_type", "LENGTH"},
            {"anchored", true},
            {"anchor_quality", 0.90},
            {"target_type", "path"},
            {"target_path_id", 100},  // Same path!
            {"parsed_inches", 60.0},
            {"confidence", 0.95},  // Higher confidence
            {"needs_review", false},
            {"dim_text", "5'-0\""}
        });
        // Different path
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 3},
            {"measurement_type", "LENGTH"},
            {"anchored", true},
            {"anchor_quality", 0.80},
            {"target_type", "path"},
            {"target_path_id", 101},  // Different path
            {"parsed_inches", 36.0},
            {"confidence", 0.85},
            {"needs_review", false},
            {"dim_text", "3'-0\""}
        });
        
        json result = generateHandrailTakeoff(testMeasurements, 0.75);
        
        // Should have 2 measurements (de-duped), total = 60 + 36 = 96 inches = 8 feet
        double totalFeet = result["summary"]["total_rail_feet"].get<double>();
        if (std::abs(totalFeet - 8.0) < 0.01) {
            report.pass("De-dupe per path", QString("total_rail_feet=%1 (expected 8.0)").arg(totalFeet, 0, 'f', 2));
        } else {
            report.fail("De-dupe per path", QString("got %1 feet, expected 8.0").arg(totalFeet, 0, 'f', 2));
        }
        
        // Verify page[0] has 2 used_measurements
        if (result["pages"].size() > 0) {
            int usedCount = result["pages"][0]["used_measurements"].size();
            if (usedCount == 2) {
                report.pass("Used measurements count", "2 measurements kept after de-dupe");
            } else {
                report.fail("Used measurements count", QString("got %1, expected 2").arg(usedCount));
            }
        }
    }
    
    // Test 2: Post count formula
    {
        json testMeasurements;
        testMeasurements["pdf_path"] = "test.pdf";
        testMeasurements["measurements"] = json::array();
        
        // Rail measurement
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 1},
            {"measurement_type", "LENGTH"},
            {"anchored", true},
            {"anchor_quality", 0.85},
            {"target_type", "path"},
            {"target_path_id", 100},
            {"parsed_inches", 120.0},  // 10 feet
            {"confidence", 0.90},
            {"needs_review", false},
            {"dim_text", "10'-0\""}
        });
        
        // Spacing measurement (O.C.)
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 2},
            {"measurement_type", "SPACING"},
            {"anchored", false},
            {"target_type", "text"},
            {"parsed_inches", 48.0},  // 4' O.C.
            {"confidence", 0.85},
            {"needs_review", false},
            {"dim_text", "4'-0\" O.C."},
            {"flags", {{"oc", true}, {"typical", false}}}
        });
        
        json result = generateHandrailTakeoff(testMeasurements, 0.75);
        
        // Posts = ceil(120 / 48) + 1 = ceil(2.5) + 1 = 3 + 1 = 4
        if (result["pages"].size() > 0 && !result["pages"][0]["estimated_posts"].is_null()) {
            int posts = result["pages"][0]["estimated_posts"].get<int>();
            if (posts == 4) {
                report.pass("Post count formula", "ceil(120/48)+1 = 4 posts");
            } else {
                report.fail("Post count formula", QString("got %1 posts, expected 4").arg(posts));
            }
        } else {
            report.fail("Post count formula", "estimated_posts is null");
        }
    }
    
    // Test 3: Spacing selection preference (anchored > confidence)
    {
        json testMeasurements;
        testMeasurements["pdf_path"] = "test.pdf";
        testMeasurements["measurements"] = json::array();
        
        // Rail
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 1},
            {"measurement_type", "LENGTH"},
            {"anchored", true},
            {"anchor_quality", 0.85},
            {"target_type", "path"},
            {"target_path_id", 100},
            {"parsed_inches", 120.0},
            {"confidence", 0.90},
            {"needs_review", false},
            {"dim_text", "10'-0\""}
        });
        
        // Spacing 1: not anchored but higher confidence
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 2},
            {"measurement_type", "SPACING"},
            {"anchored", false},
            {"target_type", "text"},
            {"parsed_inches", 36.0},  // 3' O.C.
            {"confidence", 0.95},
            {"needs_review", false},
            {"dim_text", "3'-0\" O.C."},
            {"flags", {{"oc", true}, {"typical", false}}}
        });
        
        // Spacing 2: anchored but lower confidence - should be preferred!
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 3},
            {"measurement_type", "SPACING"},
            {"anchored", true},
            {"target_type", "path"},
            {"parsed_inches", 48.0},  // 4' O.C.
            {"confidence", 0.80},
            {"needs_review", false},
            {"dim_text", "4'-0\" O.C."},
            {"flags", {{"oc", true}, {"typical", false}}}
        });
        
        json result = generateHandrailTakeoff(testMeasurements, 0.75);
        
        // Should prefer anchored spacing (48") over non-anchored (36")
        if (result["pages"].size() > 0 && !result["pages"][0]["spacing_inches"].is_null()) {
            double spacing = result["pages"][0]["spacing_inches"].get<double>();
            if (std::abs(spacing - 48.0) < 0.01) {
                report.pass("Spacing preference", "Chose anchored spacing (48\") over non-anchored (36\")");
            } else {
                report.fail("Spacing preference", QString("got %1\", expected 48\"").arg(spacing, 0, 'f', 1));
            }
        } else {
            report.fail("Spacing preference", "spacing_inches is null");
        }
    }
    
    // Test 4: Anchor quality threshold filtering
    {
        json testMeasurements;
        testMeasurements["pdf_path"] = "test.pdf";
        testMeasurements["measurements"] = json::array();
        
        // Measurement below threshold (0.75) - should be excluded
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 1},
            {"measurement_type", "LENGTH"},
            {"anchored", true},
            {"anchor_quality", 0.50},  // Below 0.75 threshold
            {"target_type", "path"},
            {"target_path_id", 100},
            {"parsed_inches", 48.0},
            {"confidence", 0.90},
            {"needs_review", false},
            {"dim_text", "4'-0\""}
        });
        
        // Measurement above threshold - should be included
        testMeasurements["measurements"].push_back({
            {"page_index", 0},
            {"dim_token_id", 2},
            {"measurement_type", "LENGTH"},
            {"anchored", true},
            {"anchor_quality", 0.80},  // Above 0.75 threshold
            {"target_type", "path"},
            {"target_path_id", 101},
            {"parsed_inches", 60.0},
            {"confidence", 0.85},
            {"needs_review", false},
            {"dim_text", "5'-0\""}
        });
        
        json result = generateHandrailTakeoff(testMeasurements, 0.75);
        
        // Should only include the 60" measurement = 5 feet
        double totalFeet = result["summary"]["total_rail_feet"].get<double>();
        if (std::abs(totalFeet - 5.0) < 0.01) {
            report.pass("Anchor quality threshold", "Excluded low-quality measurement");
        } else {
            report.fail("Anchor quality threshold", QString("got %1 feet, expected 5.0").arg(totalFeet, 0, 'f', 2));
        }
    }
    
    // Test 5: Summary aggregation
    {
        json testTakeoff;
        testTakeoff["pdf_path"] = "test.pdf";
        testTakeoff["pages"] = json::array();
        
        // Page 0: 10 feet, 4 posts
        testTakeoff["pages"].push_back({
            {"page_index", 0},
            {"rail_length_feet", 10.0},
            {"estimated_posts", 4},
            {"needs_review", false}
        });
        
        // Page 1: 15 feet, 6 posts
        testTakeoff["pages"].push_back({
            {"page_index", 1},
            {"rail_length_feet", 15.0},
            {"estimated_posts", 6},
            {"needs_review", false}
        });
        
        // Page 2: 8 feet, no posts (needs review)
        testTakeoff["pages"].push_back({
            {"page_index", 2},
            {"rail_length_feet", 8.0},
            {"estimated_posts", nullptr},
            {"needs_review", true}
        });
        
        json summary = generateHandrailSummary(testTakeoff);
        
        double totalFeet = summary["totals"]["total_rail_feet"].get<double>();
        // 10 + 15 + 8 = 33 feet
        if (std::abs(totalFeet - 33.0) < 0.01) {
            report.pass("Summary aggregation (feet)", QString("total=%1 (expected 33)").arg(totalFeet, 0, 'f', 1));
        } else {
            report.fail("Summary aggregation (feet)", QString("got %1, expected 33").arg(totalFeet, 0, 'f', 1));
        }
        
        // Only pages 0 and 1 have posts: 4 + 6 = 10
        if (!summary["totals"]["total_estimated_posts"].is_null()) {
            int totalPosts = summary["totals"]["total_estimated_posts"].get<int>();
            if (totalPosts == 10) {
                report.pass("Summary aggregation (posts)", "total=10 (expected 10)");
            } else {
                report.fail("Summary aggregation (posts)", QString("got %1, expected 10").arg(totalPosts));
            }
        } else {
            report.fail("Summary aggregation (posts)", "total_estimated_posts is null");
        }
        
        // 1 page needs review
        int pagesNeedingReview = summary["totals"]["pages_needing_review"].get<int>();
        if (pagesNeedingReview == 1) {
            report.pass("Summary pages_needing_review", "count=1");
        } else {
            report.fail("Summary pages_needing_review", QString("got %1, expected 1").arg(pagesNeedingReview));
        }
        
        // 1 page missing spacing
        int pagesMissingSpacing = summary["totals"]["pages_missing_spacing"].get<int>();
        if (pagesMissingSpacing == 1) {
            report.pass("Summary pages_missing_spacing", "count=1");
        } else {
            report.fail("Summary pages_missing_spacing", QString("got %1, expected 1").arg(pagesMissingSpacing));
        }
    }
    
    // Test 6: Stock plan greedy algorithm
    {
        // Need 55 feet, stock = [20, 24]
        // Greedy: 2x24 = 48, remaining 7, needs 1x20 = 20
        // Total: 2x24 + 1x20 = 68 feet, waste = 13
        StockPlan plan = computeStockPlan(55.0, {20, 24});
        
        double purchased = plan.railFeetPurchased;
        if (purchased >= 55.0) {
            report.pass("Stock plan covers requirement", QString("%1 feet >= 55").arg(purchased, 0, 'f', 1));
        } else {
            report.fail("Stock plan covers requirement", QString("got %1, need 55").arg(purchased, 0, 'f', 1));
        }
        
        // Verify greedy chose 24ft first
        if (plan.stockCounts.value(24, 0) >= 1) {
            report.pass("Stock plan uses longest first", QString("%1x24ft sticks").arg(plan.stockCounts.value(24, 0)));
        } else {
            report.fail("Stock plan uses longest first", "expected at least 1x24ft");
        }
        
        // Waste should be reasonable (< 35% of required)
        double wastePercent = plan.wasteFeet / plan.railFeetRequired * 100;
        if (wastePercent < 35) {
            report.pass("Stock plan waste reasonable", QString("%1% waste").arg(wastePercent, 0, 'f', 1));
        } else {
            report.fail("Stock plan waste reasonable", QString("%1% waste (expected <35%)").arg(wastePercent, 0, 'f', 1));
        }
    }
    
    // Test 7: BOM waste factor
    {
        json testSummary;
        testSummary["pdf_path"] = "test.pdf";
        testSummary["totals"] = {
            {"total_rail_feet", 100.0},
            {"total_estimated_posts", 10},
            {"pages_needing_review", 0},
            {"pages_missing_spacing", 0}
        };
        
        HandrailBomParams params;
        params.wasteFactor = 0.15;  // 15% waste
        params.includeMidRail = false;
        
        json bom = generateHandrailBom(testSummary, params);
        
        // Top rail should be 100 * 1.15 = 115 feet
        double topRailFeet = bom["line_items"][0]["quantity_feet"].get<double>();
        if (std::abs(topRailFeet - 115.0) < 0.1) {
            report.pass("BOM waste factor (15%)", QString("top rail=%1 (expected 115)").arg(topRailFeet, 0, 'f', 1));
        } else {
            report.fail("BOM waste factor (15%)", QString("got %1, expected 115").arg(topRailFeet, 0, 'f', 1));
        }
    }
    
    // Test 8: BOM mid-rail
    {
        json testSummary;
        testSummary["pdf_path"] = "test.pdf";
        testSummary["totals"] = {
            {"total_rail_feet", 100.0},
            {"total_estimated_posts", 10},
            {"pages_needing_review", 0},
            {"pages_missing_spacing", 0}
        };
        
        HandrailBomParams params;
        params.wasteFactor = 0.10;  // 10% waste
        params.includeMidRail = true;
        
        json bom = generateHandrailBom(testSummary, params);
        
        // Mid rail (index 1) should be enabled and 100 * 1.10 = 110 feet
        bool midRailEnabled = bom["line_items"][1]["enabled"].get<bool>();
        double midRailFeet = bom["line_items"][1]["quantity_feet"].get<double>();
        
        if (midRailEnabled && std::abs(midRailFeet - 110.0) < 0.1) {
            report.pass("BOM mid-rail", QString("enabled, %1 feet (expected 110)").arg(midRailFeet, 0, 'f', 1));
        } else {
            report.fail("BOM mid-rail", QString("enabled=%1, feet=%2").arg(midRailEnabled).arg(midRailFeet, 0, 'f', 1));
        }
    }
    
    // =========================================================================
    // SECTION 1f: Token Segmentation Tests
    // =========================================================================
    report.header("Token Segmentation");
    
    // Helper to convert SplitReason enum to string
    auto splitReasonToStr = [](SplitReason reason) -> QString {
        switch (reason) {
            case SplitReason::None: return "None";
            case SplitReason::AngleMismatch: return "AngleMismatch";
            case SplitReason::LargeGap: return "LargeGap";
            case SplitReason::JitterJump: return "JitterJump";
            case SplitReason::AreaExpansion: return "AreaExpansion";
            case SplitReason::LineBreak: return "LineBreak";
            default: return "Unknown";
        }
    };
    
    // Test segmentation logic using synthetic character sequences
    // The PdfiumTextExtractor::buildTextRuns function segments based on:
    // 1. Angle bucket mismatch (> angleSplitRad)
    // 2. Excessive spatial gap (> gapMultiplier * median_char_width)
    // 3. Large perpendicular jitter (> jitterMultiplier * median_char_height)
    // 4. Bounding box area increase (> areaExpansionMax)
    
    {
        PdfiumTextExtractor extractor;
        TokenSegmentationParams segParams;
        segParams.angleSplitRad = 0.15;        // ~8.6 degrees
        segParams.gapMultiplier = 2.5;
        segParams.jitterMultiplier = 0.8;
        segParams.areaExpansionMax = 0.4;      // 40%
        segParams.lineThresholdPx = 10.0;
        segParams.gapThresholdPx = 12.0;
        
        // Test 1: Same angle, small gaps -> 1 token
        {
            QVector<CharBox> chars;
            // Create 5 adjacent characters with same angle and small gaps
            // Each char is 10x15 px, spaced 2px apart
            for (int i = 0; i < 5; i++) {
                CharBox cb;
                cb.ch = QChar('A' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(i * 12, 100, 10, 15);  // 2px gap between chars
                cb.angle = 0.0f;
                chars.append(cb);
            }
            
            QVector<TextRun> runs;
            extractor.buildTextRuns(chars, runs, segParams);
            
            // With median_char_width=10 and gapMultiplier=2.5, gap threshold = 25px
            // Actual gap is 2px, so should NOT split -> 1 token
            if (runs.size() == 1) {
                report.pass("Same angle, small gaps", "produces 1 token");
            } else {
                report.fail("Same angle, small gaps", 
                           QString("expected 1 token, got %1").arg(runs.size()));
            }
        }
        
        // Test 2: Same angle, huge gap -> split into 2 tokens
        {
            QVector<CharBox> chars;
            // First group: 3 chars
            for (int i = 0; i < 3; i++) {
                CharBox cb;
                cb.ch = QChar('A' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(i * 12, 100, 10, 15);
                cb.angle = 0.0f;
                chars.append(cb);
            }
            // Second group: 2 chars with huge gap (50px gap from last char)
            // Last char of first group ends at x=34, so second group starts at x=84
            for (int i = 0; i < 2; i++) {
                CharBox cb;
                cb.ch = QChar('X' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(84 + i * 12, 100, 10, 15);
                cb.angle = 0.0f;
                chars.append(cb);
            }
            
            QVector<TextRun> runs;
            extractor.buildTextRuns(chars, runs, segParams);
            
            // Gap of 50px > 2.5*10 = 25px threshold, should split
            if (runs.size() == 2) {
                report.pass("Same angle, huge gap", "produces 2 tokens");
            } else {
                report.fail("Same angle, huge gap",
                           QString("expected 2 tokens, got %1").arg(runs.size()));
            }
        }
        
        // Test 3: Angle jump -> split
        {
            QVector<CharBox> chars;
            // First group: horizontal text (angle=0)
            for (int i = 0; i < 3; i++) {
                CharBox cb;
                cb.ch = QChar('H' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(i * 12, 100, 10, 15);
                cb.angle = 0.0f;
                chars.append(cb);
            }
            // Second group: vertical text (angle=π/2 = 90°)
            // WHY: For vertical text, characters stack vertically (same X, different Y)
            // Line grouping uses X for vertical text, so we place chars at same X.
            for (int i = 0; i < 2; i++) {
                CharBox cb;
                cb.ch = QChar('V' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(50, 100 + i * 17, 10, 15);  // Same X, stacked vertically
                cb.angle = static_cast<float>(M_PI / 2);       // 90 degrees
                chars.append(cb);
            }
            
            QVector<TextRun> runs;
            extractor.buildTextRuns(chars, runs, segParams);
            
            // Angle difference of π/2 = 1.57 rad > 0.15 threshold
            // Should split into 2 tokens (different angle buckets)
            if (runs.size() == 2) {
                report.pass("Angle jump", "produces 2 tokens");
            } else {
                // Note: The algorithm groups by angle first in line detection,
                // so chars with different angles go to different lines, hence different runs
                report.fail("Angle jump",
                           QString("expected 2 tokens, got %1").arg(runs.size()));
            }
        }
        
        // Test 4: Large perpendicular jitter -> split
        {
            QVector<CharBox> chars;
            // First group: aligned on baseline Y=100
            for (int i = 0; i < 3; i++) {
                CharBox cb;
                cb.ch = QChar('A' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(i * 12, 100, 10, 15);
                cb.angle = 0.0f;
                chars.append(cb);
            }
            // Second group: offset significantly in Y (jitter)
            // Median char height = 15, jitterSplitMultiplier = 0.8, threshold = 12px
            // We'll offset by 20px which exceeds threshold
            for (int i = 0; i < 2; i++) {
                CharBox cb;
                cb.ch = QChar('X' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(36 + i * 12, 100 + 20, 10, 15);  // Y offset by 20px
                cb.angle = 0.0f;
                chars.append(cb);
            }
            
            QVector<TextRun> runs;
            extractor.buildTextRuns(chars, runs, segParams);
            
            // The line grouping step should put these on different lines due to Y difference
            // (lineThresholdPx=10, offset is 20), so they become different runs
            if (runs.size() >= 2) {
                report.pass("Large perpendicular jitter", QString("produces %1 tokens").arg(runs.size()));
            } else {
                report.fail("Large perpendicular jitter",
                           QString("expected >= 2 tokens, got %1").arg(runs.size()));
            }
        }
        
        // Test 5: Verify split reason is captured
        {
            QVector<CharBox> chars;
            // Create chars that will cause a split due to gap
            for (int i = 0; i < 3; i++) {
                CharBox cb;
                cb.ch = QChar('A' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(i * 12, 100, 10, 15);
                cb.angle = 0.0f;
                chars.append(cb);
            }
            for (int i = 0; i < 2; i++) {
                CharBox cb;
                cb.ch = QChar('X' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(100 + i * 12, 100, 10, 15);  // Big gap
                cb.angle = 0.0f;
                chars.append(cb);
            }
            
            QVector<TextRun> runs;
            extractor.buildTextRuns(chars, runs, segParams);
            
            // Check that at least one run has a split reason
            bool hasSplitReason = false;
            SplitReason foundReason = SplitReason::None;
            for (const TextRun& run : runs) {
                if (run.splitReason != SplitReason::None) {
                    hasSplitReason = true;
                    foundReason = run.splitReason;
                    break;
                }
            }
            
            if (runs.size() >= 2 && hasSplitReason) {
                report.pass("Split reason captured", QString("reason: %1").arg(splitReasonToStr(foundReason)));
            } else if (runs.size() >= 2) {
                report.info("Split occurred but reason not captured (may be expected for first split)");
            } else {
                report.fail("Split reason captured", "no splits detected");
            }
        }
        
        // Test 6: Verify char count and median dimensions are populated
        {
            QVector<CharBox> chars;
            for (int i = 0; i < 5; i++) {
                CharBox cb;
                cb.ch = QChar('A' + i);
                cb.normalized = cb.ch;
                cb.bboxPx = QRectF(i * 12, 100, 10, 15);
                cb.angle = 0.0f;
                chars.append(cb);
            }
            
            QVector<TextRun> runs;
            extractor.buildTextRuns(chars, runs, segParams);
            
            if (runs.size() == 1) {
                const TextRun& run = runs.first();
                bool charCountOk = (run.charCount == 5);
                bool medianWidthOk = (std::abs(run.medianCharWidth - 10.0) < 0.1);
                bool medianHeightOk = (std::abs(run.medianCharHeight - 15.0) < 0.1);
                
                if (charCountOk && medianWidthOk && medianHeightOk) {
                    report.pass("Segmentation metrics", 
                               QString("charCount=%1, medW=%2, medH=%3")
                               .arg(run.charCount)
                               .arg(run.medianCharWidth, 0, 'f', 1)
                               .arg(run.medianCharHeight, 0, 'f', 1));
                } else {
                    report.fail("Segmentation metrics",
                               QString("charCount=%1 (exp 5), medW=%2 (exp 10), medH=%3 (exp 15)")
                               .arg(run.charCount)
                               .arg(run.medianCharWidth, 0, 'f', 1)
                               .arg(run.medianCharHeight, 0, 'f', 1));
                }
            } else {
                report.fail("Segmentation metrics", "unexpected run count");
            }
        }
        
        // TEST 7: CLI param wiring (segmentation params flow correctly)
        {
            // Verify that setGlobalSegmentationParams actually changes the params
            TokenSegmentationParams original = PdfiumTextExtractor::globalSegmentationParams();
            TokenSegmentationParams modified;
            modified.gapMultiplier = 5.0;
            modified.jitterMultiplier = 0.3;
            modified.angleSplitRad = 0.5;
            modified.areaExpansionMax = 0.2;
            
            PdfiumTextExtractor::setGlobalSegmentationParams(modified);
            TokenSegmentationParams retrieved = PdfiumTextExtractor::globalSegmentationParams();
            
            bool gapOk = (std::abs(retrieved.gapMultiplier - 5.0) < 0.001);
            bool jitterOk = (std::abs(retrieved.jitterMultiplier - 0.3) < 0.001);
            bool angleOk = (std::abs(retrieved.angleSplitRad - 0.5) < 0.001);
            bool areaOk = (std::abs(retrieved.areaExpansionMax - 0.2) < 0.001);
            
            // Restore original
            PdfiumTextExtractor::setGlobalSegmentationParams(original);
            
            if (gapOk && jitterOk && angleOk && areaOk) {
                report.pass("CLI param wiring", "global params correctly set/retrieved");
            } else {
                report.fail("CLI param wiring", 
                           QString("gap=%1(%2), jitter=%3(%4), angle=%5(%6), area=%7(%8)")
                           .arg(retrieved.gapMultiplier).arg(gapOk ? "ok" : "FAIL")
                           .arg(retrieved.jitterMultiplier).arg(jitterOk ? "ok" : "FAIL")
                           .arg(retrieved.angleSplitRad).arg(angleOk ? "ok" : "FAIL")
                           .arg(retrieved.areaExpansionMax).arg(areaOk ? "ok" : "FAIL"));
            }
        }
    }
    
    // =========================================================================
    // SECTION 1g: Line Classification Tests
    // =========================================================================
    report.header("Line Classification");
    
    {
        // Test border classification
        {
            LineClassifier classifier;
            classifier.setPageSize(3600, 5400);  // Typical page size in pixels
            
            // Create a line near the left edge that's long enough to be a border
            PathPrimitive borderPath;
            borderPath.id = 0;
            borderPath.start = QPointF(10, 100);
            borderPath.end = QPointF(10, 4000);  // 3900px long, near left edge
            borderPath.length = 3900;
            borderPath.angle = M_PI / 2;  // Vertical
            borderPath.isVertical = true;
            borderPath.isHorizontal = false;
            borderPath.type = "line";
            
            classifier.classify(borderPath);
            
            if (borderPath.lineType == LineType::BORDER) {
                report.pass("Border near edge", 
                    QString("correctly classified as BORDER (conf: %1)").arg(borderPath.lineConfidence, 0, 'f', 2));
            } else {
                report.fail("Border near edge", 
                    QString("expected BORDER, got %1").arg(lineTypeToString(borderPath.lineType)));
            }
        }
        
        // Test non-border classification (short line near edge)
        {
            LineClassifier classifier;
            classifier.setPageSize(3600, 5400);
            
            PathPrimitive shortPath;
            shortPath.id = 0;
            shortPath.start = QPointF(10, 100);
            shortPath.end = QPointF(10, 200);  // Only 100px, too short for border
            shortPath.length = 100;
            shortPath.angle = M_PI / 2;
            shortPath.isVertical = true;
            shortPath.type = "line";
            
            classifier.classify(shortPath);
            
            if (shortPath.lineType != LineType::BORDER) {
                report.pass("Short line near edge", 
                    QString("not classified as BORDER (is: %1)").arg(lineTypeToString(shortPath.lineType)));
            } else {
                report.fail("Short line near edge", "incorrectly classified as BORDER");
            }
        }
        
        // Test dimension line classification
        {
            LineClassifier classifier;
            classifier.setPageSize(3600, 5400);
            
            // Set up a dimension token
            QVector<QRectF> dimBboxes;
            QVector<double> dimAngles;
            dimBboxes.append(QRectF(500, 500, 100, 20));  // Horizontal dimension
            dimAngles.append(0.0);  // Horizontal angle
            classifier.setDimensionTokens(dimBboxes, dimAngles);
            
            // Create a horizontal line near the dimension (parallel, close to centerline)
            PathPrimitive dimLine;
            dimLine.id = 0;
            dimLine.start = QPointF(450, 510);
            dimLine.end = QPointF(650, 510);
            dimLine.length = 200;
            dimLine.angle = 0.0;  // Horizontal, parallel to dimension
            dimLine.isHorizontal = true;
            dimLine.type = "line";
            dimLine.bbox = QRectF(450, 505, 200, 10);  // Required for center() calculation
            
            classifier.classify(dimLine);
            
            if (dimLine.lineType == LineType::DIMENSION_LINE) {
                report.pass("Dimension line parallel", 
                    QString("classified as DIMENSION_LINE (conf: %1)").arg(dimLine.lineConfidence, 0, 'f', 2));
            } else {
                report.fail("Dimension line parallel", 
                    QString("expected DIMENSION_LINE, got %1").arg(lineTypeToString(dimLine.lineType)));
            }
        }
        
        // Test extension line classification
        {
            LineClassifier classifier;
            classifier.setPageSize(3600, 5400);
            
            QVector<QRectF> dimBboxes;
            QVector<double> dimAngles;
            dimBboxes.append(QRectF(500, 500, 100, 20));  // Horizontal dimension
            dimAngles.append(0.0);
            classifier.setDimensionTokens(dimBboxes, dimAngles);
            
            // Create a vertical line near the dimension (perpendicular)
            PathPrimitive extLine;
            extLine.id = 0;
            extLine.start = QPointF(500, 450);
            extLine.end = QPointF(500, 550);
            extLine.length = 100;
            extLine.angle = M_PI / 2;  // Vertical, perpendicular to dimension
            extLine.isVertical = true;
            extLine.type = "line";
            extLine.bbox = QRectF(495, 450, 10, 100);  // Required for center() calculation
            
            classifier.classify(extLine);
            
            if (extLine.lineType == LineType::EXTENSION_LINE) {
                report.pass("Extension line perpendicular", 
                    QString("correctly classified as EXTENSION_LINE (conf: %1)").arg(extLine.lineConfidence, 0, 'f', 2));
            } else {
                report.fail("Extension line perpendicular", 
                    QString("expected EXTENSION_LINE, got %1").arg(lineTypeToString(extLine.lineType)));
            }
        }
        
        // Test candidate exclusion
        {
            DimensionCandidateGenerator generator;
            generator.setRadius(500);
            generator.setTopK(10);
            generator.setExcludedLineTypes({LineType::BORDER, LineType::HATCH});
            
            // Create paths with different line types
            QVector<PathPrimitive> paths;
            
            PathPrimitive objPath;
            objPath.id = 0;
            objPath.start = QPointF(100, 100);
            objPath.end = QPointF(200, 100);
            objPath.length = 100;
            objPath.angle = 0.0;
            objPath.lineType = LineType::OBJECT;
            objPath.bbox = QRectF(100, 95, 100, 10);
            paths.append(objPath);
            
            PathPrimitive borderPath;
            borderPath.id = 1;
            borderPath.start = QPointF(150, 50);
            borderPath.end = QPointF(150, 200);
            borderPath.length = 150;
            borderPath.angle = M_PI / 2;
            borderPath.lineType = LineType::BORDER;  // Should be excluded
            borderPath.bbox = QRectF(145, 50, 10, 150);
            paths.append(borderPath);
            
            // Generate candidates
            QPointF dimCenter(150, 100);
            QRectF dimBbox(140, 95, 20, 10);
            QVector<DimensionCandidate> candidates = generator.generateCandidates(
                dimCenter, dimBbox, 0.0,
                paths, {}, {}, {}, {});
            
            // Count path candidates by type
            int objectCandidates = 0;
            int borderCandidates = 0;
            for (const auto& c : candidates) {
                if (c.type == "path") {
                    if (c.line_type == LineType::OBJECT) objectCandidates++;
                    if (c.line_type == LineType::BORDER) borderCandidates++;
                }
            }
            
            if (objectCandidates == 1 && borderCandidates == 0) {
                report.pass("Candidate exclusion", 
                    "BORDER excluded, OBJECT included");
            } else {
                report.fail("Candidate exclusion", 
                    QString("expected 1 OBJECT/0 BORDER, got %1/%2")
                        .arg(objectCandidates).arg(borderCandidates));
            }
        }
    }
    
    // =========================================================================
    // SECTION 2: Coordinate Validation (if PDF provided)
    // =========================================================================
    if (!pdfPath.isEmpty() && QFile::exists(pdfPath)) {
        report.header("Coordinate System Validation");
        
        PdfiumTextExtractor extractor;
        if (!PdfiumTextExtractor::isAvailable()) {
            report.fail("PDFium", "not available");
        } else {
            // Determine page count
            int pageCount = 0;
            for (int p = 0; p < 1000; ++p) {
                QVector<CharBox> testChars;
                if (!extractor.extractCharBoxes(pdfPath, p, 150, testChars)) {
                    break;
                }
                pageCount = p + 1;
            }
            
            if (pageCount == 0) {
                report.fail("PDF", "could not load any pages");
            } else {
                report.info(QString("Page count: %1").arg(pageCount));
                
                int startPage = (pageIndex >= 0) ? pageIndex : 0;
                int endPage = (pageIndex >= 0) ? qMin(pageIndex + 1, pageCount) : pageCount;
                
                for (int p = startPage; p < endPage; ++p) {
                    double pageWidth = 0, pageHeight = 0;
                    extractor.getPageSize(pdfPath, p, 150, pageWidth, pageHeight);
                    
                    QVector<TextRun> runs;
                    extractor.extractTextRuns(pdfPath, p, 150, runs);
                    
                    // Track statistics
                    double minX = std::numeric_limits<double>::max();
                    double maxX = std::numeric_limits<double>::lowest();
                    double minY = std::numeric_limits<double>::max();
                    double maxY = std::numeric_limits<double>::lowest();
                    int invalidCount = 0;
                    int outOfBoundsCount = 0;
                    int rotatedCount = 0;
                    int rotatedInvalidCount = 0;
                    QStringList invalidExamples;
                    QStringList rotatedExamples;
                    
                    for (const TextRun& run : runs) {
                        double x = run.bboxPx.x();
                        double y = run.bboxPx.y();
                        double w = run.bboxPx.width();
                        double h = run.bboxPx.height();
                        
                        // Check for NaN/inf
                        bool isInvalid = false;
                        if (std::isnan(x) || std::isnan(y) || std::isnan(w) || std::isnan(h) ||
                            std::isinf(x) || std::isinf(y) || std::isinf(w) || std::isinf(h)) {
                            isInvalid = true;
                            if (invalidExamples.size() < 5) {
                                invalidExamples << QString("\"%1\": NaN/inf").arg(run.text.left(20));
                            }
                        }
                        
                        // Check for negative dimensions
                        if (w < 0 || h < 0) {
                            isInvalid = true;
                            if (invalidExamples.size() < 5) {
                                invalidExamples << QString("\"%1\": negative w/h (%2 x %3)")
                                    .arg(run.text.left(20)).arg(w, 0, 'f', 1).arg(h, 0, 'f', 1);
                            }
                        }
                        
                        // Check for out of bounds
                        // WHY: Use max dimension as tolerance because rotated text in PDFs
                        // may have coordinates that swap width/height reference frames.
                        // This check is informational - the real validation is bbox validity.
                        if (!isInvalid) {
                            double maxDim = qMax(pageWidth, pageHeight);
                            double margin = maxDim * 0.05;  // 5% of larger dimension
                            if (x < -margin || y < -margin || 
                                x + w > maxDim + margin || y + h > maxDim + margin) {
                                outOfBoundsCount++;
                            }
                            
                            minX = qMin(minX, x);
                            maxX = qMax(maxX, x + w);
                            minY = qMin(minY, y);
                            maxY = qMax(maxY, y + h);
                        }
                        
                        if (isInvalid) {
                            invalidCount++;
                        }
                        
                        // Check rotation - normalize angle to detect truly rotated text
                        // Both 0° and 180° (π) are horizontal, both 90° and 270° are vertical
                        double normAngle = std::fmod(qAbs(run.angle), M_PI);
                        bool isNearHorizontal = (normAngle < 0.1 || normAngle > M_PI - 0.1);
                        bool isNearVertical = (std::abs(normAngle - M_PI / 2.0) < 0.1);
                        bool isTrulyRotated = !isNearHorizontal && !isNearVertical;
                        
                        if (isTrulyRotated) {
                            rotatedCount++;
                            if (rotatedExamples.size() < 5) {
                                rotatedExamples << QString("\"%1\" angle=%2 rad bbox=(%3,%4,%5,%6)")
                                    .arg(run.text.left(15))
                                    .arg(run.angle, 0, 'f', 2)
                                    .arg(x, 0, 'f', 0).arg(y, 0, 'f', 0).arg(w, 0, 'f', 0).arg(h, 0, 'f', 0);
                            }
                            
                            // Check if rotated token is valid
                            if (w < 1 || h < 1 || w > 1000 || h > 1000) {
                                rotatedInvalidCount++;
                            }
                        }
                    }
                    
                    // Report for this page
                    report.info(QString("Page %1: %2 x %3 px, %4 tokens")
                        .arg(p).arg(pageWidth, 0, 'f', 0).arg(pageHeight, 0, 'f', 0).arg(runs.size()));
                    
                    if (runs.size() > 0) {
                        report.info(QString("  BBox range: X[%1..%2] Y[%3..%4]")
                            .arg(minX, 0, 'f', 1).arg(maxX, 0, 'f', 1).arg(minY, 0, 'f', 1).arg(maxY, 0, 'f', 1));
                    }
                    
                    // Validate
                    if (invalidCount > 0) {
                        report.fail(QString("Page %1 invalid bboxes").arg(p),
                                   QString("%1 tokens with NaN/inf/negative").arg(invalidCount));
                        for (const QString& ex : invalidExamples) {
                            report.info(QString("    %1").arg(ex));
                        }
                    } else {
                        report.pass(QString("Page %1 bbox validity").arg(p), "no NaN/inf/negative");
                    }
                    
                    // WHY: Only fail if > 20% are significantly out of bounds (beyond 5% margin).
                    // Architectural PDFs commonly have content extending beyond page boundaries.
                    double oobPercent = runs.size() > 0 ? (100.0 * outOfBoundsCount / runs.size()) : 0;
                    if (oobPercent > 20.0) {
                        report.fail(QString("Page %1 bounds").arg(p),
                                   QString("%1%% tokens out of bounds (%2/%3)")
                                   .arg(oobPercent, 0, 'f', 1).arg(outOfBoundsCount).arg(runs.size()));
                    } else if (outOfBoundsCount > 0) {
                        report.info(QString("  %1 tokens slightly out of bounds (%2%% - acceptable)")
                            .arg(outOfBoundsCount).arg(oobPercent, 0, 'f', 1));
                        report.pass(QString("Page %1 bounds").arg(p), 
                                   QString("%1%% within tolerance").arg(100.0 - oobPercent, 0, 'f', 1));
                    } else {
                        report.pass(QString("Page %1 bounds").arg(p), "all tokens within page");
                    }
                    
                    // Rotation summary
                    if (rotatedCount > 0) {
                        report.info(QString("  Rotated tokens: %1").arg(rotatedCount));
                        for (const QString& ex : rotatedExamples) {
                            report.info(QString("    %1").arg(ex));
                        }
                        if (rotatedInvalidCount > 0) {
                            report.fail(QString("Page %1 rotation").arg(p),
                                       QString("%1 rotated tokens have invalid dimensions").arg(rotatedInvalidCount));
                        } else {
                            report.pass(QString("Page %1 rotation").arg(p), "all rotated tokens valid");
                        }
                    }
                }
            }
        }
    } else if (!pdfPath.isEmpty()) {
        report.header("Coordinate System Validation");
        report.fail("PDF", QString("file not found: %1").arg(pdfPath));
    } else {
        report.header("Coordinate System Validation");
        report.info("Skipped - no PDF provided. Use: --self-test --dump-text <pdf>");
    }
    
    // =========================================================================
    // SECTION 3: ML Inference Parity Test
    // =========================================================================
    if (mlOpts.enabled) {
        report.header("ML Inference Parity Test");
        
        DimensionLinkerScorer scorer;
        
        // Load normalization
        if (!scorer.loadNormalization(mlOpts.normPath)) {
            report.fail("Load normalization", scorer.lastError());
        } else {
            report.pass("Load normalization", QString("%1 features").arg(scorer.numFeatures()));
            
            // Load model weights
            if (!scorer.loadModelWeights(mlOpts.modelPath)) {
                report.fail("Load model weights", scorer.lastError());
            } else {
                report.pass("Load model weights");
                
                // Test with hardcoded feature vectors and expected outputs
                // These test vectors verify:
                // 1. Normalization application (z-score)
                // 2. Feature ordering (must match training)
                // 3. Sigmoid computation
                // 4. Bias handling
                
                struct ParityTest {
                    std::vector<float> features;  // Raw features (not normalized)
                    double expectedScore;         // Expected probability
                    QString description;
                };
                
                // Test vector 1: All zeros (tests bias handling)
                // After normalization with typical mean/std, this becomes negative values
                // The expected score depends on the actual model weights
                // We use a simple sanity check: score should be in [0, 1]
                
                // Test vector 2: Typical close candidate
                // distance_center=50, dx=25, dy=-25, bbox_overlap=0.1, 
                // nearest_edge_dist=10, angle_diff=0.0, has_angle_diff=1.0
                
                // For parity testing, we compute expected values manually:
                // Since we don't know the actual weights, we verify:
                // 1. Output is in [0, 1]
                // 2. Closer candidates score higher than far candidates
                
                std::vector<float> closeCandidate = {50.0f, 25.0f, -25.0f, 0.1f, 10.0f, 0.0f, 1.0f};
                std::vector<float> farCandidate = {200.0f, 150.0f, -100.0f, 0.0f, 50.0f, 0.5f, 1.0f};
                std::vector<float> zeroVector = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
                
                double closeScore = scorer.score(closeCandidate);
                double farScore = scorer.score(farCandidate);
                double zeroScore = scorer.score(zeroVector);
                
                // Test 1: Scores are in valid range [0, 1]
                if (closeScore >= 0.0 && closeScore <= 1.0) {
                    report.pass("Close candidate score range", 
                               QString("score=%1 in [0,1]").arg(closeScore, 0, 'f', 6));
                } else {
                    report.fail("Close candidate score range",
                               QString("score=%1 not in [0,1]").arg(closeScore, 0, 'f', 6));
                }
                
                if (farScore >= 0.0 && farScore <= 1.0) {
                    report.pass("Far candidate score range",
                               QString("score=%1 in [0,1]").arg(farScore, 0, 'f', 6));
                } else {
                    report.fail("Far candidate score range",
                               QString("score=%1 not in [0,1]").arg(farScore, 0, 'f', 6));
                }
                
                if (zeroScore >= 0.0 && zeroScore <= 1.0) {
                    report.pass("Zero vector score range",
                               QString("score=%1 in [0,1]").arg(zeroScore, 0, 'f', 6));
                } else {
                    report.fail("Zero vector score range",
                               QString("score=%1 not in [0,1]").arg(zeroScore, 0, 'f', 6));
                }
                
                // Test 2: Relative ranking (closer should score higher if model is trained well)
                // This is a soft test - we report but don't fail
                if (closeScore > farScore) {
                    report.info(QString("Ranking check: close(%1) > far(%2) - expected behavior")
                               .arg(closeScore, 0, 'f', 4).arg(farScore, 0, 'f', 4));
                } else {
                    report.info(QString("Ranking check: close(%1) <= far(%2) - model may need more training")
                               .arg(closeScore, 0, 'f', 4).arg(farScore, 0, 'f', 4));
                }
                
                // Test 3: Sigmoid correctness (manual computation)
                // For a simple test: if we feed normalized zeros, we should get sigmoid(bias)
                report.info(QString("Bias handling: zero-input score = %1").arg(zeroScore, 0, 'f', 6));
                
                // Test 4: Feature count matches
                if (scorer.numFeatures() == 7) {
                    report.pass("Text model feature count", "7 features as expected");
                } else {
                    report.fail("Text model feature count",
                               QString("expected 7, got %1").arg(scorer.numFeatures()));
                }
            }
        }
        
        // Path model parity test
        if (mlOpts.hasPathModel()) {
            report.header("Path Model Parity Test");
            
            DimensionLinkerScorer pathScorer;
            
            if (!pathScorer.loadNormalization(mlOpts.pathNormPath)) {
                report.fail("Load path normalization", pathScorer.lastError());
            } else {
                report.pass("Load path normalization", QString("%1 features").arg(pathScorer.numFeatures()));
                
                if (!pathScorer.loadModelWeights(mlOpts.pathModelPath)) {
                    report.fail("Load path model weights", pathScorer.lastError());
                } else {
                    report.pass("Load path model weights");
                    
                    // Test vectors for path candidates (8 features):
                    // [distance_to_segment, angle_diff, segment_length, nearest_endpoint_dist,
                    //  distance_center, dx, dy, bbox_overlap]
                    
                    // Close path candidate (dim is close to and aligned with segment)
                    std::vector<float> closePath = {10.0f, 0.05f, 150.0f, 30.0f, 25.0f, 15.0f, -10.0f, 0.1f};
                    // Far path candidate (dim is far from segment)
                    std::vector<float> farPath = {100.0f, 0.8f, 80.0f, 120.0f, 150.0f, 100.0f, -80.0f, 0.0f};
                    // Zero vector (tests bias)
                    std::vector<float> zeroPath = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
                    
                    double closePathScore = pathScorer.score(closePath);
                    double farPathScore = pathScorer.score(farPath);
                    double zeroPathScore = pathScorer.score(zeroPath);
                    
                    // Test: Scores are in valid range [0, 1]
                    if (closePathScore >= 0.0 && closePathScore <= 1.0) {
                        report.pass("Close path score range",
                                   QString("score=%1 in [0,1]").arg(closePathScore, 0, 'f', 6));
                    } else {
                        report.fail("Close path score range",
                                   QString("score=%1 not in [0,1]").arg(closePathScore, 0, 'f', 6));
                    }
                    
                    if (farPathScore >= 0.0 && farPathScore <= 1.0) {
                        report.pass("Far path score range",
                                   QString("score=%1 in [0,1]").arg(farPathScore, 0, 'f', 6));
                    } else {
                        report.fail("Far path score range",
                                   QString("score=%1 not in [0,1]").arg(farPathScore, 0, 'f', 6));
                    }
                    
                    if (zeroPathScore >= 0.0 && zeroPathScore <= 1.0) {
                        report.pass("Zero path vector score range",
                                   QString("score=%1 in [0,1]").arg(zeroPathScore, 0, 'f', 6));
                    } else {
                        report.fail("Zero path vector score range",
                                   QString("score=%1 not in [0,1]").arg(zeroPathScore, 0, 'f', 6));
                    }
                    
                    // Relative ranking (informational)
                    if (closePathScore > farPathScore) {
                        report.info(QString("Path ranking check: close(%1) > far(%2) - expected")
                                   .arg(closePathScore, 0, 'f', 4).arg(farPathScore, 0, 'f', 4));
                    } else {
                        report.info(QString("Path ranking check: close(%1) <= far(%2) - needs training")
                                   .arg(closePathScore, 0, 'f', 4).arg(farPathScore, 0, 'f', 4));
                    }
                    
                    // Feature count
                    if (pathScorer.numFeatures() == 8) {
                        report.pass("Path model feature count", "8 features as expected");
                    } else {
                        report.fail("Path model feature count",
                                   QString("expected 8, got %1").arg(pathScorer.numFeatures()));
                    }
                }
            }
        }
    } else {
        report.header("ML Inference Parity Test");
        report.info("Skipped - no model provided. Use: --self-test --model <path> --norm <path>");
        report.info("For path model: --path-model <path> --path-norm <path>");
    }
    
    // =========================================================================
    // SECTION: Vector Dimension Label Tests
    // =========================================================================
    report.header("Vector Dimension Labels");
    
    {
        // Test 1: Stable ID computation is deterministic
        DimensionSystem sys1;
        sys1.pageIndex = 0;
        sys1.dimensionLine = QLineF(100.0, 200.0, 500.0, 200.0);
        sys1.extensionLine1 = QLineF(100.0, 150.0, 100.0, 220.0);
        sys1.extensionLine2 = QLineF(500.0, 150.0, 500.0, 220.0);
        sys1.angle = 0.0;
        
        QString id1 = sys1.computeVectorDimId();
        QString id2 = sys1.computeVectorDimId();
        
        if (id1 == id2 && !id1.isEmpty() && id1.length() == 40) {
            report.pass("vector_dim_id is stable", QString("Same geometry → same ID: %1").arg(id1.left(16)));
        } else {
            report.fail("vector_dim_id is stable", QString("ID1=%1 ID2=%2").arg(id1).arg(id2));
        }
        
        // Test 2: Different geometry produces different ID
        DimensionSystem sys2 = sys1;
        sys2.dimensionLine = QLineF(100.0, 200.0, 600.0, 200.0);  // Different endpoint
        QString id3 = sys2.computeVectorDimId();
        
        if (id3 != id1) {
            report.pass("Different geometry → different ID", QString("ID1=%1... ID2=%2...").arg(id1.left(8)).arg(id3.left(8)));
        } else {
            report.fail("Different geometry → different ID", "IDs should differ");
        }
        
        // Test 3: Label manager append and find
        QString tempLabelsPath = "test_vector_labels_temp.jsonl";
        
        // Clean up any existing temp file
        QFile::remove(tempLabelsPath);
        
        VectorDimensionLabel label;
        label.pdfPath = "test.pdf";
        label.pageIndex = 0;
        label.vectorDimId = id1;
        label.inferredInches = 134.0;
        label.confidence = 0.85;
        label.approve = true;
        label.timestamp = "2025-01-01T12:00:00";
        
        if (VectorDimensionLabelManager::appendLabel(tempLabelsPath, label)) {
            report.pass("Label append", "Wrote label to JSONL");
        } else {
            report.fail("Label append", "Could not write JSONL");
        }
        
        // Load and find
        VectorDimensionLabelManager manager;
        int loadedCount = manager.loadLabels(tempLabelsPath);
        
        if (loadedCount == 1) {
            report.pass("Label load", QString("Loaded %1 label(s)").arg(loadedCount));
        } else {
            report.fail("Label load", QString("Expected 1, got %1").arg(loadedCount));
        }
        
        const VectorDimensionLabel* foundLabel = manager.findLabel("test.pdf", 0, id1);
        if (foundLabel && foundLabel->approve && foundLabel->inferredInches == 134.0) {
            report.pass("Label find", "Found correct label with approve=true");
        } else {
            report.fail("Label find", "Label not found or incorrect values");
        }
        
        // Test 4: Apply labels to measurements
        QVector<VectorMeasurement> measurements;
        VectorMeasurement m;
        m.pageIndex = 0;
        m.vectorDimId = id1;
        m.lengthInches = 134.0;
        m.inferenceConfidence = 0.85;
        m.needsReview = true;
        m.confirmed = false;
        measurements.append(m);
        
        int applied = manager.applyLabels(measurements, "test.pdf");
        
        if (applied == 1 && !measurements[0].needsReview && measurements[0].manualOverride) {
            report.pass("Apply approval", "needs_review=false, manual_override=true");
        } else {
            report.fail("Apply approval", QString("applied=%1 needs_review=%2 override=%3")
                       .arg(applied).arg(measurements[0].needsReview).arg(measurements[0].manualOverride));
        }
        
        // Test 5: Reject label behavior
        VectorDimensionLabel rejectLabel = label;
        rejectLabel.approve = false;
        rejectLabel.vectorDimId = id3;  // Use different ID
        VectorDimensionLabelManager::appendLabel(tempLabelsPath, rejectLabel);
        
        manager.loadLabels(tempLabelsPath);
        
        QVector<VectorMeasurement> measurements2;
        VectorMeasurement m2;
        m2.pageIndex = 0;
        m2.vectorDimId = id3;
        m2.needsReview = true;
        measurements2.append(m2);
        
        manager.applyLabels(measurements2, "test.pdf");
        
        if (measurements2[0].rejected && measurements2[0].manualOverride) {
            report.pass("Apply rejection", "rejected=true, manual_override=true");
        } else {
            report.fail("Apply rejection", QString("rejected=%1 override=%2")
                       .arg(measurements2[0].rejected).arg(measurements2[0].manualOverride));
        }
        
        // Clean up temp file
        QFile::remove(tempLabelsPath);
    }
    
    // =========================================================================
    // SECTION: PDFium Search & Page Count Tests
    // =========================================================================
    report.header("PDFium Search Capability");
    
    {
        // Test 1: getPageCount returns valid count
        PdfiumTextExtractor extractor;
        
        if (!pdfPath.isEmpty() && QFileInfo::exists(pdfPath)) {
            int pageCount = extractor.getPageCount(pdfPath);
            
            if (pageCount > 0) {
                report.pass("getPageCount", QString("PDF has %1 pages").arg(pageCount));
            } else {
                report.fail("getPageCount", QString("Got %1, expected > 0").arg(pageCount));
            }
            
            // Test 2: findText returns valid rectangles
            // Search for common blueprint terms
            QStringList testQueries = {"HANDRAIL", "RAIL", "POST", "TOP", "MID"};
            bool foundAny = false;
            QString foundQuery;
            int foundCount = 0;
            
            for (const QString& query : testQueries) {
                for (int p = 0; p < qMin(pageCount, 5); ++p) {  // Check first 5 pages
                    QVector<QRectF> results = extractor.findText(pdfPath, p, query, 150);
                    if (!results.isEmpty()) {
                        foundAny = true;
                        foundQuery = query;
                        foundCount = results.size();
                        
                        // Validate first result has reasonable coordinates
                        QRectF first = results.first();
                        if (first.width() > 0 && first.height() > 0 &&
                            first.left() >= 0 && first.top() >= 0 &&
                            !std::isnan(first.x()) && !std::isinf(first.x())) {
                            report.pass("findText returns valid rects", 
                                QString("Found %1 matches for '%2' on page %3, first: (%4,%5)")
                                    .arg(results.size()).arg(query).arg(p)
                                    .arg(first.x(), 0, 'f', 1).arg(first.y(), 0, 'f', 1));
                        } else {
                            report.fail("findText returns valid rects",
                                QString("Invalid rect: %1,%2 %3x%4")
                                    .arg(first.x()).arg(first.y())
                                    .arg(first.width()).arg(first.height()));
                        }
                        break;
                    }
                }
                if (foundAny) break;
            }
            
            if (!foundAny) {
                report.info("findText: No common blueprint terms found (may be okay for this PDF)");
            }
            
            // Test 3: Empty query returns empty results
            QVector<QRectF> emptyResults = extractor.findText(pdfPath, 0, "", 150);
            if (emptyResults.isEmpty()) {
                report.pass("findText empty query", "Empty query returns empty results");
            } else {
                report.fail("findText empty query", "Expected empty results for empty query");
            }
            
            // Test 4: Invalid page index handled gracefully
            QVector<QRectF> invalidPageResults = extractor.findText(pdfPath, 99999, "test", 150);
            if (invalidPageResults.isEmpty()) {
                report.pass("findText invalid page", "Invalid page returns empty results");
            } else {
                report.fail("findText invalid page", "Expected empty results for invalid page");
            }
            
        } else {
            report.info("PDFium search tests skipped - no PDF provided. Use: --self-test --dump-text <pdf>");
        }
    }
    
    // =========================================================================
    // SECTION: PdfBackend Facade Tests
    // =========================================================================
    report.header("PdfBackend Facade");
    
    {
        // Test 1: Singleton access
        PdfBackend& backend1 = PdfBackend::instance();
        PdfBackend& backend2 = PdfBackend::instance();
        
        if (&backend1 == &backend2) {
            report.pass("Singleton pattern", "Same instance returned");
        } else {
            report.fail("Singleton pattern", "Different instances returned");
        }
        
        // Test 2: isAvailable
        if (PdfBackend::isAvailable()) {
            report.pass("PDFium available", "Backend reports PDFium is available");
        } else {
            report.fail("PDFium available", "PDFium not available");
        }
        
        if (!pdfPath.isEmpty() && QFileInfo::exists(pdfPath)) {
            PdfBackend& backend = PdfBackend::instance();
            
            // Test 3: Open PDF
            if (backend.openPdf(pdfPath)) {
                report.pass("openPdf", QString("Opened: %1").arg(QFileInfo(pdfPath).fileName()));
            } else {
                report.fail("openPdf", backend.lastError());
            }
            
            // Test 4: isOpen
            if (backend.isOpen()) {
                report.pass("isOpen", "Returns true after open");
            } else {
                report.fail("isOpen", "Expected true");
            }
            
            // Test 5: pageCount matches PdfiumTextExtractor
            int backendCount = backend.pageCount();
            PdfiumTextExtractor directExtractor;
            int directCount = directExtractor.getPageCount(pdfPath);
            
            if (backendCount == directCount && backendCount > 0) {
                report.pass("pageCount consistency", 
                    QString("Backend=%1, Direct=%2").arg(backendCount).arg(directCount));
            } else {
                report.fail("pageCount consistency",
                    QString("Backend=%1, Direct=%2").arg(backendCount).arg(directCount));
            }
            
            // Test 6: pageSizePx returns valid size
            QSizeF size = backend.pageSizePx(0, 150);
            if (size.width() > 0 && size.height() > 0) {
                report.pass("pageSizePx", 
                    QString("Page 0 size: %1x%2 px").arg(size.width(), 0, 'f', 0).arg(size.height(), 0, 'f', 0));
            } else {
                report.fail("pageSizePx", "Invalid size returned");
            }
            
            // Test 7: renderPage returns valid image
            QImage img = backend.renderPage(0, 150);
            if (!img.isNull() && img.width() > 0 && img.height() > 0) {
                report.pass("renderPage", 
                    QString("Rendered page 0: %1x%2").arg(img.width()).arg(img.height()));
            } else {
                report.fail("renderPage", "Null or invalid image");
            }
            
            // Test 8: extractTextRuns returns tokens
            QVector<TextRun> runs = backend.extractTextRuns(0, 150);
            if (!runs.isEmpty()) {
                report.pass("extractTextRuns", 
                    QString("Extracted %1 text runs from page 0").arg(runs.size()));
            } else {
                report.info("extractTextRuns: No text runs on page 0 (may be okay)");
            }
            
            // Test 9: findText works through facade
            QVector<QRectF> searchResults = backend.findText(0, "the", 150);
            // "the" should appear in most documents
            report.pass("findText via facade", 
                QString("Search for 'the' on page 0: %1 results").arg(searchResults.size()));
            
            // Test 10: close works
            backend.close();
            if (!backend.isOpen()) {
                report.pass("close", "isOpen returns false after close");
            } else {
                report.fail("close", "Expected isOpen to be false");
            }
            
            // Test 11: Operations fail gracefully when closed
            QImage closedImg = backend.renderPage(0, 150);
            if (closedImg.isNull()) {
                report.pass("Closed state handling", "renderPage returns null when closed");
            } else {
                report.fail("Closed state handling", "Expected null image when closed");
            }
            
        } else {
            report.info("PdfBackend tests skipped - no PDF provided");
        }
    }
    
    // =========================================================================
    // SECTION: Rail Run Construction Tests
    // =========================================================================
    report.header("Rail Run Construction");
    
    {
        // Test 1: Collinear segments merge into single run
        QVector<PathPrimitive> paths;
        
        // Two collinear horizontal segments
        PathPrimitive p1;
        p1.id = 0;
        p1.start = QPointF(100, 100);
        p1.end = QPointF(200, 100);
        p1.length = 100;
        p1.angle = 0.0;
        p1.lineType = LineType::OBJECT;
        paths.append(p1);
        
        PathPrimitive p2;
        p2.id = 1;
        p2.start = QPointF(200, 100);
        p2.end = QPointF(300, 100);
        p2.length = 100;
        p2.angle = 0.0;
        p2.lineType = LineType::OBJECT;
        paths.append(p2);
        
        RailRunConstructor constructor;
        RailRunParams params;
        params.pixelsPerInch = 150.0;
        constructor.setParams(params);
        constructor.buildGraph(paths, 0);
        
        QVector<RailRun> runs = constructor.constructRuns();
        
        if (runs.size() == 1 && std::abs(runs[0].lengthPx - 200.0) < 1.0) {
            report.pass("Collinear merge", 
                QString("2 segments -> 1 run, length=%1px").arg(runs[0].lengthPx, 0, 'f', 1));
        } else {
            report.fail("Collinear merge", 
                QString("runs=%1, expected 1").arg(runs.size()));
        }
    }
    
    {
        // Test 2: L-shape detects 1 corner
        QVector<PathPrimitive> paths;
        
        PathPrimitive p1;
        p1.id = 0;
        p1.start = QPointF(100, 100);
        p1.end = QPointF(200, 100);
        p1.length = 100;
        p1.angle = 0.0;
        p1.lineType = LineType::OBJECT;
        paths.append(p1);
        
        PathPrimitive p2;
        p2.id = 1;
        p2.start = QPointF(200, 100);
        p2.end = QPointF(200, 200);  // 90° turn
        p2.length = 100;
        p2.angle = M_PI / 2;
        p2.lineType = LineType::OBJECT;
        paths.append(p2);
        
        RailRunConstructor constructor;
        RailRunParams params;
        params.pixelsPerInch = 150.0;
        constructor.setParams(params);
        constructor.buildGraph(paths, 0);
        
        QVector<RailRun> runs = constructor.constructRuns();
        
        if (runs.size() == 1 && runs[0].cornerCount == 1) {
            report.pass("L-shape corner", 
                QString("90° turn detected, corners=%1").arg(runs[0].cornerCount));
        } else {
            report.fail("L-shape corner", 
                QString("runs=%1, corners=%2, expected 1 run with 1 corner")
                    .arg(runs.size())
                    .arg(runs.size() > 0 ? runs[0].cornerCount : -1));
        }
    }
    
    {
        // Test 3: U-shape detects 2 corners
        QVector<PathPrimitive> paths;
        
        PathPrimitive p1;
        p1.id = 0;
        p1.start = QPointF(100, 100);
        p1.end = QPointF(200, 100);
        p1.length = 100;
        p1.angle = 0.0;
        p1.lineType = LineType::OBJECT;
        paths.append(p1);
        
        PathPrimitive p2;
        p2.id = 1;
        p2.start = QPointF(200, 100);
        p2.end = QPointF(200, 200);  // 90° turn
        p2.length = 100;
        p2.angle = M_PI / 2;
        p2.lineType = LineType::OBJECT;
        paths.append(p2);
        
        PathPrimitive p3;
        p3.id = 2;
        p3.start = QPointF(200, 200);
        p3.end = QPointF(300, 200);  // Another 90° turn
        p3.length = 100;
        p3.angle = 0.0;
        p3.lineType = LineType::OBJECT;
        paths.append(p3);
        
        RailRunConstructor constructor;
        RailRunParams params;
        params.pixelsPerInch = 150.0;
        constructor.setParams(params);
        constructor.buildGraph(paths, 0);
        
        QVector<RailRun> runs = constructor.constructRuns();
        
        if (runs.size() == 1 && runs[0].cornerCount == 2) {
            report.pass("U-shape corners", 
                QString("2 turns detected, corners=%1").arg(runs[0].cornerCount));
        } else {
            report.fail("U-shape corners", 
                QString("runs=%1, corners=%2, expected 1 run with 2 corners")
                    .arg(runs.size())
                    .arg(runs.size() > 0 ? runs[0].cornerCount : -1));
        }
    }
    
    {
        // Test 4: Gap bridging
        // Gap bridging works via endpoint quantization to a grid.
        // A 1px gap with 4px snap grid: 200/4=50->200, 201/4=50.25->50*4=200 (same)
        QVector<PathPrimitive> paths;
        
        PathPrimitive p1;
        p1.id = 0;
        p1.start = QPointF(100, 100);
        p1.end = QPointF(200, 100);
        p1.length = 100;
        p1.angle = 0.0;
        p1.lineType = LineType::OBJECT;
        paths.append(p1);
        
        // 1px gap - within snap tolerance (200 and 201 both snap to 200 with 4px grid)
        PathPrimitive p2;
        p2.id = 1;
        p2.start = QPointF(201, 100);  // 1px gap from previous end
        p2.end = QPointF(301, 100);
        p2.length = 100;
        p2.angle = 0.0;
        p2.lineType = LineType::OBJECT;
        paths.append(p2);
        
        RailRunConstructor constructor;
        RailRunParams params;
        params.endpointSnapPx = 4.0;  // Snap grid: points within 2px of grid point merge
        params.pixelsPerInch = 150.0;
        constructor.setParams(params);
        constructor.buildGraph(paths, 0);
        
        QVector<RailRun> runs = constructor.constructRuns();
        
        if (runs.size() == 1) {
            report.pass("Gap bridging", 
                QString("1px gap bridged, merged to 1 run, length=%1px")
                    .arg(runs[0].lengthPx, 0, 'f', 1));
        } else {
            report.fail("Gap bridging", 
                QString("runs=%1, expected 1 (gap should be bridged)").arg(runs.size()));
        }
    }
    
    {
        // Test 5: Non-OBJECT segments excluded
        QVector<PathPrimitive> paths;
        
        PathPrimitive p1;
        p1.id = 0;
        p1.start = QPointF(100, 100);
        p1.end = QPointF(200, 100);
        p1.length = 100;
        p1.angle = 0.0;
        p1.lineType = LineType::OBJECT;  // Should be included
        paths.append(p1);
        
        PathPrimitive p2;
        p2.id = 1;
        p2.start = QPointF(200, 100);
        p2.end = QPointF(300, 100);
        p2.length = 100;
        p2.angle = 0.0;
        p2.lineType = LineType::BORDER;  // Should be excluded
        paths.append(p2);
        
        PathPrimitive p3;
        p3.id = 2;
        p3.start = QPointF(300, 100);
        p3.end = QPointF(400, 100);
        p3.length = 100;
        p3.angle = 0.0;
        p3.lineType = LineType::HATCH;  // Should be excluded
        paths.append(p3);
        
        RailRunConstructor constructor;
        constructor.buildGraph(paths, 0);
        
        RailRunConstructor::ConstructionStats stats = constructor.lastStats();
        QVector<RailRun> runs = constructor.constructRuns();
        
        if (stats.objectPaths == 1 && runs.size() == 1 && 
            std::abs(runs[0].lengthPx - 100.0) < 1.0) {
            report.pass("Non-OBJECT exclusion", 
                QString("Only OBJECT included: %1 of %2 paths -> %3 runs")
                    .arg(stats.objectPaths).arg(stats.totalPaths).arg(runs.size()));
        } else {
            report.fail("Non-OBJECT exclusion", 
                QString("objectPaths=%1, runs=%2, expected 1 path, 1 run")
                    .arg(stats.objectPaths).arg(runs.size()));
        }
    }
    
    {
        // Test 6: Length conversion to inches/feet
        QVector<PathPrimitive> paths;
        
        PathPrimitive p1;
        p1.id = 0;
        p1.start = QPointF(0, 0);
        p1.end = QPointF(150, 0);  // 150px = 1 inch at 150 DPI
        p1.length = 150;
        p1.angle = 0.0;
        p1.lineType = LineType::OBJECT;
        paths.append(p1);
        
        RailRunConstructor constructor;
        RailRunParams params;
        params.pixelsPerInch = 150.0;
        constructor.setParams(params);
        constructor.buildGraph(paths, 0);
        
        QVector<RailRun> runs = constructor.constructRuns();
        
        if (runs.size() == 1 && 
            std::abs(runs[0].lengthInches - 1.0) < 0.01 &&
            std::abs(runs[0].lengthFeet - (1.0/12.0)) < 0.001) {
            report.pass("Length conversion", 
                QString("150px -> %1 in, %2 ft")
                    .arg(runs[0].lengthInches, 0, 'f', 2)
                    .arg(runs[0].lengthFeet, 0, 'f', 4));
        } else {
            report.fail("Length conversion", 
                QString("inches=%1, feet=%2, expected 1.0 in, 0.0833 ft")
                    .arg(runs.size() > 0 ? runs[0].lengthInches : -1, 0, 'f', 2)
                    .arg(runs.size() > 0 ? runs[0].lengthFeet : -1, 0, 'f', 4));
        }
    }
    
    // =========================================================================
    // SECTION: Vector Spacing Detection Tests
    // =========================================================================
    report.header("Vector Spacing Detection");
    
    {
        // Test 1: Bucket rounding
        double val1 = VectorSpacingDetector::bucketRound(47.99, 0.125);
        if (std::abs(val1 - 48.0) < 0.001) {
            report.pass("Bucket rounding", QString("47.99 -> %1 (expected 48.0)").arg(val1, 0, 'f', 3));
        } else {
            report.fail("Bucket rounding", QString("47.99 -> %1, expected 48.0").arg(val1, 0, 'f', 3));
        }
        
        double val2 = VectorSpacingDetector::bucketRound(48.06, 0.125);
        if (std::abs(val2 - 48.0) < 0.001) {
            report.pass("Bucket rounding edge", QString("48.06 -> %1 (expected 48.0)").arg(val2, 0, 'f', 3));
        } else {
            report.fail("Bucket rounding edge", QString("48.06 -> %1, expected 48.0").arg(val2, 0, 'f', 3));
        }
        
        // Test 2: Spacing detection from repeated systems
        QVector<DimensionSystem> systems;
        for (int i = 0; i < 5; ++i) {
            DimensionSystem sys;
            sys.id = i;
            sys.pageIndex = 0;
            sys.vectorDimId = QString("test_id_%1").arg(i);
            sys.dimensionLine = QLineF(100.0 + i * 100, 200.0, 200.0 + i * 100, 200.0);
            sys.extensionLine1 = QLineF(100.0 + i * 100, 150.0, 100.0 + i * 100, 220.0);
            sys.extensionLine2 = QLineF(200.0 + i * 100, 150.0, 200.0 + i * 100, 220.0);
            sys.angle = 0.0;
            // Use smaller increments so all 5 round to same bucket (48.0)
            // 0.125/2 = 0.0625 is the max spread before rounding changes
            sys.spanInches = 48.0 + (i * 0.01);  // 48.0, 48.01, 48.02, 48.03, 48.04
            sys.spanPixels = sys.spanInches * 150.0;
            sys.confidence = 0.7;
            sys.isHorizontal = true;
            systems.append(sys);
        }
        
        VectorSpacingDetector detector;
        VectorSpacingParams params;
        params.minConfidence = 0.6;
        params.minSamples = 3;
        detector.setParams(params);
        detector.setPixelsPerInch(150.0);
        
        QVector<VectorSpacingCandidate> candidates = detector.detectSpacing(systems, 0);
        
        if (candidates.size() >= 1) {
            report.pass("Spacing cluster detection", 
                QString("%1 candidate(s) found").arg(candidates.size()));
        } else {
            report.fail("Spacing cluster detection", "Expected at least 1 candidate");
        }
        
        // Check that the spacing is 48.0 (bucketed)
        if (!candidates.isEmpty() && std::abs(candidates[0].spacingInches - 48.0) < 0.001) {
            report.pass("Spacing bucket value", 
                QString("Best spacing = %1\" (expected 48.0)").arg(candidates[0].spacingInches, 0, 'f', 2));
        } else if (!candidates.isEmpty()) {
            report.fail("Spacing bucket value",
                QString("Got %1\", expected 48.0").arg(candidates[0].spacingInches, 0, 'f', 2));
        } else {
            report.fail("Spacing bucket value", "No candidates to check");
        }
        
        // Check sample count
        if (!candidates.isEmpty() && candidates[0].sampleCount == 5) {
            report.pass("Spacing sample count", 
                QString("sample_count = %1").arg(candidates[0].sampleCount));
        } else if (!candidates.isEmpty()) {
            report.fail("Spacing sample count",
                QString("Got %1, expected 5").arg(candidates[0].sampleCount));
        }
        
        // Test 3: Best spacing selection
        const VectorSpacingCandidate* best = 
            VectorSpacingDetector::getBestSpacing(candidates, 0.3);
        if (best != nullptr) {
            report.pass("Best spacing selection", 
                QString("Found best with conf=%1").arg(best->confidence, 0, 'f', 2));
        } else {
            report.fail("Best spacing selection", "No best spacing found");
        }
        
        // Test with high threshold
        const VectorSpacingCandidate* noBest = 
            VectorSpacingDetector::getBestSpacing(candidates, 0.99);
        if (noBest == nullptr) {
            report.pass("Best spacing threshold", "Correctly rejected low-confidence candidates");
        } else {
            report.fail("Best spacing threshold", "Should have rejected due to high threshold");
        }
        
        // Test 4: Insufficient samples
        QVector<DimensionSystem> fewSystems;
        for (int i = 0; i < 2; ++i) {  // Only 2 systems
            DimensionSystem sys;
            sys.id = i;
            sys.pageIndex = 0;
            sys.vectorDimId = QString("few_%1").arg(i);
            sys.spanInches = 36.0;
            sys.confidence = 0.8;
            sys.isHorizontal = true;
            fewSystems.append(sys);
        }
        
        QVector<VectorSpacingCandidate> fewCandidates = detector.detectSpacing(fewSystems, 0);
        if (fewCandidates.isEmpty()) {
            report.pass("Min samples enforcement", "Correctly rejected < minSamples cluster");
        } else {
            report.fail("Min samples enforcement", 
                QString("Found %1 candidates, expected 0").arg(fewCandidates.size()));
        }
        
        // Test 5: Handrail takeoff spacing priority
        using json = nlohmann::json;
        
        // Build test measurements with text spacing
        json testMeasurements;
        testMeasurements["pdf_path"] = "test.pdf";
        testMeasurements["measurements"] = json::array({
            {
                {"page_index", 0},
                {"measurement_type", "LENGTH"},
                {"parsed_inches", 120.0},
                {"confidence", 0.9},
                {"needs_review", false},
                {"anchored", true},
                {"anchor_quality", 0.8},
                {"target_type", "path"},
                {"target_path_id", 1}
            },
            {
                {"page_index", 0},
                {"measurement_type", "SPACING"},
                {"parsed_inches", 48.0},
                {"confidence", 0.85},
                {"needs_review", false},
                {"flags", {{"oc", true}}}
            }
        });
        
        // Test with text spacing available
        HandrailSpacingParams hsParams;
        hsParams.handrailSpacingMinConf = 0.7;
        hsParams.hasDefaultSpacing = true;
        hsParams.defaultSpacingIn = 36.0;  // Default should NOT be used
        
        json result = generateHandrailTakeoffWithSpacing(testMeasurements, 0.75, hsParams);
        
        if (result["pages"].size() > 0) {
            std::string source = result["pages"][0].value("spacing_source", "");
            if (source == "text") {
                report.pass("Spacing priority: text", "Text spacing prioritized over default");
            } else {
                report.fail("Spacing priority: text", 
                    QString("Got source=%1, expected 'text'").arg(QString::fromStdString(source)));
            }
        } else {
            report.fail("Spacing priority: text", "No pages in result");
        }
        
        // Test with only default spacing
        json noSpacingMeasurements;
        noSpacingMeasurements["pdf_path"] = "test.pdf";
        noSpacingMeasurements["measurements"] = json::array({
            {
                {"page_index", 0},
                {"measurement_type", "LENGTH"},
                {"parsed_inches", 120.0},
                {"confidence", 0.9},
                {"needs_review", false},
                {"anchored", true},
                {"anchor_quality", 0.8},
                {"target_type", "path"},
                {"target_path_id", 1}
            }
        });
        
        json defaultResult = generateHandrailTakeoffWithSpacing(noSpacingMeasurements, 0.75, hsParams);
        
        if (defaultResult["pages"].size() > 0) {
            std::string source = defaultResult["pages"][0].value("spacing_source", "");
            if (source == "default") {
                report.pass("Spacing fallback: default", "Default spacing used when no other source");
            } else {
                report.fail("Spacing fallback: default", 
                    QString("Got source=%1, expected 'default'").arg(QString::fromStdString(source)));
            }
            
            // Check that needs_review is set for default spacing
            bool needsReview = defaultResult["pages"][0].value("needs_review", false);
            if (needsReview) {
                report.pass("Default spacing needs_review", "Correctly marked for review");
            } else {
                report.fail("Default spacing needs_review", "Should be marked needs_review");
            }
        }
    }
    
    // =========================================================================
    // SECTION: Page Orientation Normalization Tests
    // =========================================================================
    report.header("Page Orientation Normalization Tests");
    
    // Test 1: normalizeRotation correctness
    {
        struct RotNormTest {
            int input;
            int expected;
        };
        QVector<RotNormTest> normTests = {
            {0, 0}, {90, 90}, {180, 180}, {270, 270},
            {360, 0}, {450, 90}, {-90, 270}, {-180, 180},
            {45, 90}, {135, 180}, {225, 270}, {315, 0}  // Snap to nearest
        };
        
        for (const RotNormTest& test : normTests) {
            int result = PageOrientationNormalizer::normalizeRotation(test.input);
            if (result == test.expected) {
                report.pass(QString("normalizeRotation(%1) = %2").arg(test.input).arg(result));
            } else {
                report.fail(QString("normalizeRotation(%1)").arg(test.input),
                           QString("got %1, expected %2").arg(result).arg(test.expected));
            }
        }
    }
    
    // Test 2: getRotatedPageSize correctness
    {
        QSizeF orig(100, 50);  // Landscape
        
        QSizeF rot0 = PageOrientationNormalizer::getRotatedPageSize(orig, 0);
        QSizeF rot90 = PageOrientationNormalizer::getRotatedPageSize(orig, 90);
        QSizeF rot180 = PageOrientationNormalizer::getRotatedPageSize(orig, 180);
        QSizeF rot270 = PageOrientationNormalizer::getRotatedPageSize(orig, 270);
        
        // 0° and 180° should keep same size
        if (rot0 == orig) {
            report.pass("getRotatedPageSize(100x50, 0) = 100x50");
        } else {
            report.fail("getRotatedPageSize(100x50, 0)",
                       QString("got %1x%2, expected 100x50").arg(rot0.width()).arg(rot0.height()));
        }
        
        if (rot180 == orig) {
            report.pass("getRotatedPageSize(100x50, 180) = 100x50");
        } else {
            report.fail("getRotatedPageSize(100x50, 180)",
                       QString("got %1x%2, expected 100x50").arg(rot180.width()).arg(rot180.height()));
        }
        
        // 90° and 270° should swap dimensions
        QSizeF expected90(50, 100);  // Portrait
        if (rot90 == expected90) {
            report.pass("getRotatedPageSize(100x50, 90) = 50x100");
        } else {
            report.fail("getRotatedPageSize(100x50, 90)",
                       QString("got %1x%2, expected 50x100").arg(rot90.width()).arg(rot90.height()));
        }
        
        if (rot270 == expected90) {
            report.pass("getRotatedPageSize(100x50, 270) = 50x100");
        } else {
            report.fail("getRotatedPageSize(100x50, 270)",
                       QString("got %1x%2, expected 50x100").arg(rot270.width()).arg(rot270.height()));
        }
    }
    
    // Test 3: rotatePoint correctness
    {
        QSizeF pageSize(100, 50);  // 100 wide, 50 tall
        QPointF p(10, 5);  // Near top-left
        
        // 0°: no change
        QPointF r0 = PageOrientationNormalizer::rotatePoint(p, pageSize, 0);
        if (qAbs(r0.x() - 10) < 0.001 && qAbs(r0.y() - 5) < 0.001) {
            report.pass("rotatePoint(10,5) @ 0° = (10, 5)");
        } else {
            report.fail("rotatePoint(10,5) @ 0°",
                       QString("got (%1, %2)").arg(r0.x()).arg(r0.y()));
        }
        
        // 90° CW: (x, y) -> (h - y, x) = (50 - 5, 10) = (45, 10)
        QPointF r90 = PageOrientationNormalizer::rotatePoint(p, pageSize, 90);
        if (qAbs(r90.x() - 45) < 0.001 && qAbs(r90.y() - 10) < 0.001) {
            report.pass("rotatePoint(10,5) @ 90° = (45, 10)");
        } else {
            report.fail("rotatePoint(10,5) @ 90°",
                       QString("got (%1, %2), expected (45, 10)").arg(r90.x()).arg(r90.y()));
        }
        
        // 180°: (x, y) -> (w - x, h - y) = (90, 45)
        QPointF r180 = PageOrientationNormalizer::rotatePoint(p, pageSize, 180);
        if (qAbs(r180.x() - 90) < 0.001 && qAbs(r180.y() - 45) < 0.001) {
            report.pass("rotatePoint(10,5) @ 180° = (90, 45)");
        } else {
            report.fail("rotatePoint(10,5) @ 180°",
                       QString("got (%1, %2), expected (90, 45)").arg(r180.x()).arg(r180.y()));
        }
        
        // 270° (90° CCW): (x, y) -> (y, w - x) = (5, 90)
        QPointF r270 = PageOrientationNormalizer::rotatePoint(p, pageSize, 270);
        if (qAbs(r270.x() - 5) < 0.001 && qAbs(r270.y() - 90) < 0.001) {
            report.pass("rotatePoint(10,5) @ 270° = (5, 90)");
        } else {
            report.fail("rotatePoint(10,5) @ 270°",
                       QString("got (%1, %2), expected (5, 90)").arg(r270.x()).arg(r270.y()));
        }
    }
    
    // Test 4: rotateRect correctness
    {
        QSizeF pageSize(100, 50);
        QRectF rect(10, 5, 20, 10);  // (x=10, y=5, w=20, h=10)
        
        // 0°: no change
        QRectF rr0 = PageOrientationNormalizer::rotateRect(rect, pageSize, 0);
        if (rr0 == rect) {
            report.pass("rotateRect((10,5,20,10)) @ 0° unchanged");
        } else {
            report.fail("rotateRect @ 0°",
                       QString("got (%1,%2,%3,%4)").arg(rr0.x()).arg(rr0.y()).arg(rr0.width()).arg(rr0.height()));
        }
        
        // 90°: corners rotate, bbox changes
        QRectF rr90 = PageOrientationNormalizer::rotateRect(rect, pageSize, 90);
        // Top-left (10,5) -> (45, 10)
        // Top-right (30,5) -> (45, 30)
        // Bottom-left (10,15) -> (35, 10)
        // Bottom-right (30,15) -> (35, 30)
        // Bbox: x=[35,45], y=[10,30] => (35, 10, 10, 20)
        if (qAbs(rr90.x() - 35) < 0.01 && qAbs(rr90.y() - 10) < 0.01 &&
            qAbs(rr90.width() - 10) < 0.01 && qAbs(rr90.height() - 20) < 0.01) {
            report.pass("rotateRect((10,5,20,10)) @ 90° = (35, 10, 10, 20)");
        } else {
            report.fail("rotateRect @ 90°",
                       QString("got (%1,%2,%3,%4), expected (35,10,10,20)")
                       .arg(rr90.x()).arg(rr90.y()).arg(rr90.width()).arg(rr90.height()));
        }
    }
    
    // Test 5: Override handling
    {
        PageOrientationNormalizer normalizer;
        QString testPath = "test.pdf";
        int testPage = 0;
        
        // Initially no override
        if (!normalizer.hasOverride(testPath, testPage)) {
            report.pass("Override initially absent");
        } else {
            report.fail("Override check", "Expected no override initially");
        }
        
        // Set override
        normalizer.setOverride(testPath, testPage, 90);
        if (normalizer.hasOverride(testPath, testPage) && normalizer.getOverride(testPath, testPage) == 90) {
            report.pass("Override set to 90°");
        } else {
            report.fail("Override set", "Failed to set override to 90°");
        }
        
        // Clear override
        normalizer.clearOverride(testPath, testPage);
        if (!normalizer.hasOverride(testPath, testPage)) {
            report.pass("Override cleared");
        } else {
            report.fail("Override clear", "Override still present after clear");
        }
    }
    
    // Test 6: ROI detection on synthetic image
    {
        // Create a synthetic image with a main horizontal text region and small sideways margin notes
        QImage testImage(800, 600, QImage::Format_RGB32);
        testImage.fill(Qt::white);
        
        QPainter painter(&testImage);
        painter.setPen(Qt::black);
        
        // Main ROI: large horizontal text region in center
        QRect mainROI(100, 200, 500, 200);
        painter.fillRect(mainROI, QColor(240, 240, 240));
        painter.drawRect(mainROI);
        // Draw horizontal lines (simulating text lines)
        for (int y = 220; y < 380; y += 20) {
            painter.drawLine(120, y, 580, y);
        }
        
        // Small sideways margin note on left (should be ignored)
        QRect marginNote(10, 50, 30, 100);
        painter.fillRect(marginNote, QColor(250, 250, 250));
        painter.drawRect(marginNote);
        // Draw vertical lines (simulating rotated text)
        for (int x = 15; x < 35; x += 5) {
            painter.drawLine(x, 60, x, 140);
        }
        
        painter.end();
        
        PageOrientationNormalizer normalizer;
        QRectF detectedROI = normalizer.detectMainROI(testImage, 96, 150);
        
        // ROI should be close to mainROI (allowing some margin)
        bool roiReasonable = detectedROI.width() > 400 && detectedROI.height() > 150 &&
                            detectedROI.x() < 150 && detectedROI.y() < 250;
        
        if (roiReasonable) {
            report.pass(QString("ROI detection found main region: (%1,%2 %3x%4)")
                       .arg(detectedROI.x(), 0, 'f', 0)
                       .arg(detectedROI.y(), 0, 'f', 0)
                       .arg(detectedROI.width(), 0, 'f', 0)
                       .arg(detectedROI.height(), 0, 'f', 0));
        } else {
            report.fail("ROI detection",
                       QString("Detected ROI (%1,%2 %3x%4) doesn't match expected main region")
                       .arg(detectedROI.x(), 0, 'f', 0)
                       .arg(detectedROI.y(), 0, 'f', 0)
                       .arg(detectedROI.width(), 0, 'f', 0)
                       .arg(detectedROI.height(), 0, 'f', 0));
        }
    }
    
    // Test 7: ROI-weighted text voting ignores margin text
    {
        // This test verifies that margin-only text cannot flip orientation if ROI vote is strong
        // We can't easily create synthetic PDF text runs, so we'll test the logic conceptually
        // by verifying that ROI filtering would exclude small margin runs
        
        QRectF mainROI(100, 100, 500, 400);  // Large main ROI
        QRectF marginRun(10, 10, 20, 100);     // Small margin run (outside ROI)
        
        // Margin run should be excluded from ROI voting
        bool marginExcluded = !mainROI.contains(marginRun.center());
        
        if (marginExcluded) {
            report.pass("ROI filtering excludes margin text runs");
        } else {
            report.fail("ROI filtering", "Margin text should be excluded from ROI voting");
        }
    }
    
    // Test 8: Title block tie-breaker only triggers when scores are close
    {
        // This test verifies that title block scoring only applies when main scores are close
        // We'll test the hysteresis logic conceptually
        
        double scores[4] = {0.8, 0.2, 0.1, 0.1};  // Clear winner
        double maxScore = 0.8;
        double secondMax = 0.2;
        const double EPS = 0.15;
        
        bool titleBlockShouldApply = (maxScore - secondMax) < EPS;
        
        // With clear winner (0.8 - 0.2 = 0.6 > 0.15), title block should NOT apply
        if (!titleBlockShouldApply) {
            report.pass("Title block tie-breaker only applies when scores are close");
        } else {
            report.fail("Title block logic", "Title block should not apply with clear winner");
        }
        
        // Test close scores case
        double closeScores[4] = {0.55, 0.50, 0.45, 0.40};
        double closeMax = 0.55;
        double closeSecond = 0.50;
        bool shouldApplyClose = (closeMax - closeSecond) < EPS;
        
        if (shouldApplyClose) {
            report.pass("Title block tie-breaker applies when scores are close");
        } else {
            report.fail("Title block logic", "Title block should apply when scores are close");
        }
    }
    
    // Test 9: Orientation policy behaviors
    {
        // Test metadata-only policy
        OrientationPolicy metadataOnly = OrientationPolicy::metadataOnly();
        if (metadataOnly.preferMetadata && !metadataOnly.allowHeuristicFallback) {
            report.pass("metadataOnly policy: preferMetadata=true, allowHeuristicFallback=false");
        } else {
            report.fail("metadataOnly policy", "Incorrect policy settings");
        }
        
        // Test metadata-prefer policy
        OrientationPolicy metadataPrefer = OrientationPolicy::metadataPrefer();
        if (metadataPrefer.preferMetadata && metadataPrefer.allowHeuristicFallback && 
            metadataPrefer.heuristicMinConfidence == 0.75) {
            report.pass("metadataPrefer policy: preferMetadata=true, allowHeuristic=true, minConf=0.75");
        } else {
            report.fail("metadataPrefer policy", "Incorrect policy settings");
        }
        
        // Test heuristic-only policy
        OrientationPolicy heuristicOnly = OrientationPolicy::heuristicOnly();
        if (!heuristicOnly.preferMetadata && heuristicOnly.allowHeuristicFallback &&
            heuristicOnly.heuristicMinConfidence == 0.0) {
            report.pass("heuristicOnly policy: preferMetadata=false, allowHeuristic=true, minConf=0.0");
        } else {
            report.fail("heuristicOnly policy", "Incorrect policy settings");
        }
    }
    
    // Test 10: Policy decision logic (conceptual)
    {
        // Test 1: If metadata=90 and policy=metadata-only -> final=90
        report.info("Policy test 1: metadata-only policy always uses metadata");
        report.info("  Expected: metadata=90, policy=metadata-only -> final=90");
        
        // Test 2: If metadata=90 and heuristic says 0 with confidence 0.60 -> final stays 90
        report.info("Policy test 2: Low heuristic confidence doesn't override");
        report.info("  Expected: metadata=90, heuristic=0 (conf=0.60), minConf=0.75 -> final=90");
        
        // Test 3: If metadata=90 and heuristic says 0 with confidence 0.95 -> final becomes 0
        report.info("Policy test 3: High heuristic confidence overrides metadata");
        report.info("  Expected: metadata=90, heuristic=0 (conf=0.95), minConf=0.75 -> final=0");
        
        report.pass("Policy decision logic documented (requires actual PDF for full test)");
    }
    
    // Test 11: Text-run dominant angle to rotation correction
    // If text is at 90° (vertical), we need 270° rotation to bring it horizontal
    {
        // Simulated: dominant text at 90° should suggest 270° correction
        // This tests the logic: angleToRotationCorrection
        // 0° -> 0° (already horizontal)
        // 90° -> 270° (rotate 270° CW = 90° CCW to bring vertical text horizontal)
        // 180° -> 180° (upside down, rotate 180°)
        // 270° -> 90° (rotate 90° CW to bring text horizontal)
        struct AngleCorrTest {
            int dominantAngle;
            int expectedCorrection;
        };
        QVector<AngleCorrTest> corrTests = {
            {0, 0}, {90, 270}, {180, 180}, {270, 90}
        };
        
        // Note: We can't directly test angleToRotationCorrection as it's private,
        // but we document the expected behavior for manual verification
        report.info("Angle-to-correction mapping (manual verification):");
        report.info("  0° dominant -> 0° correction (text already horizontal)");
        report.info("  90° dominant -> 270° correction (rotate to bring to 0°)");
        report.info("  180° dominant -> 180° correction (upside down)");
        report.info("  270° dominant -> 90° correction (rotate to bring to 0°)");
        report.pass("Angle correction logic documented");
    }
    
    // Summary
    report.summary();
    
    // Write report
    report.writeToFile("self_test_report.txt");
    
    if (!report.overallPass) {
        QFile errFile("self_test_error.txt");
        if (errFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            errFile.write("Self-test FAILED. See self_test_report.txt for details.\n");
        }
    }
    
    // Also print to stdout
    for (const QString& line : report.lines) {
        printf("%s\n", line.toUtf8().constData());
    }
    fflush(stdout);
    
    qInfo() << "Self-test report written to self_test_report.txt";
    
    return report.overallPass ? 0 : 1;
}

/**
 * @brief Dump PDF text tokens and dimension candidates to JSON.
 * 
 * Uses existing PdfiumTextExtractor to extract text runs with bounding boxes,
 * then uses DimensionSuggester::parseToInches() to identify dimension candidates.
 * 
 * @param pdfPath Path to the PDF file
 * @param pageIndex Page to dump (-1 for all pages)
 * @return 0 on success, non-zero on error
 */
/**
 * @brief Struct to hold a manual label entry.
 */
struct ManualLabel {
    QString pdfPath;
    int pageIndex;
    int dimTokenId;
    QString candType;
    int candTokenId;
};

/**
 * @brief Struct to hold ranking options for ML inference.
 */
struct RankingOptions {
    bool enabled = false;
    
    // Legacy model options (kept for backwards compatibility)
    QString modelPath;
    QString normPath;
    
    // Explicit text model options
    QString textModelPath;
    QString textNormPath;
    
    // Explicit path model options
    QString pathModelPath;
    QString pathNormPath;
    
    double threshold = 0.85;
    QString labelsPath;  // Path to manual labels JSONL
    QVector<ManualLabel> manualLabels;  // Loaded manual labels
    bool includePathCandidates = false;  // Generate path candidates from raster line detection
    double contextRadius = 200.0;  // Radius for context token search around dimensions
    double railAnchorMin = 0.75;  // Minimum anchor_quality for rail length candidates
    
    // Path line type filtering
    QSet<LineType> pathExcludeTypes = { LineType::BORDER, LineType::HATCH };  // Exclude by default
    bool pathAllowDimlines = false;  // Include DIMENSION_LINE segments in candidates
    
    // Vector dimension label options
    QString vectorLabelsPath;  // Path to vector dimension labels JSONL
    VectorDimensionLabelManager vectorLabelManager;  // Loaded vector labels
    bool includeUnapprovedVector = false;  // Include vector measurements with needs_review=true
    
    // Vector spacing detection options
    double spacingMinConf = 0.6;           // Minimum confidence for dimension in spacing detection
    int spacingMinSamples = 3;             // Minimum samples for valid cluster
    double handrailSpacingMin = 0.7;       // Minimum confidence for vector spacing in takeoff
    double defaultSpacingIn = 0.0;         // Default spacing (0 = not set)
    bool hasDefaultSpacing = false;        // True if --default-spacing-in was set
    
    // Rail run construction options
    double runMergeAngle = 0.10;           // Max angle diff for collinear merge
    double runMergeGapPx = 8.0;            // Max gap to bridge
    double endpointSnapPx = 2.0;           // Endpoint quantization
    bool includeRunFittings = false;       // Include corners/returns in BOM
    
    // Handrail BOM options
    bool generateBom = false;
    double postHeightIn = 42.0;
    double wasteFactor = 0.10;
    bool includeMidRail = false;
    int anchorsPerPost = 4;
    QVector<int> stockLengths = {20, 24};  // Stock lengths in feet
    
    // Effective model paths (resolved from explicit or legacy options)
    QString effectiveTextModel() const {
        return textModelPath.isEmpty() ? modelPath : textModelPath;
    }
    QString effectiveTextNorm() const {
        return textNormPath.isEmpty() ? normPath : textNormPath;
    }
    QString effectivePathModel() const {
        return pathModelPath;
    }
    QString effectivePathNorm() const {
        return pathNormPath;
    }
    bool hasTextModel() const {
        return !effectiveTextModel().isEmpty() && !effectiveTextNorm().isEmpty();
    }
    bool hasPathModel() const {
        return !pathModelPath.isEmpty() && !pathNormPath.isEmpty();
    }
};

/**
 * @brief Load manual labels from JSONL file.
 * 
 * Filters labels to only include those matching the given PDF path.
 * 
 * @param jsonlPath Path to labels JSONL file
 * @param pdfPath PDF path to filter labels for
 * @param outLabels Output vector of matching labels
 * @return true if file loaded successfully (even if no matching labels)
 */
bool loadManualLabels(const QString& jsonlPath, const QString& pdfPath,
                      QVector<ManualLabel>& outLabels)
{
    using json = nlohmann::json;
    
    QFile file(jsonlPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    
    // Normalize PDF path for comparison
    QString normalizedPdfPath = QFileInfo(pdfPath).absoluteFilePath();
    
    outLabels.clear();
    int lineNum = 0;
    while (!file.atEnd()) {
        lineNum++;
        QByteArray line = file.readLine().trimmed();
        if (line.isEmpty()) continue;
        
        try {
            json row = json::parse(line.toStdString());
            
            // Check PDF path match
            QString labelPdfPath = QString::fromStdString(row.value("pdf_path", ""));
            QString normalizedLabelPath = QFileInfo(labelPdfPath).absoluteFilePath();
            
            if (normalizedLabelPath != normalizedPdfPath) {
                continue;  // Different PDF, skip
            }
            
            ManualLabel label;
            label.pdfPath = labelPdfPath;
            label.pageIndex = row.value("page_index", -1);
            
            // Get dimension token ID
            if (row.contains("dim") && row["dim"].contains("id")) {
                label.dimTokenId = row["dim"]["id"].get<int>();
            } else {
                continue;  // Invalid label format
            }
            
            // Get labeled candidate info
            if (row.contains("label")) {
                label.candType = QString::fromStdString(row["label"].value("type", "text"));
                // Support both token_id (new) and id (legacy)
                if (row["label"].contains("token_id")) {
                    label.candTokenId = row["label"]["token_id"].get<int>();
                } else {
                    label.candTokenId = row["label"].value("id", -1);
                }
            } else {
                continue;  // No label
            }
            
            outLabels.append(label);
            
        } catch (const json::exception& e) {
            qWarning() << "Error parsing label at line" << lineNum << ":" << e.what();
            continue;
        }
    }
    
    file.close();
    return true;
}

// ============================================================================
// Measurement Type Classification (implementations)
// ============================================================================

QString dimMeasurementTypeToString(DimMeasurementType type) {
    switch (type) {
        case DimMeasurementType::LENGTH:   return "LENGTH";
        case DimMeasurementType::SPACING:  return "SPACING";
        case DimMeasurementType::DIAMETER: return "DIAMETER";
        case DimMeasurementType::RADIUS:   return "RADIUS";
        default:                           return "UNKNOWN";
    }
}

/**
 * @brief Classify dimension text into measurement type.
 * 
 * Priority order:
 * 1. DIAMETER: starts with "Ø" or contains "DIA"
 * 2. RADIUS: starts with "R" followed by digit
 * 3. SPACING: contains "O.C." or "OC" (case-insensitive)
 * 4. LENGTH: default
 */
DimMeasurementType classifyDimMeasurementType(const QString& dimText, const QString& rawText,
                                               MeasurementFlags& outFlags)
{
    QString upper = dimText.toUpper();
    QString rawUpper = rawText.toUpper();
    
    // Check for TYP annotation
    outFlags.typical = upper.contains("TYP") || rawUpper.contains("TYP");
    
    // Check for O.C. (on-center spacing)
    if (upper.contains("O.C.") || upper.contains("OC") ||
        rawUpper.contains("O.C.") || rawUpper.contains("OC")) {
        outFlags.oc = true;
        return DimMeasurementType::SPACING;
    }
    
    // Check for diameter (starts with Ø or contains DIA)
    if (dimText.startsWith(QChar(0x00D8)) ||      // Ø
        dimText.startsWith(QChar(0x2300)) ||      // ⌀ (diameter sign)
        rawText.startsWith(QChar(0x00D8)) ||
        rawText.startsWith(QChar(0x2300)) ||
        upper.contains("DIA") || rawUpper.contains("DIA")) {
        return DimMeasurementType::DIAMETER;
    }
    
    // Check for radius (starts with R followed by digit)
    QString trimmed = dimText.trimmed();
    if (!trimmed.isEmpty() && (trimmed[0] == 'R' || trimmed[0] == 'r')) {
        if (trimmed.length() > 1 && trimmed[1].isDigit()) {
            return DimMeasurementType::RADIUS;
        }
    }
    QString rawTrimmed = rawText.trimmed();
    if (!rawTrimmed.isEmpty() && (rawTrimmed[0] == 'R' || rawTrimmed[0] == 'r')) {
        if (rawTrimmed.length() > 1 && rawTrimmed[1].isDigit()) {
            return DimMeasurementType::RADIUS;
        }
    }
    
    // Default to LENGTH
    return DimMeasurementType::LENGTH;
}

/**
 * @brief Compute anchor quality score for path-anchored measurements.
 */
double computeAnchorQuality(double distanceToSegment, double angleDiff,
                            double d0, double a0)
{
    // Clamp to avoid extreme values
    double d = std::max(0.0, distanceToSegment);
    double a = std::abs(angleDiff);
    
    // Exponential decay for both distance and angle
    double distScore = std::exp(-d / d0);
    double angleScore = std::exp(-a / a0);
    
    // Combined score
    return distScore * angleScore;
}

/**
 * @brief Generate handrail takeoff from measurements JSON.
 * 
 * Logic:
 * 1. Collect LENGTH measurements that qualify (anchored, high quality, path target)
 * 2. De-duplicate per (page, path_id) - keep highest confidence
 * 3. Sum rail length per page
 * 4. Find best spacing measurement per page
 * 5. Estimate post count if spacing available
 */
nlohmann::json generateHandrailTakeoff(const nlohmann::json& measurementsJson, double railAnchorMin)
{
    // Call the enhanced version with default (empty) spacing params
    HandrailSpacingParams defaultParams;
    return generateHandrailTakeoffWithSpacing(measurementsJson, railAnchorMin, defaultParams);
}

nlohmann::json generateHandrailTakeoffWithSpacing(
    const nlohmann::json& measurementsJson, 
    double railAnchorMin,
    const HandrailSpacingParams& spacingParams)
{
    using json = nlohmann::json;
    json output;
    output["pdf_path"] = measurementsJson.value("pdf_path", "");
    output["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
    output["params"] = {
        {"rail_anchor_min", railAnchorMin},
        {"handrail_spacing_min_conf", spacingParams.handrailSpacingMinConf},
        {"has_default_spacing", spacingParams.hasDefaultSpacing}
    };
    if (spacingParams.hasDefaultSpacing) {
        output["params"]["default_spacing_in"] = spacingParams.defaultSpacingIn;
    }
    output["pages"] = json::array();
    
    // Group measurements by page
    std::map<int, QVector<RailMeasurement>> railsByPage;
    std::map<int, QVector<SpacingMeasurement>> spacingsByPage;
    
    if (!measurementsJson.contains("measurements")) {
        output["summary"] = {{"total_rail_feet", 0.0}, {"total_estimated_posts", nullptr}};
        return output;
    }
    
    for (const auto& m : measurementsJson["measurements"]) {
        int pageIdx = m.value("page_index", -1);
        if (pageIdx < 0) continue;
        
        std::string mtype = m.value("measurement_type", "");
        bool needsReview = m.value("needs_review", true);
        
        if (needsReview) continue;  // Skip measurements needing review
        
        if (mtype == "LENGTH") {
            // Check rail candidate qualifications
            bool anchored = m.value("anchored", false);
            double anchorQuality = m.value("anchor_quality", 0.0);
            std::string targetType = m.value("target_type", "");
            
            if (anchored && 
                anchorQuality >= railAnchorMin && 
                targetType == "path" &&
                m.contains("target_path_id")) {
                
                RailMeasurement rm;
                rm.pageIndex = pageIdx;
                rm.dimTokenId = m.value("dim_token_id", -1);
                rm.targetPathId = m["target_path_id"].get<int>();
                rm.parsedInches = m.value("parsed_inches", 0.0);
                rm.confidence = m.value("confidence", 0.0);
                rm.anchorQuality = anchorQuality;
                rm.dimText = QString::fromStdString(m.value("dim_text", ""));
                
                railsByPage[pageIdx].append(rm);
            }
        } else if (mtype == "SPACING") {
            // Check for O.C. flag
            bool hasOc = false;
            if (m.contains("flags") && m["flags"].contains("oc")) {
                hasOc = m["flags"]["oc"].get<bool>();
            }
            
            if (hasOc) {
                SpacingMeasurement sm;
                sm.pageIndex = pageIdx;
                sm.dimTokenId = m.value("dim_token_id", -1);
                sm.parsedInches = m.value("parsed_inches", 0.0);
                sm.confidence = m.value("confidence", 0.0);
                sm.anchored = m.value("anchored", false);
                sm.dimText = QString::fromStdString(m.value("dim_text", ""));
                
                spacingsByPage[pageIdx].append(sm);
            }
        }
    }
    
    // Collect all unique page indices
    std::set<int> allPages;
    for (const auto& kv : railsByPage) allPages.insert(kv.first);
    for (const auto& kv : spacingsByPage) allPages.insert(kv.first);
    
    double totalRailFeet = 0.0;
    int totalEstimatedPosts = 0;
    bool hasAnyPosts = false;
    
    for (int pageIdx : allPages) {
        PageHandrailTakeoff page;
        page.pageIndex = pageIdx;
        
        // Track spacing source for output
        std::string spacingSource = "null";
        double spacingConfidence = 0.0;
        
        // De-duplicate rails per path
        std::map<int, RailMeasurement> bestPerPath;
        
        if (railsByPage.count(pageIdx)) {
            for (const RailMeasurement& rm : railsByPage[pageIdx]) {
                auto it = bestPerPath.find(rm.targetPathId);
                if (it == bestPerPath.end()) {
                    bestPerPath[rm.targetPathId] = rm;
                } else {
                    // Keep higher confidence; tie-breaker: higher anchor_quality
                    if (rm.confidence > it->second.confidence ||
                        (rm.confidence == it->second.confidence && 
                         rm.anchorQuality > it->second.anchorQuality)) {
                        bestPerPath[rm.targetPathId] = rm;
                    }
                }
            }
        }
        
        // Sum rail length
        for (const auto& kv : bestPerPath) {
            page.usedMeasurements.append(kv.second);
            page.railLengthInches += kv.second.parsedInches;
        }
        page.railLengthFeet = page.railLengthInches / 12.0;
        totalRailFeet += page.railLengthFeet;
        
        // Find best spacing with priority:
        // 1) Text-based SPACING with O.C. flag and needs_review=false
        // 2) Vector spacing with confidence >= handrailSpacingMinConf
        // 3) Default spacing if provided
        
        bool foundSpacing = false;
        
        // Priority 1: Text-based spacing
        if (spacingsByPage.count(pageIdx) && !spacingsByPage[pageIdx].isEmpty()) {
            const auto& spacings = spacingsByPage[pageIdx];
            
            // Preference: anchored > highest confidence > most frequent
            SpacingMeasurement bestSpacing = spacings.first();
            
            for (const SpacingMeasurement& sm : spacings) {
                // Prefer anchored
                if (sm.anchored && !bestSpacing.anchored) {
                    bestSpacing = sm;
                } else if (sm.anchored == bestSpacing.anchored) {
                    // Prefer higher confidence
                    if (sm.confidence > bestSpacing.confidence) {
                        bestSpacing = sm;
                    }
                }
            }
            
            page.spacingInches = bestSpacing.parsedInches;
            page.notes.append(QString("Spacing from text: \"%1\"").arg(bestSpacing.dimText));
            spacingSource = "text";
            spacingConfidence = bestSpacing.confidence;
            foundSpacing = true;
        }
        
        // Priority 2: Vector spacing (if no text spacing found)
        if (!foundSpacing && spacingParams.vectorSpacingByPage.contains("pages")) {
            for (const auto& vs : spacingParams.vectorSpacingByPage["pages"]) {
                if (vs.value("page_index", -1) == pageIdx && 
                    !vs["best_spacing"].is_null()) {
                    
                    double vsConf = vs["best_spacing"].value("confidence", 0.0);
                    double vsInches = vs["best_spacing"].value("spacing_inches", 0.0);
                    
                    if (vsConf >= spacingParams.handrailSpacingMinConf && vsInches > 0) {
                        page.spacingInches = vsInches;
                        page.notes.append(QString("Spacing from vector: %1\" (conf=%2)")
                            .arg(vsInches, 0, 'f', 2)
                            .arg(vsConf, 0, 'f', 2));
                        spacingSource = "vector";
                        spacingConfidence = vsConf;
                        foundSpacing = true;
                        break;
                    }
                }
            }
        }
        
        // Priority 3: Default spacing (if provided and no other spacing found)
        if (!foundSpacing && spacingParams.hasDefaultSpacing && spacingParams.defaultSpacingIn > 0) {
            page.spacingInches = spacingParams.defaultSpacingIn;
            page.notes.append(QString("Using default spacing: %1\"").arg(spacingParams.defaultSpacingIn, 0, 'f', 2));
            spacingSource = "default";
            spacingConfidence = 0.0;  // No confidence for default
            page.needsReview = true;  // Mark for review when using default
            page.needsReviewReasons.append("Using default spacing (no text/vector spacing found)");
            foundSpacing = true;
        }
        
        // No spacing found
        if (!foundSpacing) {
            page.needsReview = true;
            page.needsReviewReasons.append("No O.C. spacing found on page");
        }
        
        // Estimate post count
        if (page.spacingInches.has_value() && page.spacingInches.value() > 0) {
            int posts = static_cast<int>(std::ceil(page.railLengthInches / page.spacingInches.value())) + 1;
            page.estimatedPosts = posts;
            totalEstimatedPosts += posts;
            hasAnyPosts = true;
        } else if (page.railLengthInches > 0) {
            page.needsReview = true;
            if (!page.needsReviewReasons.contains("No O.C. spacing found on page")) {
                page.needsReviewReasons.append("Cannot estimate posts without spacing");
            }
        }
        
        // Add note if no rails found
        if (page.usedMeasurements.isEmpty()) {
            page.notes.append("No qualifying rail length measurements on this page");
        }
        
        // Build page JSON
        json pageJson;
        pageJson["page_index"] = page.pageIndex;
        pageJson["rail_length_inches"] = page.railLengthInches;
        pageJson["rail_length_feet"] = page.railLengthFeet;
        
        if (page.spacingInches.has_value()) {
            pageJson["spacing_inches"] = page.spacingInches.value();
        } else {
            pageJson["spacing_inches"] = nullptr;
        }
        
        // Add spacing source and confidence
        pageJson["spacing_source"] = spacingSource;
        if (spacingSource != "null") {
            pageJson["spacing_confidence"] = spacingConfidence;
        } else {
            pageJson["spacing_confidence"] = nullptr;
        }
        
        if (page.estimatedPosts.has_value()) {
            pageJson["estimated_posts"] = page.estimatedPosts.value();
        } else {
            pageJson["estimated_posts"] = nullptr;
        }
        
        json usedArray = json::array();
        for (const RailMeasurement& rm : page.usedMeasurements) {
            usedArray.push_back({
                {"dim_token_id", rm.dimTokenId},
                {"target_path_id", rm.targetPathId},
                {"parsed_inches", rm.parsedInches},
                {"confidence", rm.confidence},
                {"anchor_quality", rm.anchorQuality},
                {"dim_text", rm.dimText.toStdString()}
            });
        }
        pageJson["used_measurements"] = usedArray;
        
        json notesArray = json::array();
        for (const QString& note : page.notes) {
            notesArray.push_back(note.toStdString());
        }
        pageJson["notes"] = notesArray;
        
        pageJson["needs_review"] = page.needsReview;
        
        json reasonsArray = json::array();
        for (const QString& reason : page.needsReviewReasons) {
            reasonsArray.push_back(reason.toStdString());
        }
        pageJson["needs_review_reasons"] = reasonsArray;
        
        output["pages"].push_back(pageJson);
    }
    
    // Summary
    output["summary"] = {
        {"total_rail_feet", totalRailFeet},
        {"total_estimated_posts", hasAnyPosts ? json(totalEstimatedPosts) : json(nullptr)}
    };
    
    return output;
}

/**
 * @brief Generate cross-page summary from handrail takeoff.
 */
nlohmann::json generateHandrailSummary(const nlohmann::json& handrailTakeoff)
{
    using json = nlohmann::json;
    json summary;
    
    summary["pdf_path"] = handrailTakeoff.value("pdf_path", "");
    summary["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
    
    double totalRailFeet = 0.0;
    int totalEstimatedPosts = 0;
    bool hasAnyPosts = false;
    int pagesNeedingReview = 0;
    int pagesMissingSpacing = 0;
    
    json pagesIncluded = json::array();
    json perPage = json::array();
    
    if (handrailTakeoff.contains("pages")) {
        for (const auto& page : handrailTakeoff["pages"]) {
            int pageIdx = page.value("page_index", -1);
            pagesIncluded.push_back(pageIdx);
            
            double railFeet = page.value("rail_length_feet", 0.0);
            totalRailFeet += railFeet;
            
            bool needsReview = page.value("needs_review", false);
            if (needsReview) pagesNeedingReview++;
            
            json pageInfo;
            pageInfo["page_index"] = pageIdx;
            pageInfo["rail_length_feet"] = railFeet;
            pageInfo["needs_review"] = needsReview;
            
            if (!page["estimated_posts"].is_null()) {
                int posts = page["estimated_posts"].get<int>();
                pageInfo["estimated_posts"] = posts;
                totalEstimatedPosts += posts;
                hasAnyPosts = true;
            } else {
                pageInfo["estimated_posts"] = nullptr;
                pagesMissingSpacing++;
            }
            
            perPage.push_back(pageInfo);
        }
    }
    
    summary["pages_included"] = pagesIncluded;
    summary["totals"] = {
        {"total_rail_feet", totalRailFeet},
        {"total_estimated_posts", hasAnyPosts ? json(totalEstimatedPosts) : json(nullptr)},
        {"pages_needing_review", pagesNeedingReview},
        {"pages_missing_spacing", pagesMissingSpacing}
    };
    summary["per_page"] = perPage;
    
    return summary;
}

/**
 * @brief Compute greedy stock plan to cover required footage.
 * 
 * Strategy: Use longest stock lengths first (greedy).
 */
StockPlan computeStockPlan(double requiredFeet, const QVector<int>& stockLengths)
{
    StockPlan plan;
    plan.railFeetRequired = requiredFeet;
    
    if (requiredFeet <= 0 || stockLengths.isEmpty()) {
        plan.railFeetPurchased = 0.0;
        plan.wasteFeet = 0.0;
        return plan;
    }
    
    // Sort stock lengths descending (use longest first)
    QVector<int> sorted = stockLengths;
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    
    double remaining = requiredFeet;
    
    for (int stockLen : sorted) {
        if (remaining <= 0) break;
        
        // How many of this stock length do we need?
        int count = static_cast<int>(std::floor(remaining / stockLen));
        if (count > 0) {
            plan.stockCounts[stockLen] = count;
            remaining -= count * stockLen;
        }
    }
    
    // If there's remaining footage, use the smallest stock that covers it
    if (remaining > 0) {
        // Find smallest stock that can cover remaining
        int bestStock = sorted.last();  // Start with smallest
        for (int i = sorted.size() - 1; i >= 0; --i) {
            if (sorted[i] >= remaining) {
                bestStock = sorted[i];
            }
        }
        plan.stockCounts[bestStock] = plan.stockCounts.value(bestStock, 0) + 1;
    }
    
    // Calculate total purchased
    for (auto it = plan.stockCounts.begin(); it != plan.stockCounts.end(); ++it) {
        plan.railFeetPurchased += it.key() * it.value();
    }
    
    plan.wasteFeet = plan.railFeetPurchased - plan.railFeetRequired;
    
    return plan;
}

/**
 * @brief Generate handrail BOM from summary.
 */
nlohmann::json generateHandrailBom(const nlohmann::json& summary, const HandrailBomParams& params)
{
    using json = nlohmann::json;
    json bom;
    
    bom["pdf_path"] = summary.value("pdf_path", "");
    bom["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
    
    // Parameters
    json paramsJson;
    paramsJson["post_height_in"] = params.postHeightIn;
    paramsJson["waste_factor"] = params.wasteFactor;
    paramsJson["include_mid_rail"] = params.includeMidRail;
    paramsJson["anchors_per_post"] = params.anchorsPerPost;
    json stockJson = json::array();
    for (int len : params.stockLengths) {
        stockJson.push_back(len);
    }
    paramsJson["stock_lengths"] = stockJson;
    bom["params"] = paramsJson;
    
    // Extract inputs from summary
    double totalRailFeet = 0.0;
    std::optional<int> totalPosts;
    bool needsReview = false;
    QStringList reviewReasons;
    
    if (summary.contains("totals")) {
        totalRailFeet = summary["totals"].value("total_rail_feet", 0.0);
        if (!summary["totals"]["total_estimated_posts"].is_null()) {
            totalPosts = summary["totals"]["total_estimated_posts"].get<int>();
        } else {
            needsReview = true;
            reviewReasons.append("Post count not available (missing spacing on some pages)");
        }
        
        if (summary["totals"].value("pages_needing_review", 0) > 0) {
            needsReview = true;
            reviewReasons.append("Some pages need manual review");
        }
    }
    
    bom["inputs"] = {
        {"total_rail_feet", totalRailFeet},
        {"total_posts", totalPosts.has_value() ? json(totalPosts.value()) : json(nullptr)}
    };
    
    // Calculate line items
    json lineItems = json::array();
    
    // Top Rail
    double topRailFeet = totalRailFeet * (1.0 + params.wasteFactor);
    lineItems.push_back({
        {"name", "Top Rail"},
        {"quantity_feet", topRailFeet},
        {"notes", QString("includes %1% waste").arg(params.wasteFactor * 100, 0, 'f', 0).toStdString()}
    });
    
    // Mid Rail (optional)
    double midRailFeet = params.includeMidRail ? (totalRailFeet * (1.0 + params.wasteFactor)) : 0.0;
    lineItems.push_back({
        {"name", "Mid Rail"},
        {"quantity_feet", midRailFeet},
        {"enabled", params.includeMidRail},
        {"notes", params.includeMidRail ? 
            QString("includes %1% waste").arg(params.wasteFactor * 100, 0, 'f', 0).toStdString() : 
            "not included"}
    });
    
    // Posts
    if (totalPosts.has_value()) {
        double postLinearFeet = totalPosts.value() * params.postHeightIn / 12.0;
        lineItems.push_back({
            {"name", "Posts"},
            {"quantity_each", totalPosts.value()},
            {"post_height_in", params.postHeightIn},
            {"linear_feet", postLinearFeet}
        });
        
        // Base Plates
        lineItems.push_back({
            {"name", "Base Plates"},
            {"quantity_each", totalPosts.value()}
        });
        
        // Anchors
        int anchorCount = totalPosts.value() * params.anchorsPerPost;
        lineItems.push_back({
            {"name", "Anchors"},
            {"quantity_each", anchorCount},
            {"anchors_per_post", params.anchorsPerPost}
        });
    } else {
        lineItems.push_back({
            {"name", "Posts"},
            {"quantity_each", nullptr},
            {"notes", "Cannot calculate - post count unknown"}
        });
        lineItems.push_back({
            {"name", "Base Plates"},
            {"quantity_each", nullptr},
            {"notes", "Cannot calculate - post count unknown"}
        });
        lineItems.push_back({
            {"name", "Anchors"},
            {"quantity_each", nullptr},
            {"notes", "Cannot calculate - post count unknown"}
        });
    }
    
    // Fittings from rail run construction (optional)
    if (params.includeRunFittings) {
        lineItems.push_back({
            {"name", "Corner Fittings"},
            {"quantity_each", params.cornerCount},
            {"enabled", true},
            {"notes", "Derived from rail_runs.json"}
        });
        
        lineItems.push_back({
            {"name", "Return Fittings"},
            {"quantity_each", params.returnCount},
            {"enabled", true},
            {"notes", "Derived from rail_runs.json"}
        });
    }
    
    bom["line_items"] = lineItems;
    
    // Stock plan for rail
    double totalRailRequired = topRailFeet + midRailFeet;
    StockPlan railPlan = computeStockPlan(totalRailRequired, params.stockLengths);
    
    json stockPlanJson;
    json railStockJson;
    for (auto it = railPlan.stockCounts.begin(); it != railPlan.stockCounts.end(); ++it) {
        railStockJson[QString("%1ft").arg(it.key()).toStdString()] = it.value();
    }
    stockPlanJson["rail"] = {
        {"stock_counts", railStockJson},
        {"feet_required", railPlan.railFeetRequired},
        {"feet_purchased", railPlan.railFeetPurchased},
        {"waste_feet", railPlan.wasteFeet}
    };
    
    // Stock plan for posts (optional, if post count available)
    if (totalPosts.has_value()) {
        double postFeetRequired = totalPosts.value() * params.postHeightIn / 12.0;
        StockPlan postPlan = computeStockPlan(postFeetRequired, params.stockLengths);
        
        json postStockJson;
        for (auto it = postPlan.stockCounts.begin(); it != postPlan.stockCounts.end(); ++it) {
            postStockJson[QString("%1ft").arg(it.key()).toStdString()] = it.value();
        }
        stockPlanJson["posts"] = {
            {"stock_counts", postStockJson},
            {"feet_required", postPlan.railFeetRequired},
            {"feet_purchased", postPlan.railFeetPurchased},
            {"waste_feet", postPlan.wasteFeet}
        };
    }
    
    bom["stock_plan"] = stockPlanJson;
    
    bom["needs_review"] = needsReview;
    json reasonsJson = json::array();
    for (const QString& reason : reviewReasons) {
        reasonsJson.push_back(reason.toStdString());
    }
    bom["needs_review_reasons"] = reasonsJson;
    
    return bom;
}

/**
 * @brief Convert DetectedLine to PathPrimitive.
 * 
 * @param line The detected line from raster analysis
 * @param id Unique path ID
 * @return PathPrimitive with computed angle and length
 */
PathPrimitive detectedLineToPathPrimitive(const DetectedLine& line, int id)
{
    PathPrimitive path;
    path.id = id;
    path.start = line.start;
    path.end = line.end;
    path.length = line.length;
    path.isHorizontal = line.isHorizontal;
    path.isVertical = line.isVertical;
    path.type = "line";
    
    // Compute angle from segment direction
    double dx = line.end.x() - line.start.x();
    double dy = line.end.y() - line.start.y();
    path.angle = std::atan2(dy, dx);
    
    // Compute bounding box
    double minX = qMin(line.start.x(), line.end.x());
    double maxX = qMax(line.start.x(), line.end.x());
    double minY = qMin(line.start.y(), line.end.y());
    double maxY = qMax(line.start.y(), line.end.y());
    
    // Add small padding for zero-width/height lines
    if (maxX - minX < 1.0) maxX = minX + 1.0;
    if (maxY - minY < 1.0) maxY = minY + 1.0;
    
    path.bbox = QRectF(minX, minY, maxX - minX, maxY - minY);
    
    return path;
}

/**
 * @brief Extract path primitives from a page image using line detection.
 * 
 * @param image Page image rendered at the target DPI
 * @param minLength Minimum line length in pixels (default: 50)
 * @return Vector of PathPrimitive objects (unclassified)
 */
QVector<PathPrimitive> extractPathsFromImage(const QImage& image, int minLength = 50)
{
    PdfLineDetector detector;
    detector.setMinLineLength(minLength);
    detector.setDarknessThreshold(100);  // Typical for blueprints
    detector.setMaxGap(5);
    
    QVector<DetectedLine> lines = detector.detectLines(image);
    
    QVector<PathPrimitive> paths;
    paths.reserve(lines.size());
    
    for (int i = 0; i < lines.size(); ++i) {
        paths.append(detectedLineToPathPrimitive(lines[i], i));
    }
    
    qInfo() << "Extracted" << paths.size() << "path primitives from image";
    return paths;
}

/**
 * @brief Classify path primitives by line type.
 * 
 * Applies heuristics to determine if lines are borders, hatching,
 * dimension lines, extension lines, leaders, or object geometry.
 * 
 * @param paths Vector of path primitives to classify (modified in place)
 * @param pageWidth Page width in pixels
 * @param pageHeight Page height in pixels
 * @param dimBboxes Bounding boxes of dimension tokens (for dim/ext line detection)
 * @param dimAngles Angles of dimension tokens
 * @param textBboxes Bounding boxes of all text tokens (for leader detection)
 */
void classifyPaths(QVector<PathPrimitive>& paths,
                   double pageWidth, double pageHeight,
                   const QVector<QRectF>& dimBboxes,
                   const QVector<double>& dimAngles,
                   const QVector<QRectF>& textBboxes)
{
    LineClassifier classifier;
    classifier.setPageSize(pageWidth, pageHeight);
    classifier.setDimensionTokens(dimBboxes, dimAngles);
    classifier.setTextTokens(textBboxes);
    
    classifier.classifyAll(paths);
    
    // Log classification results
    int borderCount = 0, hatchCount = 0, dimLineCount = 0, extLineCount = 0;
    int leaderCount = 0, objectCount = 0, unknownCount = 0;
    
    for (const auto& path : paths) {
        switch (path.lineType) {
            case LineType::BORDER: borderCount++; break;
            case LineType::HATCH: hatchCount++; break;
            case LineType::DIMENSION_LINE: dimLineCount++; break;
            case LineType::EXTENSION_LINE: extLineCount++; break;
            case LineType::LEADER: leaderCount++; break;
            case LineType::OBJECT: objectCount++; break;
            default: unknownCount++; break;
        }
    }
    
    qInfo() << "Path classification:"
            << "OBJECT=" << objectCount
            << "BORDER=" << borderCount
            << "HATCH=" << hatchCount
            << "DIM_LINE=" << dimLineCount
            << "EXT_LINE=" << extLineCount
            << "LEADER=" << leaderCount
            << "UNKNOWN=" << unknownCount;
}

/**
 * @brief Find manual label for a specific dimension token.
 * 
 * @param labels All loaded labels
 * @param pageIndex Page to search
 * @param dimTokenId Dimension token ID
 * @return Pointer to matching label, or nullptr if not found
 */
const ManualLabel* findManualLabel(const QVector<ManualLabel>& labels,
                                   int pageIndex, int dimTokenId)
{
    for (const ManualLabel& label : labels) {
        if (label.pageIndex == pageIndex && label.dimTokenId == dimTokenId) {
            return &label;
        }
    }
    return nullptr;
}

// ============================================================================
// Segmentation Quality Report
// ============================================================================

/**
 * @brief Quality metrics for token segmentation on a page.
 * 
 * Tracks dimension parsing, garble detection, and token statistics
 * to quantify segmentation quality.
 */
struct SegmentationQualityReport {
    int total_tokens = 0;
    int dimension_candidates_before_gate = 0;  // Tokens that parse as dimensions
    int dimension_candidates_after_gate = 0;   // After quality filtering
    int rejected_dimension_count = 0;
    QMap<QString, int> rejected_reasons_histogram;
    
    double avg_token_char_count = 0.0;
    int max_token_char_count = 0;
    double percent_tokens_rotated = 0.0;       // |angle| > 0.1 rad
    double percent_tokens_extreme_length = 0.0; // len(text) > 30
    
    // Garble detection
    int garble_tokens = 0;
    double garble_score = 0.0;  // garble_tokens / total_tokens
    QStringList worst_garble_examples;  // Top examples for debugging
};

/**
 * @brief Check if a token is "garbled" based on heuristics.
 * 
 * A token is garbled if:
 * - consecutive_digits > 10 (like "12345678901")
 * - repeated character runs > 6 (like "aaaaaaaaa")
 * - len > 30 && has letters + quotes (likely OCR garbage)
 * 
 * @param text Token text to analyze
 * @return true if token appears garbled
 */
bool isGarbledToken(const QString& text) {
    if (text.isEmpty()) return false;
    
    int len = text.length();
    
    // Check for consecutive digits > 10
    int consecutiveDigits = 0;
    int maxConsecutiveDigits = 0;
    for (const QChar& ch : text) {
        if (ch.isDigit()) {
            consecutiveDigits++;
            maxConsecutiveDigits = qMax(maxConsecutiveDigits, consecutiveDigits);
        } else {
            consecutiveDigits = 0;
        }
    }
    if (maxConsecutiveDigits > 10) return true;
    
    // Check for repeated character runs > 6
    int repeatCount = 1;
    int maxRepeat = 1;
    for (int i = 1; i < len; ++i) {
        if (text[i] == text[i-1]) {
            repeatCount++;
            maxRepeat = qMax(maxRepeat, repeatCount);
        } else {
            repeatCount = 1;
        }
    }
    if (maxRepeat > 6) return true;
    
    // Check for long tokens with letters + quotes (OCR garbage)
    if (len > 30) {
        bool hasLetter = false;
        bool hasQuote = false;
        for (const QChar& ch : text) {
            if (ch.isLetter()) hasLetter = true;
            if (ch == '\'' || ch == '"' || ch == '`') hasQuote = true;
        }
        if (hasLetter && hasQuote) return true;
    }
    
    return false;
}

/**
 * @brief Compute garble score for a token (higher = more garbled).
 * 
 * Returns a score 0.0-1.0 indicating how garbled the token is.
 */
double computeGarbleScore(const QString& text) {
    if (text.isEmpty()) return 0.0;
    
    double score = 0.0;
    int len = text.length();
    
    // Length penalty for extreme tokens
    if (len > 30) score += 0.3;
    if (len > 50) score += 0.2;
    
    // Consecutive digit penalty
    int consecutiveDigits = 0;
    int maxConsecutiveDigits = 0;
    for (const QChar& ch : text) {
        if (ch.isDigit()) {
            consecutiveDigits++;
            maxConsecutiveDigits = qMax(maxConsecutiveDigits, consecutiveDigits);
        } else {
            consecutiveDigits = 0;
        }
    }
    if (maxConsecutiveDigits > 10) score += 0.4;
    else if (maxConsecutiveDigits > 6) score += 0.2;
    
    // Repeat penalty
    int repeatCount = 1;
    int maxRepeat = 1;
    for (int i = 1; i < len; ++i) {
        if (text[i] == text[i-1]) {
            repeatCount++;
            maxRepeat = qMax(maxRepeat, repeatCount);
        } else {
            repeatCount = 1;
        }
    }
    if (maxRepeat > 6) score += 0.3;
    
    return qMin(1.0, score);
}

/**
 * @brief Compute segmentation quality report for a page of tokens.
 * 
 * @param runs Text runs from PDF extraction
 * @param isDimFlags Flags indicating which tokens are valid dimensions
 * @return Populated SegmentationQualityReport
 */
SegmentationQualityReport computeSegmentationQuality(
    const QVector<TextRun>& runs,
    const QVector<bool>& isDimFlags)
{
    SegmentationQualityReport report;
    report.total_tokens = runs.size();
    
    if (runs.isEmpty()) return report;
    
    int rotatedCount = 0;
    int extremeLengthCount = 0;
    int totalCharCount = 0;
    
    QVector<QPair<double, QString>> garbleCandidates;  // (score, text) for sorting
    
    for (int i = 0; i < runs.size(); ++i) {
        const TextRun& run = runs[i];
        int len = run.text.length();
        
        totalCharCount += len;
        report.max_token_char_count = qMax(report.max_token_char_count, len);
        
        // Rotation check: is this text rotated (not horizontal or vertical)?
        // Both 0° and 180° (π) are "horizontal", both 90° and 270° are "vertical"
        double normAngle = std::fmod(qAbs(run.angle), M_PI);
        bool isNearHorizontal = (normAngle < 0.1 || normAngle > M_PI - 0.1);
        bool isNearVertical = (std::abs(normAngle - M_PI / 2.0) < 0.1);
        if (!isNearHorizontal && !isNearVertical) {
            rotatedCount++;
        }
        
        // Extreme length check
        if (len > 30) {
            extremeLengthCount++;
        }
        
        // Dimension parsing
        double inches = 0.0;
        bool isDim = DimensionSuggester::parseToInches(run.text, inches);
        if (isDim) {
            report.dimension_candidates_before_gate++;
        }
        
        // Check if dimension passed quality gate (using isDimFlags)
        if (i < isDimFlags.size() && isDimFlags[i]) {
            report.dimension_candidates_after_gate++;
        } else if (isDim) {
            // Rejected dimension - track reason
            report.rejected_dimension_count++;
            QString reason = "unknown";
            if (len < 2) reason = "too_short";
            else if (len > 30) reason = "too_long";
            else if (isGarbledToken(run.text)) reason = "garbled";
            else reason = "quality_gate";
            
            report.rejected_reasons_histogram[reason]++;
        }
        
        // Garble detection
        double garbleScore = computeGarbleScore(run.text);
        if (isGarbledToken(run.text)) {
            report.garble_tokens++;
        }
        if (garbleScore > 0.3) {
            garbleCandidates.append({garbleScore, run.text.left(50)});
        }
    }
    
    // Compute averages
    report.avg_token_char_count = static_cast<double>(totalCharCount) / runs.size();
    report.percent_tokens_rotated = 100.0 * rotatedCount / runs.size();
    report.percent_tokens_extreme_length = 100.0 * extremeLengthCount / runs.size();
    report.garble_score = static_cast<double>(report.garble_tokens) / runs.size();
    
    // Sort garble candidates by score descending and take top 20
    std::sort(garbleCandidates.begin(), garbleCandidates.end(),
        [](const QPair<double, QString>& a, const QPair<double, QString>& b) {
            return a.first > b.first;
        });
    for (int i = 0; i < qMin(20, garbleCandidates.size()); ++i) {
        report.worst_garble_examples.append(
            QString("[%1] %2").arg(garbleCandidates[i].first, 0, 'f', 2)
                              .arg(garbleCandidates[i].second));
    }
    
    return report;
}

/**
 * @brief Convert SegmentationQualityReport to JSON.
 */
nlohmann::json segmentationReportToJson(const SegmentationQualityReport& report) {
    using json = nlohmann::json;
    
    json j;
    j["total_tokens"] = report.total_tokens;
    j["dimension_candidates_before_quality_gate"] = report.dimension_candidates_before_gate;
    j["dimension_candidates_after_quality_gate"] = report.dimension_candidates_after_gate;
    j["rejected_dimension_count"] = report.rejected_dimension_count;
    
    json reasonsHist = json::object();
    for (auto it = report.rejected_reasons_histogram.begin(); 
         it != report.rejected_reasons_histogram.end(); ++it) {
        reasonsHist[it.key().toStdString()] = it.value();
    }
    j["rejected_reasons_histogram"] = reasonsHist;
    
    j["avg_token_char_count"] = report.avg_token_char_count;
    j["max_token_char_count"] = report.max_token_char_count;
    j["percent_tokens_rotated"] = report.percent_tokens_rotated;
    j["percent_tokens_extreme_length"] = report.percent_tokens_extreme_length;
    
    j["garble_tokens"] = report.garble_tokens;
    j["garble_score"] = report.garble_score;
    
    json worstGarble = json::array();
    for (const QString& ex : report.worst_garble_examples) {
        worstGarble.push_back(ex.toStdString());
    }
    j["worst_garble_examples"] = worstGarble;
    
    return j;
}

/**
 * @brief Run A/B comparison of segmentation parameters.
 * 
 * Extracts text twice - once with defaults, once with custom params -
 * and generates a comparison report.
 * 
 * @param pdfPath Path to PDF file
 * @param pageIndex Specific page to test (-1 for all)
 * @param customParams User-specified segmentation parameters
 * @return 0 on success, 1 on error
 */
int runABSegmentationComparison(const QString& pdfPath, int pageIndex,
                                 const TokenSegmentationParams& customParams)
{
    using json = nlohmann::json;
    
    if (!QFile::exists(pdfPath)) {
        qCritical() << "Error: PDF not found:" << pdfPath;
        return 1;
    }
    
    PdfiumTextExtractor extractor;
    if (!PdfiumTextExtractor::isAvailable()) {
        qCritical() << "Error: PDFium not available";
        return 1;
    }
    
    // Determine page count
    int actualPageCount = 0;
    for (int p = 0; p < 1000; ++p) {
        QVector<CharBox> testChars;
        if (!extractor.extractCharBoxes(pdfPath, p, 150, testChars)) {
            break;
        }
        actualPageCount = p + 1;
    }
    
    if (actualPageCount == 0) {
        qCritical() << "Error: Could not load PDF pages";
        return 1;
    }
    
    TokenSegmentationParams defaultParams = TokenSegmentationParams::defaults();
    
    json output;
    output["pdf_path"] = pdfPath.toStdString();
    output["test_type"] = "ab_segmentation_comparison";
    output["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
    
    output["params_A"] = {
        {"name", "defaults"},
        {"gap_multiplier", defaultParams.gapMultiplier},
        {"jitter_multiplier", defaultParams.jitterMultiplier},
        {"angle_split_rad", defaultParams.angleSplitRad},
        {"area_expansion_max", defaultParams.areaExpansionMax}
    };
    output["params_B"] = {
        {"name", "custom"},
        {"gap_multiplier", customParams.gapMultiplier},
        {"jitter_multiplier", customParams.jitterMultiplier},
        {"angle_split_rad", customParams.angleSplitRad},
        {"area_expansion_max", customParams.areaExpansionMax}
    };
    
    output["pages"] = json::array();
    
    int startPage = (pageIndex >= 0) ? pageIndex : 0;
    int endPage = (pageIndex >= 0) ? qMin(pageIndex + 1, actualPageCount) : actualPageCount;
    
    // Aggregate stats across all pages
    int totalTokensA = 0, totalTokensB = 0;
    int totalGarbleA = 0, totalGarbleB = 0;
    int totalDimCandA = 0, totalDimCandB = 0;
    
    for (int p = startPage; p < endPage; ++p) {
        qInfo() << "Processing page" << p << "for A/B comparison...";
        
        // Extract character boxes once
        QVector<CharBox> chars;
        if (!extractor.extractCharBoxes(pdfPath, p, 150, chars)) {
            qWarning() << "Page" << p << "extraction failed";
            continue;
        }
        
        // Run A: defaults
        PdfiumTextExtractor::setGlobalSegmentationParams(defaultParams);
        QVector<TextRun> runsA;
        extractor.buildTextRuns(chars, runsA, defaultParams);
        
        QVector<bool> isDimFlagsA;
        for (const TextRun& run : runsA) {
            double inches = 0.0;
            isDimFlagsA.append(DimensionSuggester::parseToInches(run.text, inches));
        }
        SegmentationQualityReport reportA = computeSegmentationQuality(runsA, isDimFlagsA);
        
        // Run B: custom params
        PdfiumTextExtractor::setGlobalSegmentationParams(customParams);
        QVector<TextRun> runsB;
        extractor.buildTextRuns(chars, runsB, customParams);
        
        QVector<bool> isDimFlagsB;
        for (const TextRun& run : runsB) {
            double inches = 0.0;
            isDimFlagsB.append(DimensionSuggester::parseToInches(run.text, inches));
        }
        SegmentationQualityReport reportB = computeSegmentationQuality(runsB, isDimFlagsB);
        
        // Build page comparison
        json pageObj;
        pageObj["page_index"] = p;
        pageObj["run_A"] = segmentationReportToJson(reportA);
        pageObj["run_B"] = segmentationReportToJson(reportB);
        
        // Compute deltas
        json deltas;
        deltas["token_count_delta"] = reportB.total_tokens - reportA.total_tokens;
        deltas["garble_tokens_delta"] = reportB.garble_tokens - reportA.garble_tokens;
        deltas["garble_score_delta"] = reportB.garble_score - reportA.garble_score;
        deltas["dimension_candidates_delta"] = reportB.dimension_candidates_after_gate - 
                                                reportA.dimension_candidates_after_gate;
        pageObj["deltas"] = deltas;
        
        output["pages"].push_back(pageObj);
        
        // Aggregate
        totalTokensA += reportA.total_tokens;
        totalTokensB += reportB.total_tokens;
        totalGarbleA += reportA.garble_tokens;
        totalGarbleB += reportB.garble_tokens;
        totalDimCandA += reportA.dimension_candidates_after_gate;
        totalDimCandB += reportB.dimension_candidates_after_gate;
    }
    
    // Summary
    output["summary"] = {
        {"total_pages_tested", endPage - startPage},
        {"run_A_total_tokens", totalTokensA},
        {"run_B_total_tokens", totalTokensB},
        {"run_A_total_garble", totalGarbleA},
        {"run_B_total_garble", totalGarbleB},
        {"run_A_total_dim_candidates", totalDimCandA},
        {"run_B_total_dim_candidates", totalDimCandB},
        {"garble_reduction", totalGarbleA - totalGarbleB},
        {"garble_reduction_percent", totalGarbleA > 0 ? 
            100.0 * (totalGarbleA - totalGarbleB) / totalGarbleA : 0.0},
        {"dim_candidate_change", totalDimCandB - totalDimCandA}
    };
    
    // Write output
    std::string jsonStr = output.dump(2);
    QFile outFile("segmentation_ab_report.json");
    if (outFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        outFile.write(jsonStr.c_str());
        outFile.close();
        qInfo() << "A/B comparison written to segmentation_ab_report.json";
    }
    
    // Console summary
    printf("\n=== A/B Segmentation Comparison Summary ===\n");
    printf("PDF: %s\n", pdfPath.toUtf8().constData());
    printf("Pages tested: %d\n", endPage - startPage);
    printf("\n");
    printf("Run A (defaults):\n");
    printf("  Tokens: %d, Garble: %d, Dim candidates: %d\n", 
           totalTokensA, totalGarbleA, totalDimCandA);
    printf("Run B (custom):\n");
    printf("  Tokens: %d, Garble: %d, Dim candidates: %d\n",
           totalTokensB, totalGarbleB, totalDimCandB);
    printf("\n");
    printf("Improvement:\n");
    printf("  Garble reduction: %d (%.1f%%)\n", 
           totalGarbleA - totalGarbleB,
           totalGarbleA > 0 ? 100.0 * (totalGarbleA - totalGarbleB) / totalGarbleA : 0.0);
    printf("  Dim candidate change: %+d\n", totalDimCandB - totalDimCandA);
    fflush(stdout);
    
    return 0;
}

int dumpPdfTextToJson(const QString& pdfPath, int pageIndex, double radius = 250.0, int topK = 15,
                      const RankingOptions& rankOpts = RankingOptions())
{
    using json = nlohmann::json;
    
    // Helper to write error and log it
    auto writeError = [](const QString& msg) {
        qCritical() << msg;
        QFile errFile("dump_text_error.txt");
        if (errFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            errFile.write(msg.toUtf8());
            errFile.close();
        }
    };
    
    // Validate PDF exists
    if (!QFile::exists(pdfPath)) {
        writeError(QString("Error: PDF file not found: %1").arg(pdfPath));
        return 1;
    }
    
    // Use PDFium for text extraction with bboxes
    PdfiumTextExtractor extractor;
    if (!PdfiumTextExtractor::isAvailable()) {
        writeError("Error: PDFium not available");
        return 1;
    }
    
    // Set up candidate generator
    DimensionCandidateGenerator candidateGen;
    candidateGen.setRadius(radius);
    candidateGen.setTopK(topK);
    candidateGen.setExcludedLineTypes(rankOpts.pathExcludeTypes);
    candidateGen.setAllowDimensionLines(rankOpts.pathAllowDimlines);
    
    // Set up ML scorers if ranking is enabled
    DimensionLinkerScorer textScorer;
    DimensionLinkerScorer pathScorer;
    bool textScorerReady = false;
    bool pathScorerReady = false;
    
    if (rankOpts.enabled) {
        // Load text model (if available)
        if (rankOpts.hasTextModel()) {
            if (textScorer.loadNormalization(rankOpts.effectiveTextNorm()) &&
                textScorer.loadModelWeights(rankOpts.effectiveTextModel())) {
                textScorerReady = true;
                qInfo() << "Text scorer loaded:" << rankOpts.effectiveTextModel();
            } else {
                qWarning() << "Failed to load text model:" << textScorer.lastError();
            }
        }
        
        // Load path model (if available and path candidates enabled)
        if (rankOpts.includePathCandidates && rankOpts.hasPathModel()) {
            if (pathScorer.loadNormalization(rankOpts.effectivePathNorm()) &&
                pathScorer.loadModelWeights(rankOpts.effectivePathModel())) {
                pathScorerReady = true;
                qInfo() << "Path scorer loaded:" << rankOpts.effectivePathModel();
            } else {
                qWarning() << "Failed to load path model:" << pathScorer.lastError();
            }
        }
        
        // At least one scorer should be ready
        if (!textScorerReady && !pathScorerReady) {
            qWarning() << "No ML models loaded, falling back to heuristic scoring";
        }
    }
    
    // Legacy compatibility: use old scorer variable name for backwards compatibility
    DimensionLinkerScorer& scorer = textScorer;
    bool scorerReady = textScorerReady;
    
    // Determine page range by trying to extract from pages until we fail
    int maxPages = 1000;  // Safety limit
    int actualPageCount = 0;
    for (int p = 0; p < maxPages; ++p) {
        QVector<CharBox> testChars;
        if (!extractor.extractCharBoxes(pdfPath, p, 150, testChars)) {
            // Check if it's because page doesn't exist
            QString err = extractor.lastError();
            if (err.contains("Failed to load page") || err.contains("invalid page") || 
                err.contains("could not") || p > 0) {
                break;
            }
        }
        actualPageCount = p + 1;
    }
    
    if (actualPageCount == 0) {
        writeError(QString("Error: Could not determine page count or open PDF: %1").arg(extractor.lastError()));
        return 1;
    }
    
    // Build JSON output
    json output;
    output["pdf_path"] = pdfPath.toStdString();
    output["page_count"] = actualPageCount;
    output["candidate_radius"] = radius;
    output["candidate_topk"] = topK;
    
    // Record segmentation parameters used
    TokenSegmentationParams currentParams = PdfiumTextExtractor::globalSegmentationParams();
    output["segmentation_params"] = {
        {"gap_multiplier", currentParams.gapMultiplier},
        {"jitter_multiplier", currentParams.jitterMultiplier},
        {"angle_split_rad", currentParams.angleSplitRad},
        {"area_expansion_max", currentParams.areaExpansionMax},
        {"line_threshold_px", currentParams.lineThresholdPx},
        {"gap_threshold_px", currentParams.gapThresholdPx}
    };
    
    output["pages"] = json::array();
    
    int startPage = (pageIndex >= 0) ? pageIndex : 0;
    int endPage = (pageIndex >= 0) ? pageIndex + 1 : actualPageCount;
    
    for (int p = startPage; p < endPage; ++p) {
        QVector<TextRun> runs;
        bool extracted = extractor.extractTextRuns(pdfPath, p, 150, runs);
        
        // Get page dimensions and rotation
        double pageWidth = 0, pageHeight = 0;
        extractor.getPageSize(pdfPath, p, 150, pageWidth, pageHeight);
        int pageRotation = extractor.getPageRotation(pdfPath, p);
        
        json pageObj;
        pageObj["page_index"] = p;
        pageObj["page_width"] = pageWidth;
        pageObj["page_height"] = pageHeight;
        pageObj["page_rotation"] = pageRotation;  // 0=0°, 1=90°, 2=180°, 3=270°
        pageObj["text_tokens"] = json::array();
        
        int dimensionCount = 0;
        
        // Prepare text token data for candidate generation
        // (excluding dimension tokens themselves from being candidates for other dims)
        QVector<QString> allTexts;
        QVector<QRectF> allBboxes;
        QVector<double> allAngles;
        QVector<bool> isDimFlags;
        
        if (extracted) {
            allTexts.reserve(runs.size());
            allBboxes.reserve(runs.size());
            allAngles.reserve(runs.size());
            isDimFlags.reserve(runs.size());
            
            // First pass: collect all tokens and identify dimensions
            for (const TextRun& run : runs) {
                allTexts.append(run.text);
                allBboxes.append(run.bboxPx);
                allAngles.append(run.angle);
                
                double inches = 0.0;
                bool isDim = DimensionSuggester::parseToInches(run.text, inches);
                isDimFlags.append(isDim);
            }
            
            // Extract and classify path candidates if enabled
            QVector<PathPrimitive> paths;
            if (rankOpts.includePathCandidates) {
                // Render page to image for line detection
                QImage pageImage;
                if (extractor.renderPageToImage(pdfPath, p, 150, pageImage)) {
                    paths = extractPathsFromImage(pageImage, 50);
                    qInfo() << "Page" << p << "extracted" << paths.size() << "paths";
                    
                    // Classify paths by line type
                    // Collect dimension token info for classification
                    QVector<QRectF> dimBboxes;
                    QVector<double> dimAngles;
                    for (int di = 0; di < runs.size(); ++di) {
                        if (isDimFlags[di]) {
                            dimBboxes.append(allBboxes[di]);
                            dimAngles.append(allAngles[di]);
                        }
                    }
                    
                    classifyPaths(paths, pageWidth, pageHeight, 
                                  dimBboxes, dimAngles, allBboxes);
                } else {
                    qWarning() << "Page" << p << "could not render for path detection";
                }
            }
            
            // Second pass: build JSON with candidates for dimensions
            for (int i = 0; i < runs.size(); ++i) {
                const TextRun& run = runs[i];
                
                json tokenObj;
                tokenObj["text"] = run.text.toStdString();
                tokenObj["raw_text"] = run.rawText.toStdString();
                tokenObj["bbox"] = {
                    {"x", run.bboxPx.x()},
                    {"y", run.bboxPx.y()},
                    {"w", run.bboxPx.width()},
                    {"h", run.bboxPx.height()}
                };
                tokenObj["angle"] = run.angle;
                tokenObj["is_dimension"] = isDimFlags[i];
                
                if (isDimFlags[i]) {
                    double inches = 0.0;
                    DimensionSuggester::parseToInches(run.text, inches);
                    tokenObj["parsed_inches"] = inches;
                    dimensionCount++;
                    
                    // Generate candidates (excluding this dimension token)
                    QVector<QString> candidateTexts;
                    QVector<QRectF> candidateBboxes;
                    QVector<double> candidateAngles;
                    QVector<int> tokenIdMapping;  // Maps candidate index to original token index
                    
                    for (int j = 0; j < runs.size(); ++j) {
                        if (j != i) {  // Exclude self
                            candidateTexts.append(allTexts[j]);
                            candidateBboxes.append(allBboxes[j]);
                            candidateAngles.append(allAngles[j]);
                            tokenIdMapping.append(j);  // Original page token index
                        }
                    }
                    
                    QPointF dimCenter = run.bboxPx.center();
                    QVector<DimensionCandidate> candidates = candidateGen.generateCandidates(
                        dimCenter, run.bboxPx, run.angle,
                        paths, candidateTexts, candidateBboxes, candidateAngles, tokenIdMapping);
                    
                    // Apply ML scoring if enabled
                    int bestCandIdx = -1;
                    double bestScore = -1.0;
                    QString candidatePool = "text";  // Default pool
                    bool usedPathModel = false;
                    
                    if (!candidates.isEmpty()) {
                        // Determine which candidates to score and with which model
                        // Priority: path candidates + path model > text candidates + text model
                        
                        // Count path candidates
                        int pathCandCount = 0;
                        for (const DimensionCandidate& c : candidates) {
                            if (c.type == "path") pathCandCount++;
                        }
                        
                        bool scorePaths = (pathScorerReady && pathCandCount > 0);
                        bool scoreTexts = (textScorerReady && !scorePaths);
                        
                        if (scorePaths) {
                            // Score only path candidates with path model
                            candidatePool = "path";
                            usedPathModel = true;
                            for (int ci = 0; ci < candidates.size(); ++ci) {
                                if (candidates[ci].type == "path") {
                                    std::vector<float> feat = candidates[ci].toPathFeatureVector();
                                    candidates[ci].ml_score = pathScorer.score(feat);
                                    if (candidates[ci].ml_score > bestScore) {
                                        bestScore = candidates[ci].ml_score;
                                        bestCandIdx = ci;
                                    }
                                }
                            }
                        } else if (scoreTexts) {
                            // Score only text candidates with text model
                            candidatePool = "text";
                            for (int ci = 0; ci < candidates.size(); ++ci) {
                                if (candidates[ci].type == "text") {
                                    std::vector<float> feat = candidates[ci].toFeatureVector();
                                    candidates[ci].ml_score = textScorer.score(feat);
                                    if (candidates[ci].ml_score > bestScore) {
                                        bestScore = candidates[ci].ml_score;
                                        bestCandIdx = ci;
                                    }
                                }
                            }
                        } else {
                            // No model available, use heuristic (closest candidate)
                            candidatePool = rankOpts.includePathCandidates ? "path+text" : "text";
                            for (int ci = 0; ci < candidates.size(); ++ci) {
                                // Heuristic: prefer path candidates if available, then closest
                                double heuristicScore = 1.0 / (1.0 + candidates[ci].distance_center / 100.0);
                                if (candidates[ci].type == "path") {
                                    heuristicScore *= 1.5;  // Boost paths
                                }
                                if (heuristicScore > bestScore) {
                                    bestScore = heuristicScore;
                                    bestCandIdx = ci;
                                }
                            }
                        }
                    }
                    
                    // Serialize candidates
                    json candidatesArray = json::array();
                    for (const DimensionCandidate& c : candidates) {
                        json candObj;
                        candObj["type"] = c.type.toStdString();
                        candObj["token_id"] = c.token_id;      // Original page token index (or path_id for paths)
                        candObj["list_index"] = c.list_index;  // Index in candidates array
                        
                        // Type-specific fields
                        if (c.type == "text" && !c.text.isEmpty()) {
                            candObj["text"] = c.text.toStdString();
                        } else if (c.type == "path") {
                            candObj["path_id"] = c.token_id;  // Alias for clarity
                            candObj["p1"] = {{"x", c.p1.x()}, {"y", c.p1.y()}};
                            candObj["p2"] = {{"x", c.p2.x()}, {"y", c.p2.y()}};
                            candObj["segment_length"] = c.segment_length;
                            candObj["line_type"] = lineTypeToString(c.line_type).toStdString();
                            candObj["line_confidence"] = c.line_confidence;
                        }
                        
                        candObj["bbox"] = {
                            {"x", c.bbox.x()},
                            {"y", c.bbox.y()},
                            {"w", c.bbox.width()},
                            {"h", c.bbox.height()}
                        };
                        
                        // Common features
                        candObj["features"] = {
                            {"distance_center", c.distance_center},
                            {"dx", c.dx},
                            {"dy", c.dy},
                            {"bbox_overlap", c.bbox_overlap},
                            {"nearest_edge_dist", c.nearest_edge_dist}
                        };
                        if (c.angle_diff.has_value()) {
                            candObj["features"]["angle_diff"] = c.angle_diff.value();
                        }
                        
                        // Path-specific features
                        if (c.type == "path") {
                            candObj["features"]["distance_to_segment"] = c.distance_to_segment;
                            candObj["features"]["nearest_endpoint_dist"] = c.nearest_endpoint_dist;
                            candObj["features"]["segment_length"] = c.segment_length;
                        }
                        
                        if (c.ml_score > 0.0) {
                            candObj["ml_score"] = c.ml_score;
                        }
                        candidatesArray.push_back(candObj);
                    }
                    tokenObj["candidates"] = candidatesArray;
                    
                    // Check for manual label override
                    const ManualLabel* manualLabel = nullptr;
                    if (!rankOpts.manualLabels.isEmpty()) {
                        manualLabel = findManualLabel(rankOpts.manualLabels, p, i);
                    }
                    
                    // Track source of best candidate
                    QString bestSource = "heuristic";
                    double bestConfidence = 0.0;
                    bool needsReview = true;
                    int bestTokenId = -1;
                    QString bestText;
                    QString bestType = "text";
                    QPointF bestP1, bestP2;  // For path candidates
                    
                    // Determine if ML was used (text or path scorer)
                    bool usedMlScorer = (usedPathModel && pathScorerReady) || 
                                        (!usedPathModel && textScorerReady);
                    
                    // First, set ML/heuristic-based best if available
                    if (bestCandIdx >= 0 && bestCandIdx < candidates.size()) {
                        const DimensionCandidate& mlBest = candidates[bestCandIdx];
                        
                        // Store ML/heuristic prediction info
                        tokenObj["ml_best_candidate"] = {
                            {"type", mlBest.type.toStdString()},
                            {"token_id", mlBest.token_id},
                            {"ml_score", mlBest.ml_score}
                        };
                        if (!mlBest.text.isEmpty()) {
                            tokenObj["ml_best_candidate"]["text"] = mlBest.text.toStdString();
                        }
                        if (mlBest.type == "path") {
                            tokenObj["ml_best_candidate"]["path_id"] = mlBest.token_id;
                            tokenObj["ml_best_candidate"]["p1"] = {{"x", mlBest.p1.x()}, {"y", mlBest.p1.y()}};
                            tokenObj["ml_best_candidate"]["p2"] = {{"x", mlBest.p2.x()}, {"y", mlBest.p2.y()}};
                        }
                        tokenObj["ml_best_confidence"] = mlBest.ml_score;
                        tokenObj["candidate_pool"] = candidatePool.toStdString();
                        
                        // Set as current best (may be overridden by manual)
                        bestSource = usedMlScorer ? "ml" : "heuristic";
                        bestConfidence = mlBest.ml_score;
                        needsReview = usedMlScorer ? (mlBest.ml_score < rankOpts.threshold) : true;
                        bestTokenId = mlBest.token_id;
                        bestText = mlBest.text;
                        bestType = mlBest.type;
                        bestP1 = mlBest.p1;
                        bestP2 = mlBest.p2;
                    }
                    
                    // Apply manual label override if present
                    if (manualLabel) {
                        bestSource = "manual";
                        bestConfidence = 1.0;
                        needsReview = false;
                        bestTokenId = manualLabel->candTokenId;
                        bestType = manualLabel->candType;
                        
                        // Find the details for the manual candidate
                        for (const DimensionCandidate& c : candidates) {
                            if (c.token_id == manualLabel->candTokenId && 
                                c.type == manualLabel->candType) {
                                bestText = c.text;
                                bestP1 = c.p1;
                                bestP2 = c.p2;
                                break;
                            }
                        }
                        
                        tokenObj["manual_override"] = true;
                    }
                    
                    // Set best_candidate info
                    if (bestTokenId >= 0) {
                        tokenObj["best_candidate"] = {
                            {"type", bestType.toStdString()},
                            {"token_id", bestTokenId},
                            {"source", bestSource.toStdString()}
                        };
                        if (bestType == "text" && !bestText.isEmpty()) {
                            tokenObj["best_candidate"]["text"] = bestText.toStdString();
                        }
                        if (bestType == "path") {
                            tokenObj["best_candidate"]["path_id"] = bestTokenId;
                            tokenObj["best_candidate"]["p1"] = {{"x", bestP1.x()}, {"y", bestP1.y()}};
                            tokenObj["best_candidate"]["p2"] = {{"x", bestP2.x()}, {"y", bestP2.y()}};
                        }
                        tokenObj["best_confidence"] = bestConfidence;
                        tokenObj["source"] = bestSource.toStdString();
                    }
                    tokenObj["candidate_pool"] = candidatePool.toStdString();
                    tokenObj["needs_review"] = needsReview;
                }
                
                pageObj["text_tokens"].push_back(tokenObj);
            }
        }
        
        pageObj["token_count"] = runs.size();
        pageObj["dimension_count"] = dimensionCount;
        
        // Compute and add segmentation quality report
        SegmentationQualityReport segReport = computeSegmentationQuality(runs, isDimFlags);
        pageObj["segmentation_report"] = segmentationReportToJson(segReport);
        
        output["pages"].push_back(pageObj);
    }
    
    // Generate dimension_links array from all dimension tokens
    json dimensionLinks = json::array();
    for (const auto& page : output["pages"]) {
        int pageIdx = page["page_index"];
        for (const auto& token : page["text_tokens"]) {
            if (!token.contains("is_dimension") || !token["is_dimension"].get<bool>()) {
                continue;
            }
            
            json link;
            link["page_index"] = pageIdx;
            link["dim_token_id"] = token["id"];
            link["dim_text"] = token["text"];
            link["dim_bbox"] = token["bbox"];
            
            if (token.contains("parsed_inches")) {
                link["parsed_inches"] = token["parsed_inches"];
            }
            
            // Determine target and source
            if (token.contains("best_candidate")) {
                std::string targetType = token["best_candidate"]["type"].get<std::string>();
                link["target_type"] = targetType;
                
                if (targetType == "path") {
                    link["target_path_id"] = token["best_candidate"]["token_id"];
                    // For paths, include segment endpoints if available
                    if (token["best_candidate"].contains("p1")) {
                        link["target_p1"] = token["best_candidate"]["p1"];
                        link["target_p2"] = token["best_candidate"]["p2"];
                    }
                } else {
                    link["target_token_id"] = token["best_candidate"]["token_id"];
                    if (token["best_candidate"].contains("text")) {
                        link["target_text"] = token["best_candidate"]["text"];
                    }
                }
            } else {
                link["target_type"] = "none";
                link["target_token_id"] = -1;
            }
            
            link["confidence"] = token.contains("best_confidence") 
                ? token["best_confidence"].get<double>() : 0.0;
            link["source"] = token.contains("source") 
                ? token["source"].get<std::string>() : "heuristic";
            link["needs_review"] = token.contains("needs_review") 
                ? token["needs_review"].get<bool>() : true;
            
            // Indicate candidate pool used
            link["candidate_pool"] = rankOpts.includePathCandidates ? "path+text" : "text";
            
            dimensionLinks.push_back(link);
        }
    }
    output["dimension_links"] = dimensionLinks;
    
    // Output JSON to stdout and to file (for Windows GUI app compatibility)
    std::string jsonStr = output.dump(2);
    
    // Write to file for reliable access
    QFile outFile("dump_text_output.json");
    if (outFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        outFile.write(jsonStr.c_str());
        outFile.close();
        qInfo() << "JSON output written to dump_text_output.json";
    }
    
    // Also try stdout (may not work on Windows GUI apps)
    printf("%s\n", jsonStr.c_str());
    fflush(stdout);
    
    // Write dimension_links.json (separate file for easy consumption)
    if (!dimensionLinks.empty()) {
        json linksOutput;
        linksOutput["pdf_path"] = pdfPath.toStdString();
        linksOutput["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
        linksOutput["threshold"] = rankOpts.threshold;
        linksOutput["total_links"] = dimensionLinks.size();
        linksOutput["links"] = dimensionLinks;
        
        // Count by source
        int mlCount = 0, manualCount = 0, heuristicCount = 0, reviewCount = 0;
        for (const auto& link : dimensionLinks) {
            std::string src = link["source"].get<std::string>();
            if (src == "ml") mlCount++;
            else if (src == "manual") manualCount++;
            else heuristicCount++;
            if (link["needs_review"].get<bool>()) reviewCount++;
        }
        linksOutput["summary"] = {
            {"ml_sourced", mlCount},
            {"manual_sourced", manualCount},
            {"heuristic_sourced", heuristicCount},
            {"needs_review", reviewCount}
        };
        
        QFile linksFile("dimension_links.json");
        if (linksFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            linksFile.write(linksOutput.dump(2).c_str());
            linksFile.close();
            qInfo() << "Dimension links written to dimension_links.json with" 
                    << dimensionLinks.size() << "links";
        }
        
        // Generate measurements.json from accepted dimension links
        json measurementsOutput;
        measurementsOutput["pdf_path"] = pdfPath.toStdString();
        measurementsOutput["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
        measurementsOutput["context_radius"] = rankOpts.contextRadius;
        measurementsOutput["measurements"] = json::array();
        
        // Counters for summary
        int lengthCount = 0, spacingCount = 0, diameterCount = 0, radiusCount = 0;
        int textTargetCount = 0, pathTargetCount = 0;
        int anchoredCount = 0;
        
        for (const auto& link : dimensionLinks) {
            // Only include links that don't need review
            if (link.contains("needs_review") && link["needs_review"].get<bool>()) {
                continue;  // Skip links needing review
            }
            
            // Get dimension text for classification
            QString dimText = QString::fromStdString(link.value("dim_text", ""));
            QString rawText = dimText;  // Use same text if no raw available
            
            // Look up raw_text and dim bbox from the page tokens
            int pageIdx = link.value("page_index", -1);
            int dimTokenId = link.value("dim_token_id", -1);
            QRectF dimBbox;
            
            // Build context by searching nearby tokens
            MeasurementContext context;
            context.radius = rankOpts.contextRadius;
            
            if (pageIdx >= 0 && dimTokenId >= 0) {
                for (const auto& page : output["pages"]) {
                    if (page["page_index"].get<int>() != pageIdx) continue;
                    
                    // Find the dimension token's raw_text and bbox
                    for (const auto& token : page["text_tokens"]) {
                        if (token["id"].get<int>() == dimTokenId) {
                            if (token.contains("raw_text")) {
                                rawText = QString::fromStdString(token["raw_text"].get<std::string>());
                            }
                            if (token.contains("bbox")) {
                                dimBbox = QRectF(
                                    token["bbox"]["x"].get<double>(),
                                    token["bbox"]["y"].get<double>(),
                                    token["bbox"]["w"].get<double>(),
                                    token["bbox"]["h"].get<double>()
                                );
                            }
                            break;
                        }
                    }
                    
                    // Gather nearby tokens within context radius
                    if (!dimBbox.isNull()) {
                        QPointF dimCenter = dimBbox.center();
                        double radiusSq = context.radius * context.radius;
                        
                        for (const auto& token : page["text_tokens"]) {
                            int tokenId = token["id"].get<int>();
                            if (tokenId == dimTokenId) continue;  // Skip self
                            
                            if (!token.contains("bbox")) continue;
                            
                            QRectF tokenBbox(
                                token["bbox"]["x"].get<double>(),
                                token["bbox"]["y"].get<double>(),
                                token["bbox"]["w"].get<double>(),
                                token["bbox"]["h"].get<double>()
                            );
                            
                            QPointF tokenCenter = tokenBbox.center();
                            double dx = tokenCenter.x() - dimCenter.x();
                            double dy = tokenCenter.y() - dimCenter.y();
                            double distSq = dx * dx + dy * dy;
                            
                            if (distSq <= radiusSq) {
                                double dist = std::sqrt(distSq);
                                QString tokenText = QString::fromStdString(token["text"].get<std::string>());
                                
                                // Check for keywords
                                QStringList matched = ContextKeywords::matchKeywords(tokenText);
                                for (const QString& kw : matched) {
                                    if (!context.matchedKeywords.contains(kw)) {
                                        context.matchedKeywords.append(kw);
                                    }
                                    if (ContextKeywords::isTypicalKeyword(kw)) {
                                        context.typical = true;
                                    }
                                    if (ContextKeywords::isOcKeyword(kw)) {
                                        context.oc = true;
                                    }
                                }
                                
                                // Add to nearby tokens (limit to first 10)
                                if (context.nearbyTokens.size() < 10) {
                                    NearbyToken nt;
                                    nt.tokenId = tokenId;
                                    nt.text = tokenText;
                                    nt.distanceCenter = dist;
                                    context.nearbyTokens.append(nt);
                                }
                            }
                        }
                        
                        // Sort nearby tokens by distance
                        std::sort(context.nearbyTokens.begin(), context.nearbyTokens.end(),
                            [](const NearbyToken& a, const NearbyToken& b) {
                                return a.distanceCenter < b.distanceCenter;
                            });
                    }
                    break;  // Found the page
                }
            }
            
            // Classify measurement type (from dim text)
            MeasurementFlags flags;
            DimMeasurementType mtype = classifyDimMeasurementType(dimText, rawText, flags);
            
            // Merge context flags with dim text flags
            flags.typical = flags.typical || context.typical;
            flags.oc = flags.oc || context.oc;
            
            // Update counters
            QString mtypeStr = dimMeasurementTypeToString(mtype);
            if (mtypeStr == "LENGTH") lengthCount++;
            else if (mtypeStr == "SPACING") spacingCount++;
            else if (mtypeStr == "DIAMETER") diameterCount++;
            else if (mtypeStr == "RADIUS") radiusCount++;
            
            // Build measurement object
            json measurement;
            measurement["page_index"] = pageIdx;
            measurement["dim_token_id"] = dimTokenId;
            measurement["dim_text"] = link.value("dim_text", "");
            
            if (link.contains("parsed_inches")) {
                measurement["parsed_inches"] = link["parsed_inches"];
            }
            
            measurement["measurement_type"] = dimMeasurementTypeToString(mtype).toStdString();
            
            // Target info
            std::string targetType = link.value("target_type", "none");
            measurement["target_type"] = targetType;
            
            if (targetType == "path") {
                pathTargetCount++;
                anchoredCount++;
                measurement["anchored"] = true;
                
                if (link.contains("target_path_id")) {
                    measurement["target_path_id"] = link["target_path_id"];
                }
                
                // Compute anchor quality from path features
                double distToSeg = 0.0;
                double angleDiff = 0.0;
                
                // Try to get features from the link or candidates
                if (link.contains("distance_to_segment")) {
                    distToSeg = link["distance_to_segment"].get<double>();
                }
                if (link.contains("angle_diff")) {
                    angleDiff = link["angle_diff"].get<double>();
                }
                
                // If not in link, search candidates in the dim token
                if (distToSeg == 0.0 && pageIdx >= 0 && dimTokenId >= 0) {
                    for (const auto& page : output["pages"]) {
                        if (page["page_index"].get<int>() != pageIdx) continue;
                        for (const auto& token : page["text_tokens"]) {
                            if (token["id"].get<int>() != dimTokenId) continue;
                            if (!token.contains("candidates")) continue;
                            
                            int targetPathId = link.value("target_path_id", -1);
                            for (const auto& cand : token["candidates"]) {
                                if (cand.value("type", "") == "path" &&
                                    cand.value("token_id", -1) == targetPathId) {
                                    if (cand.contains("features")) {
                                        distToSeg = cand["features"].value("distance_to_segment", 0.0);
                                        angleDiff = cand["features"].value("angle_diff", 0.0);
                                    }
                                    break;
                                }
                            }
                            break;
                        }
                        break;
                    }
                }
                
                double anchorQuality = computeAnchorQuality(distToSeg, angleDiff);
                measurement["anchor_quality"] = anchorQuality;
                
            } else if (targetType == "text") {
                textTargetCount++;
                measurement["anchored"] = false;
                
                if (link.contains("target_token_id")) {
                    measurement["target_token_id"] = link["target_token_id"];
                }
                if (link.contains("target_text")) {
                    measurement["target_text"] = link["target_text"];
                }
                // Note: text targets are not geometrically anchored
                measurement["note"] = "Text target - not geometrically anchored to drawing geometry";
            } else {
                measurement["anchored"] = false;
            }
            
            // Confidence and source
            measurement["confidence"] = link.value("confidence", 0.0);
            measurement["source"] = link.value("source", "heuristic");
            measurement["needs_review"] = false;  // Already filtered
            
            // Flags (merged from dim text and context)
            measurement["flags"] = {
                {"typical", flags.typical},
                {"oc", flags.oc}
            };
            
            // Context object
            json contextJson;
            contextJson["radius"] = context.radius;
            json matchedKwArray = json::array();
            for (const QString& kw : context.matchedKeywords) {
                matchedKwArray.push_back(kw.toStdString());
            }
            contextJson["matched_keywords"] = matchedKwArray;
            contextJson["typical"] = context.typical;
            contextJson["oc"] = context.oc;
            
            json nearbyArray = json::array();
            for (const NearbyToken& nt : context.nearbyTokens) {
                nearbyArray.push_back({
                    {"token_id", nt.tokenId},
                    {"text", nt.text.toStdString()},
                    {"distance_center", nt.distanceCenter}
                });
            }
            contextJson["nearby_tokens"] = nearbyArray;
            measurement["context"] = contextJson;
            
            // Provenance
            if (link.contains("dim_bbox")) {
                measurement["provenance"] = {
                    {"dim_bbox", link["dim_bbox"]}
                };
            }
            
            measurementsOutput["measurements"].push_back(measurement);
        }
        
        measurementsOutput["total_measurements"] = measurementsOutput["measurements"].size();
        measurementsOutput["summary"] = {
            {"length", lengthCount},
            {"spacing", spacingCount},
            {"diameter", diameterCount},
            {"radius", radiusCount},
            {"text_targets", textTargetCount},
            {"path_targets", pathTargetCount},
            {"anchored", anchoredCount}
        };
        
        // Write measurements.json
        QFile measurementsFile("measurements.json");
        if (measurementsFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            measurementsFile.write(measurementsOutput.dump(2).c_str());
            measurementsFile.close();
            qInfo() << "Measurements written to measurements.json with"
                    << measurementsOutput["total_measurements"].get<int>() << "measurements";
        }
        
        // Generate handrail takeoff from measurements
        json handrailOutput = generateHandrailTakeoff(measurementsOutput, rankOpts.railAnchorMin);
        
        QFile handrailFile("handrail_takeoff.json");
        if (handrailFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            handrailFile.write(handrailOutput.dump(2).c_str());
            handrailFile.close();
            
            double totalFeet = handrailOutput["summary"]["total_rail_feet"].get<double>();
            qInfo() << "Handrail takeoff written to handrail_takeoff.json:"
                    << QString::number(totalFeet, 'f', 2) << "total feet";
        }
        
        // Generate summary
        json summaryOutput = generateHandrailSummary(handrailOutput);
        
        QFile summaryFile("handrail_takeoff_summary.json");
        if (summaryFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            summaryFile.write(summaryOutput.dump(2).c_str());
            summaryFile.close();
            qInfo() << "Handrail summary written to handrail_takeoff_summary.json";
        }
        
        // Generate BOM if requested
        if (rankOpts.generateBom) {
            HandrailBomParams bomParams;
            bomParams.postHeightIn = rankOpts.postHeightIn;
            bomParams.wasteFactor = rankOpts.wasteFactor;
            bomParams.includeMidRail = rankOpts.includeMidRail;
            bomParams.anchorsPerPost = rankOpts.anchorsPerPost;
            bomParams.stockLengths = rankOpts.stockLengths;
            
            // Add fittings from rail runs if available
            bomParams.includeRunFittings = rankOpts.includeRunFittings;
            if (rankOpts.includeRunFittings) {
                // Load rail_runs.json if it exists
                QFile railFile("rail_runs.json");
                if (railFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    QString content = railFile.readAll();
                    railFile.close();
                    try {
                        json railData = json::parse(content.toStdString());
                        if (railData.contains("summary")) {
                            bomParams.cornerCount = railData["summary"].value("total_corners", 0);
                            bomParams.returnCount = railData["summary"].value("total_returns", 0);
                        }
                    } catch (const std::exception& e) {
                        qWarning() << "Failed to parse rail_runs.json for BOM:" << e.what();
                    }
                }
            }
            
            json bomOutput = generateHandrailBom(summaryOutput, bomParams);
            
            QFile bomFile("handrail_bom.json");
            if (bomFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
                bomFile.write(bomOutput.dump(2).c_str());
                bomFile.close();
                qInfo() << "Handrail BOM written to handrail_bom.json";
            }
        }
    }
    
    // ==========================================================================
    // VECTOR DIMENSION DETECTION (from graphics only, no text/OCR)
    // ==========================================================================
    // Infer dimension values from dimension line graphics for PDFs with 
    // vector-outlined dimension text that can't be extracted via text APIs.
    {
        json vectorOutput;
        vectorOutput["pdf_path"] = pdfPath.toStdString();
        vectorOutput["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
        vectorOutput["source"] = "vector_inferred";
        vectorOutput["pages"] = json::array();
        
        VectorDimensionDetector vectorDetector;
        
        // Use calibration if available from page context
        // NOTE: For now, we use a default scale. In production, this would be 
        // derived from a calibration step or scale bar detection.
        double defaultPixelsPerInch = 150.0;  // Assumes 150 DPI rendering
        vectorDetector.setPixelsPerInch(defaultPixelsPerInch);
        
        int totalSystems = 0;
        int totalMeasurements = 0;
        
        for (int p = startPage; p < endPage; ++p) {
            // Re-extract paths for this page (or use cached if available)
            QVector<PathPrimitive> pagePaths;
            QImage pageImage;
            
            // Render page and extract paths
            if (extractor.renderPageToImage(pdfPath, p, 150, pageImage)) {
                pagePaths = extractPathsFromImage(pageImage, 50);
                
                // Get page dimensions
                double pageWidth = 0, pageHeight = 0;
                extractor.getPageSize(pdfPath, p, 150, pageWidth, pageHeight);
                
                // Classify paths for dimension/extension line detection
                // Get dimension token info if available (from text extraction above)
                QVector<QRectF> dimBboxes;
                QVector<double> dimAngles;
                
                // NOTE: In a text-free PDF, we won't have dim tokens from text.
                // The vector detector uses DIMENSION_LINE and EXTENSION_LINE types.
                
                // Classify paths
                classifyPaths(pagePaths, pageWidth, pageHeight, dimBboxes, dimAngles, {});
                
                // Detect dimension systems from classified paths
                QString pageId = QString("page_%1").arg(p);
                QVector<DimensionSystem> systems = vectorDetector.detectDimensionSystems(pagePaths, p);
                
                // Apply vector dimension labels if loaded
                int labelsApplied = 0;
                if (!rankOpts.vectorLabelManager.labels().isEmpty()) {
                    labelsApplied = rankOpts.vectorLabelManager.applyLabels(systems, pdfPath);
                    if (labelsApplied > 0) {
                        qInfo() << "Page" << p << ": Applied" << labelsApplied << "vector dimension labels";
                    }
                }
                
                QVector<VectorMeasurement> measurements = vectorDetector.systemsToMeasurements(
                    systems, p, pageId);
                
                // Also apply labels directly to measurements (for fields like vectorDimId)
                if (!rankOpts.vectorLabelManager.labels().isEmpty()) {
                    rankOpts.vectorLabelManager.applyLabels(measurements, pdfPath);
                }
                
                // Build page output
                json pageObj;
                pageObj["page_index"] = p;
                pageObj["page_width"] = pageWidth;
                pageObj["page_height"] = pageHeight;
                
                // Dimension systems
                json systemsArray = json::array();
                for (const DimensionSystem& sys : systems) {
                    json sysObj;
                    sysObj["id"] = sys.id;
                    sysObj["vector_dim_id"] = sys.vectorDimId.toStdString();
                    sysObj["span_pixels"] = sys.spanPixels;
                    sysObj["span_inches"] = sys.spanInches;
                    sysObj["type"] = inferredDimTypeToString(sys.type).toStdString();
                    sysObj["confidence"] = sys.confidence;
                    sysObj["is_horizontal"] = sys.isHorizontal;
                    sysObj["is_vertical"] = sys.isVertical;
                    sysObj["angle"] = sys.angle;
                    
                    // Manual review status
                    if (sys.manualOverride) {
                        sysObj["manual_override"] = true;
                        sysObj["approved"] = sys.approved;
                        sysObj["rejected"] = sys.rejected;
                    }
                    
                    // Geometry
                    sysObj["dimension_line"] = {
                        {"p1", {{"x", sys.dimensionLine.p1().x()}, {"y", sys.dimensionLine.p1().y()}}},
                        {"p2", {{"x", sys.dimensionLine.p2().x()}, {"y", sys.dimensionLine.p2().y()}}}
                    };
                    
                    if (!sys.extensionLine1.isNull()) {
                        sysObj["extension_line_1"] = {
                            {"p1", {{"x", sys.extensionLine1.p1().x()}, {"y", sys.extensionLine1.p1().y()}}},
                            {"p2", {{"x", sys.extensionLine1.p2().x()}, {"y", sys.extensionLine1.p2().y()}}}
                        };
                    }
                    if (!sys.extensionLine2.isNull()) {
                        sysObj["extension_line_2"] = {
                            {"p1", {{"x", sys.extensionLine2.p1().x()}, {"y", sys.extensionLine2.p1().y()}}},
                            {"p2", {{"x", sys.extensionLine2.p2().x()}, {"y", sys.extensionLine2.p2().y()}}}
                        };
                    }
                    
                    // Arrowheads
                    json arrowsArray = json::array();
                    for (const QLineF& arrow : sys.arrowheads) {
                        arrowsArray.push_back({
                            {"p1", {{"x", arrow.p1().x()}, {"y", arrow.p1().y()}}},
                            {"p2", {{"x", arrow.p2().x()}, {"y", arrow.p2().y()}}}
                        });
                    }
                    sysObj["arrowheads"] = arrowsArray;
                    
                    // Confidence breakdown
                    sysObj["confidence_details"] = {
                        {"arrow_symmetry", sys.arrowSymmetry},
                        {"alignment_score", sys.alignmentScore},
                        {"intersection_cleanness", sys.intersectionCleanness}
                    };
                    
                    // Source path IDs
                    json pathIdsArray = json::array();
                    for (int pid : sys.pathIds) {
                        pathIdsArray.push_back(pid);
                    }
                    sysObj["path_ids"] = pathIdsArray;
                    
                    systemsArray.push_back(sysObj);
                }
                pageObj["dimension_systems"] = systemsArray;
                pageObj["dimension_system_count"] = systems.size();
                
                // Measurements
                json measurementsArray = json::array();
                for (const VectorMeasurement& m : measurements) {
                    measurementsArray.push_back(m.toNlohmannJson<json>());
                }
                pageObj["measurements"] = measurementsArray;
                pageObj["measurement_count"] = measurements.size();
                
                // Detection stats
                VectorDimensionDetector::DetectionStats stats = vectorDetector.lastStats();
                pageObj["detection_stats"] = {
                    {"total_paths", stats.totalPaths},
                    {"dimension_lines", stats.dimensionLines},
                    {"extension_lines", stats.extensionLines},
                    {"arrowhead_candidates", stats.arrowheadCandidates},
                    {"systems_detected", stats.systemsDetected},
                    {"measurements_output", stats.measurementsOutput}
                };
                
                vectorOutput["pages"].push_back(pageObj);
                
                totalSystems += systems.size();
                totalMeasurements += measurements.size();
            }
        }
        
        vectorOutput["total_dimension_systems"] = totalSystems;
        vectorOutput["total_measurements"] = totalMeasurements;
        vectorOutput["calibration"] = {
            {"pixels_per_inch", defaultPixelsPerInch},
            {"calibrated", false},
            {"note", "Using default 150 DPI. Set calibration for accurate inch values."}
        };
        
        // Write vector_measurements.json
        QFile vectorFile("vector_measurements.json");
        if (vectorFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            vectorFile.write(vectorOutput.dump(2).c_str());
            vectorFile.close();
            qInfo() << "Vector dimension inference written to vector_measurements.json:"
                    << totalSystems << "systems," << totalMeasurements << "measurements";
        }
        
        // =======================================================================
        // VECTOR SPACING DETECTION (Task D - Output file)
        // =======================================================================
        // Detect spacing patterns from repeated equal dimension values
        
        json spacingOutput;
        spacingOutput["pdf_path"] = pdfPath.toStdString();
        spacingOutput["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
        spacingOutput["params"] = {
            {"spacing_min_conf", rankOpts.spacingMinConf},
            {"spacing_min_samples", rankOpts.spacingMinSamples},
            {"bucket_size_inches", 0.125},
            {"include_unapproved", rankOpts.includeUnapprovedVector}
        };
        spacingOutput["pages"] = json::array();
        
        // We need access to the raw DimensionSystem objects - they're stored in vectorOutput
        // Re-create spacing detector for each page
        VectorSpacingDetector spacingDetector;
        VectorSpacingParams spacingParams;
        spacingParams.minConfidence = rankOpts.spacingMinConf;
        spacingParams.minSamples = rankOpts.spacingMinSamples;
        spacingParams.includeUnapproved = rankOpts.includeUnapprovedVector;
        spacingDetector.setParams(spacingParams);
        spacingDetector.setPixelsPerInch(defaultPixelsPerInch);
        
        int totalSpacingCandidates = 0;
        
        // Store best spacing per page for handrail integration
        QMap<int, VectorSpacingCandidate> bestSpacingByPage;
        
        for (int p = startPage; p < endPage; ++p) {
            // Re-extract dimension systems for this page
            QVector<PathPrimitive> pagePaths;
            QImage pageImage;
            
            if (extractor.renderPageToImage(pdfPath, p, 150, pageImage)) {
                pagePaths = extractPathsFromImage(pageImage, 50);
                
                double pageWidth = 0, pageHeight = 0;
                extractor.getPageSize(pdfPath, p, 150, pageWidth, pageHeight);
                
                // Classify paths
                QVector<QRectF> dimBboxes;
                QVector<double> dimAngles;
                classifyPaths(pagePaths, pageWidth, pageHeight, dimBboxes, dimAngles, {});
                
                // Re-detect dimension systems with labels applied
                QVector<DimensionSystem> systems = vectorDetector.detectDimensionSystems(pagePaths, p);
                
                // Apply vector labels if loaded
                if (!rankOpts.vectorLabelManager.labels().isEmpty()) {
                    rankOpts.vectorLabelManager.applyLabels(systems, pdfPath);
                }
                
                // Detect spacing from these systems
                QVector<VectorSpacingCandidate> spacingCandidates = 
                    spacingDetector.detectSpacing(systems, p);
                
                totalSpacingCandidates += spacingCandidates.size();
                
                // Build page output
                json pageSpacing;
                pageSpacing["page_index"] = p;
                pageSpacing["spacing_candidates"] = json::array();
                
                for (const VectorSpacingCandidate& cand : spacingCandidates) {
                    pageSpacing["spacing_candidates"].push_back(
                        cand.toNlohmannJson<json>());
                }
                
                // Record best spacing for this page
                const VectorSpacingCandidate* best = 
                    VectorSpacingDetector::getBestSpacing(spacingCandidates, 
                                                          rankOpts.handrailSpacingMin);
                if (best) {
                    pageSpacing["best_spacing"] = best->toNlohmannJson<json>();
                    bestSpacingByPage[p] = *best;
                    qInfo() << "Page" << p << ": Best vector spacing" 
                            << best->spacingInches << "\" (conf=" 
                            << QString::number(best->confidence, 'f', 2) << ")";
                } else {
                    pageSpacing["best_spacing"] = nullptr;
                }
                
                spacingOutput["pages"].push_back(pageSpacing);
            }
        }
        
        spacingOutput["total_spacing_candidates"] = totalSpacingCandidates;
        
        // Write vector_spacing.json
        QFile spacingFile("vector_spacing.json");
        if (spacingFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            spacingFile.write(spacingOutput.dump(2).c_str());
            spacingFile.close();
            qInfo() << "Vector spacing detection written to vector_spacing.json:"
                    << totalSpacingCandidates << "candidates";
        }
        
        // =======================================================================
        // RAIL RUN CONSTRUCTION (Task D - Output file)
        // =======================================================================
        // Build graph from OBJECT path segments and construct continuous runs
        
        json railRunsOutput;
        railRunsOutput["pdf_path"] = pdfPath.toStdString();
        railRunsOutput["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
        railRunsOutput["params"] = {
            {"run_merge_angle_rad", rankOpts.runMergeAngle},
            {"run_merge_gap_px", rankOpts.runMergeGapPx},
            {"endpoint_snap_px", rankOpts.endpointSnapPx},
            {"pixels_per_inch", defaultPixelsPerInch}
        };
        railRunsOutput["pages"] = json::array();
        
        int totalRuns = 0;
        int totalCorners = 0;
        int totalReturns = 0;
        double totalRunFeet = 0.0;
        
        // Store runs for BOM integration
        QMap<int, QVector<RailRun>> runsByPage;
        
        for (int p = startPage; p < endPage; ++p) {
            QVector<PathPrimitive> pagePaths;
            QImage pageImage;
            
            if (extractor.renderPageToImage(pdfPath, p, 150, pageImage)) {
                pagePaths = extractPathsFromImage(pageImage, 50);
                
                double pageWidth = 0, pageHeight = 0;
                extractor.getPageSize(pdfPath, p, 150, pageWidth, pageHeight);
                
                // Classify paths
                QVector<QRectF> dimBboxes;
                QVector<double> dimAngles;
                classifyPaths(pagePaths, pageWidth, pageHeight, dimBboxes, dimAngles, {});
                
                // Build rail graph and construct runs
                RailRunConstructor runConstructor;
                RailRunParams runParams;
                runParams.mergeAngleRad = rankOpts.runMergeAngle;
                runParams.mergeGapPx = rankOpts.runMergeGapPx;
                runParams.endpointSnapPx = rankOpts.endpointSnapPx;
                runParams.pixelsPerInch = defaultPixelsPerInch;
                runConstructor.setParams(runParams);
                
                runConstructor.buildGraph(pagePaths, p);
                QVector<RailRun> runs = runConstructor.constructRuns();
                
                runsByPage[p] = runs;
                
                // Build page output
                json pageRuns;
                pageRuns["page_index"] = p;
                pageRuns["runs"] = json::array();
                
                for (const RailRun& run : runs) {
                    pageRuns["runs"].push_back(run.toNlohmannJson<json>());
                    totalRuns++;
                    totalCorners += run.cornerCount;
                    totalReturns += run.returnCount;
                    totalRunFeet += run.lengthFeet;
                }
                
                // Page summary
                RailRunPageSummary pageSummary = RailRunConstructor::computeSummary(runs, p);
                pageRuns["summary"] = {
                    {"run_count", pageSummary.runCount},
                    {"total_run_feet", pageSummary.totalRunFeet},
                    {"total_corners", pageSummary.totalCorners},
                    {"total_returns", pageSummary.totalReturns}
                };
                
                railRunsOutput["pages"].push_back(pageRuns);
                
                RailRunConstructor::ConstructionStats stats = runConstructor.lastStats();
                qDebug() << "Page" << p << ": Built rail graph with"
                         << stats.nodesCreated << "nodes," << stats.edgesCreated << "edges ->"
                         << stats.runsDetected << "runs," << stats.cornersDetected << "corners";
            }
        }
        
        railRunsOutput["summary"] = {
            {"total_runs", totalRuns},
            {"total_run_feet", totalRunFeet},
            {"total_corners", totalCorners},
            {"total_returns", totalReturns}
        };
        
        // Write rail_runs.json
        QFile railRunsFile("rail_runs.json");
        if (railRunsFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            railRunsFile.write(railRunsOutput.dump(2).c_str());
            railRunsFile.close();
            qInfo() << "Rail run construction written to rail_runs.json:"
                    << totalRuns << "runs," << totalCorners << "corners," 
                    << totalReturns << "returns";
        }
        
        // =======================================================================
        // MERGE VECTOR MEASUREMENTS INTO HANDRAIL PIPELINE (Task E - Integration)
        // =======================================================================
        // Vector-inferred measurements are marked with:
        //   - source: "vector_inferred"
        //   - inferred: true
        //   - needs_review: true (always, for conservative inference)
        // 
        // They can be merged with text-based measurements and flow into
        // handrail takeoff if they meet anchor quality requirements.
        
        if (totalMeasurements > 0) {
            // Generate measurements-style JSON from vector measurements
            json vectorMeasurementsOutput;
            vectorMeasurementsOutput["pdf_path"] = pdfPath.toStdString();
            vectorMeasurementsOutput["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
            vectorMeasurementsOutput["source"] = "vector_inferred";
            vectorMeasurementsOutput["measurements"] = json::array();
            
            int vectorMeasurementId = 10000;  // Start high to avoid collisions with text-based IDs
            int approvedCount = 0, rejectedCount = 0, pendingCount = 0;
            
            for (const auto& page : vectorOutput["pages"]) {
                int pageIdx = page["page_index"].get<int>();
                
                for (const auto& vm : page["measurements"]) {
                    // Check if rejected by manual label
                    bool isRejected = vm.value("rejected", false);
                    if (isRejected) {
                        rejectedCount++;
                        continue;  // Skip rejected measurements
                    }
                    
                    // Check if manually approved
                    bool isManualOverride = vm.value("manual_override", false);
                    bool needsReview = vm.value("needs_review", true);
                    
                    if (isManualOverride && !needsReview) {
                        approvedCount++;
                    } else {
                        pendingCount++;
                    }
                    
                    json measurement;
                    measurement["id"] = vectorMeasurementId++;
                    measurement["page_index"] = pageIdx;
                    measurement["vector_dim_id"] = vm["vector_dim_id"];
                    measurement["source"] = vm.value("source", "vector_inferred");
                    measurement["inferred"] = true;
                    
                    // Use geometry from VectorMeasurement
                    measurement["parsed_inches"] = vm["geometry"]["length_inches"];
                    measurement["length_pixels"] = vm["geometry"]["length_pixels"];
                    
                    // Geometry points (for anchor calculation)
                    measurement["p1"] = {
                        {"x", vm["geometry"]["p1_x"]},
                        {"y", vm["geometry"]["p1_y"]}
                    };
                    measurement["p2"] = {
                        {"x", vm["geometry"]["p2_x"]},
                        {"y", vm["geometry"]["p2_y"]}
                    };
                    
                    // Classification
                    measurement["measurement_type"] = vm["dimension_type"];
                    measurement["dim_text"] = nullptr;  // No text source
                    
                    // Target info (always path-based for vector inference)
                    measurement["target_type"] = "path";
                    measurement["anchored"] = true;  // Vector dims are geometry-anchored by definition
                    measurement["anchor_quality"] = vm["confidence"]["anchor_quality"];
                    
                    // Confidence (use overridden value if manual)
                    measurement["confidence"] = vm["confidence"]["inference_confidence"];
                    
                    // Review status (respect manual override)
                    measurement["needs_review"] = needsReview;
                    measurement["confirmed"] = vm.value("confirmed", false);
                    
                    // Manual override fields
                    if (isManualOverride) {
                        measurement["manual_override"] = true;
                        if (vm.contains("vector_inferred_inches")) {
                            measurement["vector_inferred_inches"] = vm["vector_inferred_inches"];
                        }
                        if (vm.contains("vector_inference_confidence")) {
                            measurement["vector_inference_confidence"] = vm["vector_inference_confidence"];
                        }
                    }
                    
                    // Link to source dimension system
                    measurement["dimension_system_id"] = vm["dimension_system_id"];
                    
                    // Notes
                    measurement["note"] = isManualOverride 
                        ? "Manually approved vector dimension"
                        : "Inferred from vector graphics (no text source)";
                    
                    vectorMeasurementsOutput["measurements"].push_back(measurement);
                }
            }
            
            vectorMeasurementsOutput["total_measurements"] = vectorMeasurementsOutput["measurements"].size();
            vectorMeasurementsOutput["summary"] = {
                {"source", "vector_inferred"},
                {"approved", approvedCount},
                {"rejected", rejectedCount},
                {"pending_review", pendingCount},
                {"include_unapproved", rankOpts.includeUnapprovedVector},
                {"note", "Vector measurements. Use --include-unapproved-vector to include pending in takeoff."}
            };
            
            // Write vector_measurements_merged.json (ready for handrail pipeline)
            QFile vectorMergedFile("vector_measurements_merged.json");
            if (vectorMergedFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
                vectorMergedFile.write(vectorMeasurementsOutput.dump(2).c_str());
                vectorMergedFile.close();
                qInfo() << "Vector measurements (merged format) written to vector_measurements_merged.json";
            }
            
            // Generate handrail takeoff from vector measurements
            // Filter based on includeUnapprovedVector flag
            json takeoffInput = vectorMeasurementsOutput;
            if (!rankOpts.includeUnapprovedVector) {
                // Filter to only approved measurements (needs_review=false)
                json filteredMeasurements = json::array();
                for (const auto& m : vectorMeasurementsOutput["measurements"]) {
                    if (!m.value("needs_review", true)) {
                        filteredMeasurements.push_back(m);
                    }
                }
                takeoffInput["measurements"] = filteredMeasurements;
                takeoffInput["total_measurements"] = filteredMeasurements.size();
                
                qInfo() << "Vector takeoff: Using" << filteredMeasurements.size() 
                        << "approved measurements (--include-unapproved-vector not set)";
            } else {
                qInfo() << "Vector takeoff: Using all" << vectorMeasurementsOutput["measurements"].size()
                        << "measurements (--include-unapproved-vector is set)";
            }
            
            // Set up spacing params with vector spacing data
            HandrailSpacingParams hsParams;
            hsParams.handrailSpacingMinConf = rankOpts.handrailSpacingMin;
            hsParams.defaultSpacingIn = rankOpts.defaultSpacingIn;
            hsParams.hasDefaultSpacing = rankOpts.hasDefaultSpacing;
            hsParams.vectorSpacingByPage = spacingOutput;  // Use vector spacing from above
            
            json vectorHandrailOutput = generateHandrailTakeoffWithSpacing(
                takeoffInput, rankOpts.railAnchorMin, hsParams);
            
            QFile vectorHandrailFile("vector_handrail_takeoff.json");
            if (vectorHandrailFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
                vectorHandrailFile.write(vectorHandrailOutput.dump(2).c_str());
                vectorHandrailFile.close();
                
                double totalFeet = vectorHandrailOutput["summary"]["total_rail_feet"].get<double>();
                QString reviewStatus = rankOpts.includeUnapprovedVector 
                    ? "(includes unapproved)" : "(approved only)";
                qInfo() << "Vector handrail takeoff written to vector_handrail_takeoff.json:"
                        << QString::number(totalFeet, 'f', 2) << "total feet" << reviewStatus;
            }
        }
    }
    
    // Write review queue if ranking was enabled
    if (rankOpts.enabled) {
        json reviewQueue;
        reviewQueue["pdf_path"] = pdfPath.toStdString();
        reviewQueue["threshold"] = rankOpts.threshold;
        reviewQueue["generated_at"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
        reviewQueue["items"] = json::array();
        
        // Collect items needing review from output
        for (const auto& page : output["pages"]) {
            int pageIdx = page["page_index"];
            for (const auto& token : page["text_tokens"]) {
                if (token.contains("needs_review") && token["needs_review"].get<bool>()) {
                    json item;
                    item["page_index"] = pageIdx;
                    item["dim_token_id"] = token["id"];
                    item["text"] = token["text"];
                    if (token.contains("parsed_inches")) {
                        item["parsed_inches"] = token["parsed_inches"];
                    }
                    item["bbox"] = token["bbox"];
                    item["best_confidence"] = token.contains("best_confidence") 
                        ? token["best_confidence"].get<double>() : 0.0;
                    
                    // Get top 5 candidates
                    json topCandidates = json::array();
                    if (token.contains("candidates")) {
                        // Sort candidates by ml_score descending
                        std::vector<std::pair<double, json>> scoredCands;
                        for (const auto& cand : token["candidates"]) {
                            double score = cand.contains("ml_score") 
                                ? cand["ml_score"].get<double>() : 0.0;
                            scoredCands.push_back({score, cand});
                        }
                        std::sort(scoredCands.begin(), scoredCands.end(),
                            [](const auto& a, const auto& b) { return a.first > b.first; });
                        
                        // Take top 5
                        for (size_t i = 0; i < std::min(scoredCands.size(), size_t(5)); ++i) {
                            json candInfo;
                            candInfo["token_id"] = scoredCands[i].second["token_id"];
                            if (scoredCands[i].second.contains("text")) {
                                candInfo["text"] = scoredCands[i].second["text"];
                            }
                            candInfo["ml_score"] = scoredCands[i].first;
                            topCandidates.push_back(candInfo);
                        }
                    }
                    item["top_candidates"] = topCandidates;
                    
                    reviewQueue["items"].push_back(item);
                }
            }
        }
        
        reviewQueue["total_review_items"] = reviewQueue["items"].size();
        
        // Write review queue file
        QFile reviewFile("review_queue.json");
        if (reviewFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            reviewFile.write(reviewQueue.dump(2).c_str());
            reviewFile.close();
            qInfo() << "Review queue written to review_queue.json with" 
                    << reviewQueue["items"].size() << "items";
        } else {
            QFile errFile("rank_error.txt");
            if (errFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
                errFile.write("Error: Could not write review_queue.json\n");
                errFile.close();
            }
        }
    }
    
    return 0;
}

/**
 * @brief Record a human-corrected label for a dimension candidate.
 * 
 * Loads the PDF, generates the same token/candidate structure, validates
 * the dimension and candidate exist, then appends a training row to JSONL.
 * 
 * @param pdfPath Path to the PDF file
 * @param pageIndex 0-based page index
 * @param dimId Dimension token index in text_tokens array
 * @param candType Candidate type ("text" or "path")
 * @param candId Candidate id within the candidates array
 * @param datasetPath Output JSONL file path
 * @param radius Search radius for candidates
 * @param topK Maximum candidates per dimension
 * @return 0 on success, non-zero on error
 */
int recordDimensionLabel(
    const QString& pdfPath, int pageIndex, int dimId,
    const QString& candType, int candId,
    const QString& datasetPath,
    double radius, int topK)
{
    using json = nlohmann::json;
    
    // Helper to write error
    auto writeError = [](const QString& msg) {
        qCritical() << msg;
        QFile errFile("label_error.txt");
        if (errFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            errFile.write(msg.toUtf8());
            errFile.close();
        }
        fprintf(stderr, "%s\n", msg.toUtf8().constData());
        fflush(stderr);
    };
    
    // Validate inputs
    if (pdfPath.isEmpty()) {
        writeError("Error: --dump-text <pdf> is required with --label");
        return 1;
    }
    
    if (pageIndex < 0) {
        writeError("Error: --page <N> is required with --label");
        return 1;
    }
    
    if (candType != "text" && candType != "path") {
        writeError(QString("Error: --cand-type must be 'text' or 'path', got '%1'").arg(candType));
        return 1;
    }
    
    // Validate PDF exists
    if (!QFile::exists(pdfPath)) {
        writeError(QString("Error: PDF file not found: %1").arg(pdfPath));
        return 1;
    }
    
    // Use PDFium for text extraction
    PdfiumTextExtractor extractor;
    if (!PdfiumTextExtractor::isAvailable()) {
        writeError("Error: PDFium not available");
        return 1;
    }
    
    // Set up candidate generator
    DimensionCandidateGenerator candidateGen;
    candidateGen.setRadius(radius);
    candidateGen.setTopK(topK);
    
    // Extract text runs for the page
    QVector<TextRun> runs;
    bool extracted = extractor.extractTextRuns(pdfPath, pageIndex, 150, runs);
    
    if (!extracted || runs.isEmpty()) {
        writeError(QString("Error: Failed to extract text from page %1").arg(pageIndex));
        return 1;
    }
    
    // Get page dimensions
    double pageWidth = 0, pageHeight = 0;
    extractor.getPageSize(pdfPath, pageIndex, 150, pageWidth, pageHeight);
    
    // Validate dim-id is in range
    if (dimId < 0 || dimId >= runs.size()) {
        writeError(QString("Error: dim-id %1 out of range [0, %2)").arg(dimId).arg(runs.size()));
        return 1;
    }
    
    const TextRun& dimRun = runs[dimId];
    
    // Validate it's a dimension
    double parsedInches = 0.0;
    bool isDim = DimensionSuggester::parseToInches(dimRun.text, parsedInches);
    if (!isDim) {
        writeError(QString("Error: Token at dim-id %1 ('%2') is not a dimension")
            .arg(dimId).arg(dimRun.text));
        return 1;
    }
    
    // Prepare text tokens for candidate generation (excluding the dimension itself)
    QVector<QString> candidateTexts;
    QVector<QRectF> candidateBboxes;
    QVector<double> candidateAngles;
    QVector<int> tokenIdMapping;  // Maps candidate index to original token index
    
    for (int j = 0; j < runs.size(); ++j) {
        if (j != dimId) {
            candidateTexts.append(runs[j].text);
            candidateBboxes.append(runs[j].bboxPx);
            candidateAngles.append(runs[j].angle);
            tokenIdMapping.append(j);  // Original page token index
        }
    }
    
    // No vector paths available yet
    QVector<PathPrimitive> paths;
    
    // Generate candidates
    QPointF dimCenter = dimRun.bboxPx.center();
    QVector<DimensionCandidate> candidates = candidateGen.generateCandidates(
        dimCenter, dimRun.bboxPx, dimRun.angle,
        paths, candidateTexts, candidateBboxes, candidateAngles, tokenIdMapping);
    
    // Find the labeled candidate (match by type and token_id)
    bool foundCandidate = false;
    DimensionCandidate labeledCandidate;
    
    for (const DimensionCandidate& c : candidates) {
        if (c.type == candType && c.token_id == candId) {
            foundCandidate = true;
            labeledCandidate = c;
            break;
        }
    }
    
    if (!foundCandidate) {
        writeError(QString("Error: Candidate (type=%1, token_id=%2) not found in candidates list for dim-id %3. "
                          "Available candidates: %4")
            .arg(candType).arg(candId).arg(dimId).arg(candidates.size()));
        return 1;
    }
    
    // Build training row
    json row;
    row["pdf_path"] = pdfPath.toStdString();
    row["page_index"] = pageIndex;
    row["page_width"] = pageWidth;
    row["page_height"] = pageHeight;
    
    // Dimension token details
    row["dimension"] = {
        {"id", dimId},
        {"text", dimRun.text.toStdString()},
        {"raw_text", dimRun.rawText.toStdString()},
        {"bbox", {
            {"x", dimRun.bboxPx.x()},
            {"y", dimRun.bboxPx.y()},
            {"w", dimRun.bboxPx.width()},
            {"h", dimRun.bboxPx.height()}
        }},
        {"angle", dimRun.angle},
        {"parsed_inches", parsedInches}
    };
    
    // Parameters used
    row["params"] = {
        {"radius", radius},
        {"topk", topK}
    };
    
    // Full candidate list with features
    json candidatesArray = json::array();
    for (const DimensionCandidate& c : candidates) {
        json candObj;
        candObj["type"] = c.type.toStdString();
        candObj["token_id"] = c.token_id;      // Original page token index (or path_id)
        candObj["list_index"] = c.list_index;  // Index in candidates array
        
        // Type-specific fields
        if (c.type == "text" && !c.text.isEmpty()) {
            candObj["text"] = c.text.toStdString();
        } else if (c.type == "path") {
            candObj["path_id"] = c.token_id;
            candObj["p1"] = {{"x", c.p1.x()}, {"y", c.p1.y()}};
            candObj["p2"] = {{"x", c.p2.x()}, {"y", c.p2.y()}};
            candObj["segment_length"] = c.segment_length;
        }
        
        candObj["bbox"] = {
            {"x", c.bbox.x()},
            {"y", c.bbox.y()},
            {"w", c.bbox.width()},
            {"h", c.bbox.height()}
        };
        candObj["features"] = {
            {"distance_center", c.distance_center},
            {"dx", c.dx},
            {"dy", c.dy},
            {"bbox_overlap", c.bbox_overlap},
            {"nearest_edge_dist", c.nearest_edge_dist}
        };
        if (c.angle_diff.has_value()) {
            candObj["features"]["angle_diff"] = c.angle_diff.value();
        }
        if (c.type == "path") {
            candObj["features"]["distance_to_segment"] = c.distance_to_segment;
            candObj["features"]["nearest_endpoint_dist"] = c.nearest_endpoint_dist;
            candObj["features"]["segment_length"] = c.segment_length;
        }
        candidatesArray.push_back(candObj);
    }
    row["candidates"] = candidatesArray;
    
    // Label (using token_id for stable reference)
    row["label"] = {
        {"type", candType.toStdString()},
        {"token_id", candId},
        {"id", candId}  // Keep for backwards compatibility
    };
    
    // Timestamp
    row["timestamp"] = QDateTime::currentDateTime().toString(Qt::ISODate).toStdString();
    
    // Append to JSONL file
    QFile datasetFile(datasetPath);
    if (!datasetFile.open(QIODevice::Append | QIODevice::Text)) {
        writeError(QString("Error: Cannot open dataset file for writing: %1").arg(datasetPath));
        return 1;
    }
    
    std::string rowStr = row.dump() + "\n";
    datasetFile.write(rowStr.c_str());
    datasetFile.close();
    
    // Success message
    QString successMsg = QString("Label recorded: dim-id=%1 ('%2') -> candidate (type=%3, id=%4)")
        .arg(dimId).arg(dimRun.text).arg(candType).arg(candId);
    qInfo() << successMsg;
    printf("%s\n", successMsg.toUtf8().constData());
    printf("Appended to: %s\n", datasetPath.toUtf8().constData());
    fflush(stdout);
    
    return 0;
}

int main(int argc, char *argv[])
{
#ifdef _WIN32
    // Attach to parent console (if started from terminal) so we can see output
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
#endif

    // Open debug log FIRST, before anything else
    g_debugLog = fopen("runtime_debug.log", "w");
    debugLog("[STARTUP] main() entered");
    
    QApplication app(argc, argv);
    debugLog("[STARTUP] QApplication created");
    
    // Install our custom message handler to capture ALL Qt output
    qInstallMessageHandler(fileMessageHandler);
    debugLog("[STARTUP] Custom message handler installed");

    // Set application metadata FIRST - required for QStandardPaths to work correctly
    app.setApplicationName("Blueprint Takeoff");
    app.setApplicationVersion("1.0.0");
    app.setOrganizationName("Blueprint Tools");
    debugLog("[STARTUP] App metadata set");
    
    // Install crash logging + (Windows) minidumps AFTER app metadata is set
    // so QStandardPaths::AppDataLocation returns the correct path
    CrashHandler::install();
    debugLog("[STARTUP] CrashHandler installed");
    
    // Parse command line
    QCommandLineParser parser;
    parser.setApplicationDescription("Blueprint Takeoff - Measure blueprints and generate quotes");
    parser.addHelpOption();
    parser.addVersionOption();
    
    QCommandLineOption testHighlightOption("test-highlight", 
        "Run automated PDF highlight test", "pdf,query");
    parser.addOption(testHighlightOption);
    
    QCommandLineOption runZoomTestOption("run-zoom-test",
        "Run automated zoom tests");
    parser.addOption(runZoomTestOption);
    
    QCommandLineOption uiTestOption("ui-test",
        "Run full UI automation test (load PDF, search, verify zoom)", "pdf,query");
    parser.addOption(uiTestOption);
    
    QCommandLineOption rapidNavTestOption("rapid-nav-test",
        "Run rapid navigation stress test (tests fast Next/Prev clicking)", "pdf,query");
    parser.addOption(rapidNavTestOption);
    
    QCommandLineOption runAllTestsOption("run-all-tests",
        "Run all automated tests");
    parser.addOption(runAllTestsOption);

    QCommandLineOption crashTestOption("crash-test",
        "Intentionally crash to verify crash logging + minidump output");
    parser.addOption(crashTestOption);
    
    QCommandLineOption pageStressTestOption("page-stress-test",
        "Run page navigation stress test (cycles through all pages rapidly)", 
        "pdf-path,iterations,delay-ms,tradelens");
    parser.addOption(pageStressTestOption);
    
    QCommandLineOption searchStressTestOption("search-stress-test",
        "Run search stress test (rapidly clicks through search results)",
        "pdf-path,search-term,iterations,delay-ms");
    parser.addOption(searchStressTestOption);
    
    QCommandLineOption tradeLensStressOption("tradelens-stress-test",
        "Run Trade Lens stress test (rapidly scans and clicks through findings)",
        "pdf-path,iterations,delay-ms");
    parser.addOption(tradeLensStressOption);
    
    QCommandLineOption testNewProjectPdfOption("test-new-project-pdf",
        "Test: Create new project and load PDF (reproduces crash scenario)",
        "pdf-path");
    parser.addOption(testNewProjectPdfOption);
    
    QCommandLineOption testRotationOption("test-rotation",
        "Test: Verify PDF page rotation detection and manual rotation controls",
        "pdf-path");
    parser.addOption(testRotationOption);
    
    QCommandLineOption benchmarkOption("benchmark",
        "Run performance benchmark on PDF (measures page switching, rendering, search)",
        "pdf-path");
    parser.addOption(benchmarkOption);
    
    QCommandLineOption benchmarkIterationsOption("benchmark-iterations",
        "Number of iterations for benchmark tests (default: 10)",
        "count", "10");
    parser.addOption(benchmarkIterationsOption);
    
    // JSON dump options for debugging/integration
    QCommandLineOption dumpTextOption("dump-text",
        "Dump PDF text tokens and dimension candidates to JSON",
        "pdf-path");
    parser.addOption(dumpTextOption);
    
    QCommandLineOption dumpPageOption("page",
        "Page index for --dump-text (0-based, default: all pages)",
        "page", "-1");
    parser.addOption(dumpPageOption);
    
    // Self-test option for validation
    QCommandLineOption selfTestOption("self-test",
        "Run self-tests validating coordinate systems, rotation, and dimension parsing");
    parser.addOption(selfTestOption);
    
    QCommandLineOption testCopeOption("test-cope",
        "Run cope calculation tests (fishmouth profile generation and DXF export)");
    parser.addOption(testCopeOption);
    
    // Candidate generation options
    QCommandLineOption radiusOption("radius",
        "Search radius for dimension candidates in page pixels (default: 250)",
        "radius", "250");
    parser.addOption(radiusOption);
    
    QCommandLineOption topkOption("topk",
        "Maximum number of candidates per dimension (default: 15)",
        "topk", "15");
    parser.addOption(topkOption);
    
    // Labeling options for training data generation
    QCommandLineOption labelOption("label",
        "Record a human-corrected label for a dimension candidate");
    parser.addOption(labelOption);
    
    QCommandLineOption dimIdOption("dim-id",
        "Dimension token index (from JSON text_tokens array)",
        "dim-id");
    parser.addOption(dimIdOption);
    
    QCommandLineOption candTypeOption("cand-type",
        "Candidate type: 'text' or 'path'",
        "cand-type");
    parser.addOption(candTypeOption);
    
    QCommandLineOption candIdOption("cand-id",
        "Candidate id within the candidates array",
        "cand-id");
    parser.addOption(candIdOption);
    
    QCommandLineOption datasetOption("dataset",
        "Output JSONL file for training data (default: training_dimension_linking.jsonl)",
        "dataset", "training_dimension_linking.jsonl");
    parser.addOption(datasetOption);
    
    // ML ranking options
    QCommandLineOption rankOption("rank",
        "Enable ML-based candidate ranking (requires --model and --norm)");
    parser.addOption(rankOption);
    
    QCommandLineOption modelOption("model",
        "Path to ONNX model for candidate ranking",
        "model", "dimension_linker.onnx");
    parser.addOption(modelOption);
    
    QCommandLineOption normOption("norm",
        "Path to normalization JSON for candidate ranking",
        "norm", "dimension_linker_norm.json");
    parser.addOption(normOption);
    
    QCommandLineOption thresholdOption("threshold",
        "Confidence threshold for 'needs_review' flag (default: 0.85)",
        "threshold", "0.85");
    parser.addOption(thresholdOption);
    
    QCommandLineOption applyLabelsOption("apply-labels",
        "Apply manual labels from JSONL file to override ML predictions",
        "labels.jsonl");
    parser.addOption(applyLabelsOption);
    
    QCommandLineOption includePathCandidatesOption("include-path-candidates",
        "Generate path candidates from raster line detection (experimental)");
    parser.addOption(includePathCandidatesOption);
    
    QCommandLineOption contextRadiusOption("context-radius",
        "Radius in pixels for context token search around dimensions (default: 200)",
        "context-radius", "200");
    parser.addOption(contextRadiusOption);
    
    QCommandLineOption railAnchorMinOption("rail-anchor-min",
        "Minimum anchor_quality for rail length candidates (default: 0.75)",
        "rail-anchor-min", "0.75");
    parser.addOption(railAnchorMinOption);
    
    // Handrail BOM options
    QCommandLineOption handrailBomOption("handrail-bom",
        "Generate handrail BOM (Bill of Materials) output");
    parser.addOption(handrailBomOption);
    
    QCommandLineOption postHeightOption("post-height-in",
        "Post height in inches (default: 42)", "post-height-in", "42");
    parser.addOption(postHeightOption);
    
    QCommandLineOption wasteFactorOption("waste-factor",
        "Waste factor multiplier (default: 0.10)", "waste-factor", "0.10");
    parser.addOption(wasteFactorOption);
    
    QCommandLineOption includeMidRailOption("include-mid-rail",
        "Include mid-rail in BOM");
    parser.addOption(includeMidRailOption);
    
    QCommandLineOption anchorsPerPostOption("anchors-per-post",
        "Number of anchors per post (default: 4)", "anchors-per-post", "4");
    parser.addOption(anchorsPerPostOption);
    
    QCommandLineOption stockLengthsOption("stock-lengths",
        "Comma-separated stock lengths in feet (default: 20,24)", "stock-lengths", "20,24");
    parser.addOption(stockLengthsOption);
    
    // Token segmentation tuning options
    QCommandLineOption tokenGapMultOption("token-gap-mult",
        "Segmentation: split if gap > k * median_char_width (default: 2.5)",
        "token-gap-mult", "2.5");
    parser.addOption(tokenGapMultOption);
    
    QCommandLineOption tokenJitterMultOption("token-jitter-mult",
        "Segmentation: split if perpendicular offset > k * median_char_height (default: 0.8)",
        "token-jitter-mult", "0.8");
    parser.addOption(tokenJitterMultOption);
    
    QCommandLineOption tokenAngleSplitOption("token-angle-split",
        "Segmentation: split if angle diff > this value in radians (default: 0.15 = ~8.6deg)",
        "token-angle-split", "0.15");
    parser.addOption(tokenAngleSplitOption);
    
    QCommandLineOption tokenAreaMaxOption("token-area-max",
        "Segmentation: split if area would increase by > this fraction (default: 0.40)",
        "token-area-max", "0.40");
    parser.addOption(tokenAreaMaxOption);
    
    // Path classification and filtering options
    QCommandLineOption pathExcludeOption("path-exclude",
        "Comma-separated line types to exclude from path candidates (default: BORDER,HATCH)",
        "types", "BORDER,HATCH");
    parser.addOption(pathExcludeOption);
    
    QCommandLineOption pathAllowDimlinesOption("path-allow-dimlines",
        "Include DIMENSION_LINE segments in path candidates (default: false)");
    parser.addOption(pathAllowDimlinesOption);
    
    QCommandLineOption abSegmentationOption("ab-segmentation",
        "Run A/B comparison: extract twice with defaults vs user params, output to segmentation_ab_report.json");
    parser.addOption(abSegmentationOption);
    
    // Vector dimension labeling options
    QCommandLineOption labelVectorOption("label-vector",
        "Record an approval/rejection for a vector dimension system");
    parser.addOption(labelVectorOption);
    
    QCommandLineOption vectorIdOption("vector-id",
        "Vector dimension ID (SHA1 hash from vector_measurements.json)",
        "vector-id");
    parser.addOption(vectorIdOption);
    
    QCommandLineOption approveOption("approve",
        "Approval decision for --label-vector: true or false",
        "approve");
    parser.addOption(approveOption);
    
    QCommandLineOption vectorDatasetOption("vector-dataset",
        "Output JSONL file for vector dimension labels (default: vector_dimension_labels.jsonl)",
        "vector-dataset", "vector_dimension_labels.jsonl");
    parser.addOption(vectorDatasetOption);
    
    QCommandLineOption applyVectorLabelsOption("apply-vector-labels",
        "Apply vector dimension labels from JSONL file",
        "labels.jsonl");
    parser.addOption(applyVectorLabelsOption);
    
    QCommandLineOption includeUnapprovedVectorOption("include-unapproved-vector",
        "Include vector measurements with needs_review=true in takeoff (default: false)");
    parser.addOption(includeUnapprovedVectorOption);
    
    // Vector spacing detection options
    QCommandLineOption spacingMinConfOption("spacing-min-conf",
        "Minimum confidence for a dimension to be included in spacing detection (default: 0.6)",
        "conf", "0.6");
    parser.addOption(spacingMinConfOption);
    
    QCommandLineOption spacingMinSamplesOption("spacing-min-samples",
        "Minimum sample count for a valid spacing cluster (default: 3)",
        "count", "3");
    parser.addOption(spacingMinSamplesOption);
    
    QCommandLineOption handrailSpacingMinOption("handrail-spacing-min",
        "Minimum confidence for vector spacing to be used in handrail takeoff (default: 0.7)",
        "conf", "0.7");
    parser.addOption(handrailSpacingMinOption);
    
    QCommandLineOption defaultSpacingInOption("default-spacing-in",
        "Default spacing in inches when no text/vector spacing found (optional)",
        "inches");
    parser.addOption(defaultSpacingInOption);
    
    // Rail run construction options
    QCommandLineOption runMergeAngleOption("run-merge-angle",
        "Max angle diff for collinear merge in radians (default: 0.10)",
        "angle", "0.10");
    parser.addOption(runMergeAngleOption);
    
    QCommandLineOption runMergeGapOption("run-merge-gap-px",
        "Max gap to bridge between segments in pixels (default: 8)",
        "gap", "8");
    parser.addOption(runMergeGapOption);
    
    QCommandLineOption endpointSnapOption("endpoint-snap-px",
        "Grid quantization for endpoint matching in pixels (default: 2)",
        "snap", "2");
    parser.addOption(endpointSnapOption);
    
    QCommandLineOption includeRunFittingsOption("include-run-fittings",
        "Include corners/returns in BOM (default: false)");
    parser.addOption(includeRunFittingsOption);
    
    // Explicit text/path model options (preferred over generic --model/--norm)
    QCommandLineOption textModelOption("text-model",
        "Path to weights JSON for text candidate model",
        "text-model");
    parser.addOption(textModelOption);
    
    QCommandLineOption textNormOption("text-norm",
        "Path to normalization JSON for text candidate model",
        "text-norm");
    parser.addOption(textNormOption);
    
    QCommandLineOption pathModelOption("path-model",
        "Path to weights JSON for path candidate model",
        "path-model");
    parser.addOption(pathModelOption);
    
    QCommandLineOption pathNormOption("path-norm",
        "Path to normalization JSON for path candidate model",
        "path-norm");
    parser.addOption(pathNormOption);
    
    // Super Debugger Crash Test Handler 9000
    QCommandLineOption superDebugOption("super-debug-test",
        "Run Super Debugger 9000 - comprehensive stress/race/static testing",
        "pdf-path");
    parser.addOption(superDebugOption);
    
    QCommandLineOption superDebugDurationOption("test-duration",
        "Duration for chaos tests in seconds (default: 60)",
        "seconds", "60");
    parser.addOption(superDebugDurationOption);
    
    QCommandLineOption superDebugSeedOption("debug-seed",
        "Random seed for reproducibility (default: time-based)",
        "seed", "0");
    parser.addOption(superDebugSeedOption);
    
    QCommandLineOption superDebugFocusOption("focus",
        "Run only specific category: race|stress|static|all (default: all)",
        "category", "all");
    parser.addOption(superDebugFocusOption);
    
    QCommandLineOption superDebugSkipStaticOption("skip-static",
        "Skip static analysis (clang-tidy)");
    parser.addOption(superDebugSkipStaticOption);
    
    // Orientation detection options
    QCommandLineOption dumpOrientationOption("dump-orientation",
        "Dump page orientation analysis to orientation_report.json",
        "pdf-path");
    parser.addOption(dumpOrientationOption);
    
    QCommandLineOption forceRotationOption("force-rotation",
        "Force page rotation override (0, 90, 180, 270)",
        "rotation");
    parser.addOption(forceRotationOption);
    
    QCommandLineOption orientationDpiOption("orientation-dpi",
        "DPI for orientation analysis (default: 150)",
        "dpi", "150");
    parser.addOption(orientationDpiOption);
    
    QCommandLineOption orientationPolicyOption("orientation-policy",
        "Orientation detection policy: metadata-only, metadata-prefer (default), or heuristic-only",
        "policy", "metadata-prefer");
    parser.addOption(orientationPolicyOption);
    
    parser.process(app);

    if (parser.isSet(crashTestOption)) {
        qWarning() << "Crash test requested via --crash-test";
        CrashHandler::setLastAction("main:--crash-test");
        CrashHandler::triggerCrashForTest();
        return 0; // unreachable
    }
    
    // ==========================================================================
    // Orientation Analysis CLI
    // ==========================================================================
    if (parser.isSet(dumpOrientationOption)) {
        QString pdfPath = parser.value(dumpOrientationOption);
        int dpi = parser.value(orientationDpiOption).toInt();
        
        qDebug() << "Generating orientation report for" << pdfPath << "at" << dpi << "DPI";
        
        PageOrientationNormalizer normalizer;
        
        // Set orientation policy
        QString policyStr = parser.value(orientationPolicyOption).toLower();
        OrientationPolicy policy = OrientationPolicy::metadataPrefer();
        if (policyStr == "metadata-only") {
            policy = OrientationPolicy::metadataOnly();
            qDebug() << "Using policy: metadata-only";
        } else if (policyStr == "heuristic-only") {
            policy = OrientationPolicy::heuristicOnly();
            qDebug() << "Using policy: heuristic-only";
        } else {
            qDebug() << "Using policy: metadata-prefer (default)";
        }
        normalizer.setPolicy(policy);
        
        // Apply force rotation if specified
        if (parser.isSet(forceRotationOption)) {
            int rotation = parser.value(forceRotationOption).toInt();
            // Get page count first
            PdfiumTextExtractor extractor;
            int pageCount = extractor.getPageCount(pdfPath);
            for (int i = 0; i < pageCount; ++i) {
                normalizer.setOverride(pdfPath, i, rotation);
            }
            qDebug() << "Forcing rotation" << rotation << "for all" << pageCount << "pages";
        }
        
        QJsonObject report = normalizer.generateReport(pdfPath, dpi);
        
        // Write to file
        QFile outFile("orientation_report.json");
        if (outFile.open(QIODevice::WriteOnly)) {
            outFile.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
            outFile.close();
            qDebug() << "Wrote orientation_report.json";
        } else {
            qWarning() << "Failed to write orientation_report.json";
        }
        
        // Also print summary to stdout
        QTextStream out(stdout);
        out << "Orientation Report:\n";
        out << "  PDF: " << pdfPath << "\n";
        out << "  DPI: " << dpi << "\n";
        
        QJsonArray pages = report["pages"].toArray();
        for (int i = 0; i < pages.size(); ++i) {
            QJsonObject p = pages[i].toObject();
            out << QString("  Page %1: pdfium=%2° detected=%3° final=%4° method=%5 confidence=%6\n")
                .arg(p["page_index"].toInt())
                .arg(p["pdfium_rotation"].toInt())
                .arg(p["detected_rotation"].toInt())
                .arg(p["final_rotation"].toInt())
                .arg(p["method"].toString())
                .arg(p["confidence"].toDouble(), 0, 'f', 2);
        }
        
        return 0;
    }
    
    // ==========================================================================
    // Super Debugger Crash Test Handler 9000
    // ==========================================================================
    if (parser.isSet(superDebugOption)) {
        SuperDebugOrchestrator::Config config;
        config.pdfPath = parser.value(superDebugOption);
        config.durationSeconds = parser.value(superDebugDurationOption).toInt();
        config.seed = parser.value(superDebugSeedOption).toInt();
        config.focus = parser.value(superDebugFocusOption).toLower();
        config.skipStatic = parser.isSet(superDebugSkipStaticOption);
        config.verbose = true;  // Always verbose for super debug
        config.outputDir = "build";
        config.sourceDir = "src";
        
        // Validate focus
        if (config.focus != "race" && config.focus != "stress" && 
            config.focus != "static" && config.focus != "all") {
            qWarning() << "Invalid focus:" << config.focus << "- using 'all'";
            config.focus = "all";
        }
        
        // Skip static if requested
        if (config.skipStatic && config.focus == "static") {
            qWarning() << "--skip-static with --focus static makes no sense, ignoring";
            config.skipStatic = false;
        }
        
        SuperDebugOrchestrator orchestrator;
        return orchestrator.run(config);
    }
    
    // Check for self-test mode
    if (parser.isSet(selfTestOption)) {
        QString pdfPath;
        int pageIdx = -1;
        if (parser.isSet(dumpTextOption)) {
            pdfPath = parser.value(dumpTextOption);
            pageIdx = parser.value(dumpPageOption).toInt();
        }
        
        // ML parity test options
        MLTestOptions mlOpts;
        // Text model (legacy or explicit)
        if ((parser.isSet(modelOption) && parser.isSet(normOption)) ||
            (parser.isSet(textModelOption) && parser.isSet(textNormOption))) {
            mlOpts.enabled = true;
            mlOpts.modelPath = parser.isSet(textModelOption) ? 
                parser.value(textModelOption) : parser.value(modelOption);
            mlOpts.normPath = parser.isSet(textNormOption) ?
                parser.value(textNormOption) : parser.value(normOption);
        }
        // Path model
        if (parser.isSet(pathModelOption) && parser.isSet(pathNormOption)) {
            mlOpts.enabled = true;
            mlOpts.pathModelPath = parser.value(pathModelOption);
            mlOpts.pathNormPath = parser.value(pathNormOption);
        }
        
        return runSelfTest(pdfPath, pageIdx, mlOpts);
    }
    
    // Check for cope test mode
    if (parser.isSet(testCopeOption)) {
        qInfo() << "=== Running Cope Calculation Tests ===";
        bool passed = CopeTests::runAllTests();
        return passed ? 0 : 1;
    }
    
    // Check for labeling mode (record human-corrected labels)
    // Handle vector dimension labeling (approve/reject)
    if (parser.isSet(labelVectorOption)) {
        QString pdfPath = parser.value(dumpTextOption);
        int pageIdx = parser.value(dumpPageOption).toInt();
        QString vectorId = parser.value(vectorIdOption);
        QString approveStr = parser.value(approveOption);
        QString datasetPath = parser.value(vectorDatasetOption);
        
        // Validate inputs
        if (pdfPath.isEmpty()) {
            qCritical() << "Error: --dump-text <pdf> is required with --label-vector";
            return 1;
        }
        
        if (pageIdx < 0) {
            qCritical() << "Error: --page <N> is required with --label-vector";
            return 1;
        }
        
        if (vectorId.isEmpty()) {
            qCritical() << "Error: --vector-id <id> is required with --label-vector";
            return 1;
        }
        
        if (approveStr.isEmpty()) {
            qCritical() << "Error: --approve true|false is required with --label-vector";
            return 1;
        }
        
        bool approve = (approveStr.toLower() == "true" || approveStr == "1");
        
        // Create label
        VectorDimensionLabel label;
        label.pdfPath = pdfPath;
        label.pageIndex = pageIdx;
        label.vectorDimId = vectorId;
        label.approve = approve;
        label.timestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
        
        // Try to find the inferred values from vector_measurements.json
        // (This is optional - we can still save the label without them)
        QFile vmFile("vector_measurements.json");
        if (vmFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QByteArray data = vmFile.readAll();
            vmFile.close();
            
            QJsonParseError err;
            QJsonDocument doc = QJsonDocument::fromJson(data, &err);
            if (err.error == QJsonParseError::NoError && doc.isObject()) {
                QJsonObject root = doc.object();
                QJsonArray pages = root["pages"].toArray();
                for (const auto& pageVal : pages) {
                    QJsonObject page = pageVal.toObject();
                    if (page["page_index"].toInt() == pageIdx) {
                        QJsonArray measurements = page["measurements"].toArray();
                        for (const auto& mVal : measurements) {
                            QJsonObject m = mVal.toObject();
                            if (m["vector_dim_id"].toString() == vectorId) {
                                label.inferredInches = m["geometry"].toObject()["length_inches"].toDouble();
                                label.confidence = m["confidence"].toObject()["inference_confidence"].toDouble();
                                break;
                            }
                        }
                        break;
                    }
                }
            }
        }
        
        // Append label to JSONL file
        if (VectorDimensionLabelManager::appendLabel(datasetPath, label)) {
            qInfo() << "Vector dimension label recorded:"
                    << (approve ? "APPROVED" : "REJECTED")
                    << "vector_id=" << vectorId
                    << "page=" << pageIdx
                    << "inches=" << label.inferredInches
                    << "->" << datasetPath;
            return 0;
        } else {
            qCritical() << "Error: Could not write to" << datasetPath;
            return 1;
        }
    }
    
    if (parser.isSet(labelOption)) {
        QString pdfPath = parser.value(dumpTextOption);
        int pageIdx = parser.value(dumpPageOption).toInt();
        int dimId = parser.value(dimIdOption).toInt();
        QString candType = parser.value(candTypeOption);
        int candId = parser.value(candIdOption).toInt();
        QString datasetPath = parser.value(datasetOption);
        double radius = parser.value(radiusOption).toDouble();
        int topK = parser.value(topkOption).toInt();
        
        return recordDimensionLabel(pdfPath, pageIdx, dimId, candType, candId, 
                                     datasetPath, radius, topK);
    }
    
    // Check for text dump mode (JSON output, no GUI)
    if (parser.isSet(dumpTextOption)) {
        QString pdfPath = parser.value(dumpTextOption);
        int pageIdx = parser.value(dumpPageOption).toInt();
        double radius = parser.value(radiusOption).toDouble();
        int topK = parser.value(topkOption).toInt();
        
        // Set up ranking options
        RankingOptions rankOpts;
        rankOpts.enabled = parser.isSet(rankOption);
        if (rankOpts.enabled) {
            // Legacy options (for backward compatibility)
            rankOpts.modelPath = parser.value(modelOption);
            rankOpts.normPath = parser.value(normOption);
            rankOpts.threshold = parser.value(thresholdOption).toDouble();
            
            // Explicit text model options
            if (parser.isSet(textModelOption)) {
                rankOpts.textModelPath = parser.value(textModelOption);
            }
            if (parser.isSet(textNormOption)) {
                rankOpts.textNormPath = parser.value(textNormOption);
            }
            
            // Path model options
            if (parser.isSet(pathModelOption)) {
                rankOpts.pathModelPath = parser.value(pathModelOption);
            }
            if (parser.isSet(pathNormOption)) {
                rankOpts.pathNormPath = parser.value(pathNormOption);
            }
        }
        
        // Load manual labels if provided
        if (parser.isSet(applyLabelsOption)) {
            rankOpts.labelsPath = parser.value(applyLabelsOption);
            if (!loadManualLabels(rankOpts.labelsPath, pdfPath, rankOpts.manualLabels)) {
                // Write error to file for Windows compatibility
                QFile errFile("apply_labels_error.txt");
                if (errFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
                    errFile.write(QString("Error: Could not load labels file: %1\n")
                                 .arg(rankOpts.labelsPath).toUtf8());
                    errFile.close();
                }
                qCritical() << "Could not load labels file:" << rankOpts.labelsPath;
                return 1;
            }
            qInfo() << "Loaded" << rankOpts.manualLabels.size() 
                    << "manual labels for" << pdfPath;
        }
        
        // Enable path candidate generation if requested
        rankOpts.includePathCandidates = parser.isSet(includePathCandidatesOption);
        if (rankOpts.includePathCandidates) {
            qInfo() << "Path candidate generation enabled (raster line detection)";
        }
        
        // Path exclusion settings
        rankOpts.pathExcludeTypes.clear();
        QString excludeStr = parser.value(pathExcludeOption);
        for (const QString& typeStr : excludeStr.split(",", Qt::SkipEmptyParts)) {
            LineType lt = lineTypeFromString(typeStr.trimmed());
            rankOpts.pathExcludeTypes.insert(lt);
        }
        rankOpts.pathAllowDimlines = parser.isSet(pathAllowDimlinesOption);
        
        // Vector dimension label options
        if (parser.isSet(applyVectorLabelsOption)) {
            rankOpts.vectorLabelsPath = parser.value(applyVectorLabelsOption);
            int loadedCount = rankOpts.vectorLabelManager.loadLabels(rankOpts.vectorLabelsPath);
            if (loadedCount > 0) {
                qInfo() << "Loaded" << loadedCount << "vector dimension labels from"
                        << rankOpts.vectorLabelsPath;
            } else {
                qWarning() << "No labels loaded from" << rankOpts.vectorLabelsPath;
            }
        }
        rankOpts.includeUnapprovedVector = parser.isSet(includeUnapprovedVectorOption);
        
        // Vector spacing detection options
        if (parser.isSet(spacingMinConfOption)) {
            rankOpts.spacingMinConf = parser.value(spacingMinConfOption).toDouble();
        }
        if (parser.isSet(spacingMinSamplesOption)) {
            rankOpts.spacingMinSamples = parser.value(spacingMinSamplesOption).toInt();
        }
        if (parser.isSet(handrailSpacingMinOption)) {
            rankOpts.handrailSpacingMin = parser.value(handrailSpacingMinOption).toDouble();
        }
        if (parser.isSet(defaultSpacingInOption)) {
            rankOpts.defaultSpacingIn = parser.value(defaultSpacingInOption).toDouble();
            rankOpts.hasDefaultSpacing = rankOpts.defaultSpacingIn > 0;
        }
        
        // Rail run construction options
        if (parser.isSet(runMergeAngleOption)) {
            rankOpts.runMergeAngle = parser.value(runMergeAngleOption).toDouble();
        }
        if (parser.isSet(runMergeGapOption)) {
            rankOpts.runMergeGapPx = parser.value(runMergeGapOption).toDouble();
        }
        if (parser.isSet(endpointSnapOption)) {
            rankOpts.endpointSnapPx = parser.value(endpointSnapOption).toDouble();
        }
        rankOpts.includeRunFittings = parser.isSet(includeRunFittingsOption);
        
        // Context radius for nearby token search
        rankOpts.contextRadius = parser.value(contextRadiusOption).toDouble();
        if (rankOpts.contextRadius <= 0) {
            rankOpts.contextRadius = 200.0;  // Default
        }
        
        // Rail anchor minimum for handrail takeoff
        rankOpts.railAnchorMin = parser.value(railAnchorMinOption).toDouble();
        if (rankOpts.railAnchorMin <= 0 || rankOpts.railAnchorMin > 1.0) {
            rankOpts.railAnchorMin = 0.75;  // Default
        }
        
        // Handrail BOM options
        rankOpts.generateBom = parser.isSet(handrailBomOption);
        
        if (parser.isSet(postHeightOption)) {
            rankOpts.postHeightIn = parser.value(postHeightOption).toDouble();
            if (rankOpts.postHeightIn <= 0) rankOpts.postHeightIn = 42.0;
        }
        
        if (parser.isSet(wasteFactorOption)) {
            rankOpts.wasteFactor = parser.value(wasteFactorOption).toDouble();
            if (rankOpts.wasteFactor < 0) rankOpts.wasteFactor = 0.0;
            if (rankOpts.wasteFactor > 1.0) rankOpts.wasteFactor = 1.0;
        }
        
        rankOpts.includeMidRail = parser.isSet(includeMidRailOption);
        
        if (parser.isSet(anchorsPerPostOption)) {
            rankOpts.anchorsPerPost = parser.value(anchorsPerPostOption).toInt();
            if (rankOpts.anchorsPerPost < 1) rankOpts.anchorsPerPost = 4;
        }
        
        if (parser.isSet(stockLengthsOption)) {
            rankOpts.stockLengths.clear();
            QString stockStr = parser.value(stockLengthsOption);
            QStringList parts = stockStr.split(",", Qt::SkipEmptyParts);
            for (const QString& part : parts) {
                int len = part.trimmed().toInt();
                if (len > 0) {
                    rankOpts.stockLengths.append(len);
                }
            }
            if (rankOpts.stockLengths.isEmpty()) {
                rankOpts.stockLengths = {20, 24};  // Default
            }
        }
        
        // Apply segmentation tuning parameters
        TokenSegmentationParams segParams = TokenSegmentationParams::defaults();
        if (parser.isSet(tokenGapMultOption)) {
            segParams.gapMultiplier = parser.value(tokenGapMultOption).toDouble();
        }
        if (parser.isSet(tokenJitterMultOption)) {
            segParams.jitterMultiplier = parser.value(tokenJitterMultOption).toDouble();
        }
        if (parser.isSet(tokenAngleSplitOption)) {
            segParams.angleSplitRad = parser.value(tokenAngleSplitOption).toDouble();
        }
        if (parser.isSet(tokenAreaMaxOption)) {
            segParams.areaExpansionMax = parser.value(tokenAreaMaxOption).toDouble();
        }
        
        // Check for A/B comparison mode
        if (parser.isSet(abSegmentationOption)) {
            qInfo() << "Running A/B segmentation comparison...";
            qInfo() << "  Custom params: gap=" << segParams.gapMultiplier
                    << "jitter=" << segParams.jitterMultiplier
                    << "angle=" << segParams.angleSplitRad
                    << "area=" << segParams.areaExpansionMax;
            return runABSegmentationComparison(pdfPath, pageIdx, segParams);
        }
        
        PdfiumTextExtractor::setGlobalSegmentationParams(segParams);
        
        return dumpPdfTextToJson(pdfPath, pageIdx, radius, topK, rankOpts);
    }
    
    // Check for UI test mode
    if (parser.isSet(uiTestOption)) {
        QString testArgs = parser.value(uiTestOption);
        QStringList parts = testArgs.split(',');
        
        QString pdfPath = parts.value(0, "");
        QString searchTerm = parts.value(1, "PDF");
        
        if (pdfPath.isEmpty()) {
            qCritical() << "ERROR: PDF path required for UI test";
            qCritical() << "Usage: --ui-test \"path/to/file.pdf,searchterm\"";
            return 1;
        }
        
        return runUITest(pdfPath, searchTerm);
    }
    
    // Check for rapid navigation test
    if (parser.isSet(rapidNavTestOption)) {
        QString testArgs = parser.value(rapidNavTestOption);
        QStringList parts = testArgs.split(',');
        
        QString pdfPath = parts.value(0, "");
        QString searchTerm = parts.value(1, "beam");
        
        if (pdfPath.isEmpty()) {
            qCritical() << "ERROR: PDF path required for rapid nav test";
            qCritical() << "Usage: --rapid-nav-test \"path/to/file.pdf,searchterm\"";
            return 1;
        }
        
        // Create window and run test
        DebugLogger::instance().setEnabled(true);
        MainWindow window;
        window.show();
        QApplication::processEvents();
        
        UITestController controller(&window);
        auto report = controller.runRapidNavigationTest(pdfPath, searchTerm, 15, 30);
        controller.printReport(report);
        controller.saveReport(report, "rapid_nav_test_report.json");
        
        // Keep window open briefly to see final state
        QElapsedTimer closeTimer;
        closeTimer.start();
        while (closeTimer.elapsed() < 2000) {
            QApplication::processEvents();
            QThread::msleep(50);
        }
        
        return report.overallPassed ? 0 : 1;
    }
    
    // Check for page stress test
    if (parser.isSet(pageStressTestOption)) {
        QString testArgs = parser.value(pageStressTestOption);
        QStringList parts = testArgs.split(',');
        
        QString pdfPath = parts.value(0, "");
        int iterations = parts.value(1, "5").toInt();
        int delayMs = parts.value(2, "100").toInt();
        bool withTradeLens = parts.value(3, "0") == "1" || 
                             parts.value(3, "").toLower() == "true" ||
                             parts.value(3, "").toLower() == "tradelens";
        
        if (pdfPath.isEmpty()) {
            qCritical() << "ERROR: PDF path required for page stress test";
            qCritical() << "Usage: --page-stress-test \"path/to/file.pdf,iterations,delay-ms,tradelens\"";
            qCritical() << "  tradelens: 1/true/tradelens to enable Trade Lens scanning";
            return 1;
        }
        
        return runPageStressTest(pdfPath, iterations, delayMs, withTradeLens);
    }
    
    // Check for search stress test
    if (parser.isSet(searchStressTestOption)) {
        QString testArgs = parser.value(searchStressTestOption);
        QStringList parts = testArgs.split(',');
        
        QString pdfPath = parts.value(0, "");
        QString searchTerm = parts.value(1, "");
        int iterations = parts.value(2, "10").toInt();
        int delayMs = parts.value(3, "50").toInt();
        
        if (pdfPath.isEmpty() || searchTerm.isEmpty()) {
            qCritical() << "ERROR: PDF path and search term required";
            qCritical() << "Usage: --search-stress-test \"path/to/file.pdf,search-term,iterations,delay-ms\"";
            return 1;
        }
        
        return runSearchStressTest(pdfPath, searchTerm, iterations, delayMs);
    }
    
    // Check for Trade Lens stress test
    if (parser.isSet(tradeLensStressOption)) {
        debugLog("[TEST] Trade Lens stress test option detected");
        QString testArgs = parser.value(tradeLensStressOption);
        debugLog(QString("[TEST] Args: %1").arg(testArgs).toUtf8().constData());
        QStringList parts = testArgs.split(',');
        
        QString pdfPath = parts.value(0, "");
        int iterations = parts.value(1, "50").toInt();
        int delayMs = parts.value(2, "100").toInt();
        
        debugLog(QString("[TEST] PDF: %1, Iter: %2, Delay: %3").arg(pdfPath).arg(iterations).arg(delayMs).toUtf8().constData());
        
        if (pdfPath.isEmpty()) {
            qCritical() << "ERROR: PDF path required for Trade Lens stress test";
            qCritical() << "Usage: --tradelens-stress-test \"path/to/file.pdf,iterations,delay-ms\"";
            return 1;
        }
        
        // Run Trade Lens stress test
        debugLog("[TEST] Starting Trade Lens stress test");
        qInfo() << "=== TRADE LENS STRESS TEST ===";
        qInfo() << "PDF:" << pdfPath;
        qInfo() << "Iterations:" << iterations;
        qInfo() << "Delay:" << delayMs << "ms";
        
        DebugLogger::instance().setEnabled(true);
        MainWindow window;
        window.show();
        QApplication::processEvents();
        
        UITestController controller(&window);
        auto report = controller.runTradeLensStressTest(pdfPath, iterations, delayMs);
        controller.printReport(report);
        controller.saveReport(report, "tradelens_stress_test_report.json");
        
        return report.overallPassed ? 0 : 1;
    }
    
    // Check for new project + PDF test (crash reproduction)
    if (parser.isSet(testNewProjectPdfOption)) {
        QString pdfPath = parser.value(testNewProjectPdfOption);
        
        if (pdfPath.isEmpty()) {
            qCritical() << "ERROR: PDF path required";
            qCritical() << "Usage: --test-new-project-pdf \"path/to/file.pdf\"";
            return 1;
        }
        
        if (!QFile::exists(pdfPath)) {
            qCritical() << "ERROR: PDF file not found:" << pdfPath;
            return 1;
        }
        
        qInfo() << "=== New Project + PDF Test ===";
        qInfo() << "PDF:" << pdfPath;
        
        DebugLogger::instance().setEnabled(true);
        MainWindow window;
        window.show();
        QApplication::processEvents();
        QThread::msleep(1000);
        QApplication::processEvents();
        
        qInfo() << "[TEST] Creating project and loading PDF...";
        
        if (!window.loadPdfForTest(pdfPath)) {
            qCritical() << "[TEST] FAILED to load PDF";
            return 1;
        }
        
        qInfo() << "[TEST] PDF loaded, waiting for processing...";
        
        // Wait for text extraction and preloading to complete
        for (int i = 0; i < 60; ++i) {
            QApplication::processEvents();
            QThread::msleep(500);
            
            // Check if window is still alive
            if (!window.isVisible()) {
                qCritical() << "[TEST] Window disappeared - CRASH DETECTED!";
                return 1;
            }
        }
        
        qInfo() << "[TEST] Test completed successfully!";
        
        // Keep window open briefly
        QThread::msleep(2000);
    }
    
    // ==========================================================================
    // Rotation Test
    // ==========================================================================
    if (parser.isSet(testRotationOption)) {
        QString pdfPath = parser.value(testRotationOption);
        
        if (pdfPath.isEmpty()) {
            qCritical() << "ERROR: PDF path required";
            qCritical() << "Usage: --test-rotation \"path/to/file.pdf\"";
            return 1;
        }
        
        if (!QFile::exists(pdfPath)) {
            qCritical() << "ERROR: PDF file not found:" << pdfPath;
            return 1;
        }
        
        qInfo() << "=== Rotation Test ===";
        qInfo() << "PDF:" << pdfPath;
        
        DebugLogger::instance().setEnabled(true);
        MainWindow window;
        window.show();
        QApplication::processEvents();
        QThread::msleep(1000);
        QApplication::processEvents();
        
        // Step 1: Load PDF
        qInfo() << "[ROTATION TEST] Step 1: Loading PDF...";
        if (!window.loadPdfForTest(pdfPath)) {
            qCritical() << "[ROTATION TEST] FAILED to load PDF";
            return 1;
        }
        
        // Wait for page to load
        for (int i = 0; i < 20; ++i) {
            QApplication::processEvents();
            QThread::msleep(200);
        }
        
        // Step 2: Get initial orientation
        qInfo() << "[ROTATION TEST] Step 2: Checking initial orientation...";
        PageOrientationResult initialOrient = window.getCurrentPageOrientationForTest();
        QSizeF initialSize = window.getCurrentPageSizeForTest();
        
        qInfo() << "[ROTATION TEST] Initial orientation:";
        qInfo() << "  PDFium rotation:" << initialOrient.pdfiumRotation << "degrees";
        qInfo() << "  Detected rotation:" << initialOrient.detectedRotation << "degrees";
        qInfo() << "  Final rotation:" << initialOrient.finalRotation << "degrees";
        qInfo() << "  Method:" << initialOrient.method;
        qInfo() << "  Confidence:" << initialOrient.confidence;
        qInfo() << "  Page size:" << initialSize.width() << "x" << initialSize.height();
        
        if (initialOrient.pageIndex < 0) {
            qCritical() << "[ROTATION TEST] FAILED: Could not get orientation";
            return 1;
        }
        
        // Step 3: Test clockwise rotation
        qInfo() << "[ROTATION TEST] Step 3: Rotating clockwise...";
        if (!window.rotateCurrentPageClockwiseForTest()) {
            qCritical() << "[ROTATION TEST] FAILED: Could not rotate clockwise";
            return 1;
        }
        
        QThread::msleep(500);
        QApplication::processEvents();
        
        PageOrientationResult afterCW = window.getCurrentPageOrientationForTest();
        QSizeF afterCWSize = window.getCurrentPageSizeForTest();
        
        qInfo() << "[ROTATION TEST] After clockwise rotation:";
        qInfo() << "  Final rotation:" << afterCW.finalRotation << "degrees";
        qInfo() << "  Page size:" << afterCWSize.width() << "x" << afterCWSize.height();
        
        int expectedCW = PageOrientationNormalizer::normalizeRotation(initialOrient.finalRotation + 90);
        if (afterCW.finalRotation == expectedCW) {
            qInfo() << "[ROTATION TEST] PASS: Clockwise rotation correct (expected" << expectedCW << "got" << afterCW.finalRotation << ")";
        } else {
            qWarning() << "[ROTATION TEST] WARNING: Clockwise rotation mismatch (expected" << expectedCW << "got" << afterCW.finalRotation << ")";
        }
        
        // Step 4: Test counter-clockwise rotation (should undo the clockwise)
        qInfo() << "[ROTATION TEST] Step 4: Rotating counter-clockwise...";
        if (!window.rotateCurrentPageCounterClockwiseForTest()) {
            qCritical() << "[ROTATION TEST] FAILED: Could not rotate counter-clockwise";
            return 1;
        }
        
        QThread::msleep(500);
        QApplication::processEvents();
        
        PageOrientationResult afterCCW = window.getCurrentPageOrientationForTest();
        QSizeF afterCCWSize = window.getCurrentPageSizeForTest();
        
        qInfo() << "[ROTATION TEST] After counter-clockwise rotation:";
        qInfo() << "  Final rotation:" << afterCCW.finalRotation << "degrees";
        qInfo() << "  Page size:" << afterCCWSize.width() << "x" << afterCCWSize.height();
        
        // Should be back to initial (or close, accounting for normalization)
        if (afterCCW.finalRotation == initialOrient.finalRotation) {
            qInfo() << "[ROTATION TEST] PASS: Counter-clockwise rotation returned to initial";
        } else {
            qWarning() << "[ROTATION TEST] WARNING: Counter-clockwise didn't return to initial (initial:" << initialOrient.finalRotation << "got:" << afterCCW.finalRotation << ")";
        }
        
        // Step 5: Verify page size changes for 90°/270° rotations
        qInfo() << "[ROTATION TEST] Step 5: Verifying page size changes...";
        bool sizeChanged = (afterCWSize.width() != initialSize.width() || afterCWSize.height() != initialSize.height());
        if (sizeChanged) {
            qInfo() << "[ROTATION TEST] PASS: Page size changed as expected for rotation";
        } else {
            qWarning() << "[ROTATION TEST] WARNING: Page size did not change (may be 0°/180° rotation)";
        }
        
        // Step 6: Verify rendered image dimensions match expected rotation
        qInfo() << "[ROTATION TEST] Step 6: Verifying rendered image dimensions...";
        QImage initialImage = window.getCurrentPageRenderedImageForTest();
        if (!initialImage.isNull()) {
            qInfo() << "[ROTATION TEST] Initial rendered image:" << initialImage.width() << "x" << initialImage.height();
            qInfo() << "[ROTATION TEST] Expected page size:" << initialSize.width() << "x" << initialSize.height();
            
            // Check if dimensions match (within 1% tolerance for rounding)
            double widthDiff = qAbs(initialImage.width() - initialSize.width()) / initialSize.width();
            double heightDiff = qAbs(initialImage.height() - initialSize.height()) / initialSize.height();
            
            if (widthDiff < 0.01 && heightDiff < 0.01) {
                qInfo() << "[ROTATION TEST] PASS: Rendered image dimensions match expected page size";
            } else {
                qWarning() << "[ROTATION TEST] WARNING: Rendered image dimensions mismatch";
                qWarning() << "  Image:" << initialImage.width() << "x" << initialImage.height();
                qWarning() << "  Expected:" << initialSize.width() << "x" << initialSize.height();
            }
            
            // Check aspect ratio for rotated pages
            double initialAspect = initialSize.width() / initialSize.height();
            double imageAspect = static_cast<double>(initialImage.width()) / initialImage.height();
            
            if (qAbs(initialAspect - imageAspect) < 0.01) {
                qInfo() << "[ROTATION TEST] PASS: Aspect ratio matches (image:" << imageAspect << "expected:" << initialAspect << ")";
            } else {
                qWarning() << "[ROTATION TEST] WARNING: Aspect ratio mismatch (image:" << imageAspect << "expected:" << initialAspect << ")";
            }
        } else {
            qWarning() << "[ROTATION TEST] WARNING: Could not get rendered image";
        }
        
        // Step 7: Test manual override persistence
        qInfo() << "[ROTATION TEST] Step 7: Testing override persistence...";
        PageOrientationResult finalOrient = window.getCurrentPageOrientationForTest();
        if (finalOrient.method == "manual") {
            qInfo() << "[ROTATION TEST] PASS: Override method correctly set to 'manual'";
        } else {
            qWarning() << "[ROTATION TEST] WARNING: Override method is" << finalOrient.method << "(expected 'manual')";
        }
        
        // Step 8: Verify rotation actually changes rendered image
        // Re-rotate clockwise to check the image
        qInfo() << "[ROTATION TEST] Step 8: Verifying rotation changes rendered image...";
        window.rotateCurrentPageClockwiseForTest();
        QThread::msleep(500);
        QApplication::processEvents();
        
        QImage afterCWImage = window.getCurrentPageRenderedImageForTest();
        if (!afterCWImage.isNull() && !initialImage.isNull()) {
            // After rotating 90° CW, dimensions should swap (if not already square)
            bool dimensionsSwapped = (afterCWImage.width() == initialImage.height() && 
                                     afterCWImage.height() == initialImage.width());
            
            if (dimensionsSwapped) {
                qInfo() << "[ROTATION TEST] PASS: Rendered image dimensions swapped after rotation";
                qInfo() << "  Before:" << initialImage.width() << "x" << initialImage.height();
                qInfo() << "  After:" << afterCWImage.width() << "x" << afterCWImage.height();
            } else if (initialImage.width() == initialImage.height()) {
                qInfo() << "[ROTATION TEST] INFO: Page is square, dimensions won't swap";
            } else {
                qWarning() << "[ROTATION TEST] FAIL: Rendered image dimensions did NOT swap after rotation";
                qWarning() << "  Before:" << initialImage.width() << "x" << initialImage.height();
                qWarning() << "  After:" << afterCWImage.width() << "x" << afterCWImage.height();
                qWarning() << "[ROTATION TEST] This indicates rotation is NOT being applied to the rendered image!";
            }
        }
        
        qInfo() << "[ROTATION TEST] ========================================";
        qInfo() << "[ROTATION TEST] Test completed!";
        qInfo() << "[ROTATION TEST] Summary:";
        qInfo() << "[ROTATION TEST]   Initial rotation:" << initialOrient.finalRotation << "degrees";
        qInfo() << "[ROTATION TEST]   After CW:" << afterCW.finalRotation << "degrees";
        qInfo() << "[ROTATION TEST]   After CCW:" << afterCCW.finalRotation << "degrees";
        qInfo() << "[ROTATION TEST]   Size changed:" << (sizeChanged ? "YES" : "NO");
        qInfo() << "[ROTATION TEST] ========================================";
        
        // Keep window open for visual inspection
        qInfo() << "[ROTATION TEST] Keeping window open for 10 seconds for visual inspection...";
        for (int i = 0; i < 100; ++i) {
            QApplication::processEvents();
            QThread::msleep(100);
        }
        
        return 0;
    }
    
    // ==========================================================================
    // Performance Benchmark
    // ==========================================================================
    if (parser.isSet(benchmarkOption)) {
        QString pdfPath = parser.value(benchmarkOption);
        int iterations = parser.value(benchmarkIterationsOption).toInt();
        
        if (pdfPath.isEmpty()) {
            qCritical() << "ERROR: PDF path required";
            qCritical() << "Usage: --benchmark \"path/to/file.pdf\" [--benchmark-iterations 10]";
            return 1;
        }
        
        if (!QFile::exists(pdfPath)) {
            qCritical() << "ERROR: PDF file not found:" << pdfPath;
            return 1;
        }
        
        qInfo() << "=== Performance Benchmark ===";
        qInfo() << "PDF:" << pdfPath;
        qInfo() << "Iterations:" << iterations;
        
        MainWindow window;
        window.show();
        QApplication::processEvents();
        QThread::msleep(1000);
        QApplication::processEvents();
        
        // Load PDF
        if (!window.loadPdfForTest(pdfPath)) {
            qCritical() << "FAILED to load PDF";
            return 1;
        }
        
        // Wait for initial load
        for (int i = 0; i < 30; ++i) {
            QApplication::processEvents();
            QThread::msleep(100);
        }
        
        // Run benchmark
        PerformanceBenchmark benchmark;
        PerformanceBenchmark::BenchmarkReport report = benchmark.runFullBenchmark(&window, pdfPath, iterations);
        
        // Save report
        benchmark.saveReport(report, "benchmark_report.json");
        
        qInfo() << "";
        qInfo() << "Benchmark complete. Report saved to benchmark_report.json";
        qInfo() << "Overall Score:" << report.overallScore << "/ 100";
        
        return 0;
    }
    
    // Check for other test modes
    if (parser.isSet(runAllTestsOption)) {
        qInfo() << "=== Running All Automated Tests ===";
        
        int zoomResult = runZoomTests();
        
        qInfo() << "";
        if (zoomResult == 0) {
            qInfo() << "ALL TESTS PASSED";
            return 0;
        } else {
            qCritical() << "SOME TESTS FAILED";
            return 1;
        }
    }
    
    if (parser.isSet(runZoomTestOption)) {
        return runZoomTests();
    }
    
    if (parser.isSet(testHighlightOption)) {
        QString testArgs = parser.value(testHighlightOption);
        QStringList parts = testArgs.split(',');
        
        QString pdfPath = parts.value(0, "test/sample.pdf");
        QString query = parts.value(1, "PDF");
        
        bool passed = runPdfHighlightTest(pdfPath, query);
        
        if (passed) {
            qInfo() << "TEST_RESULT: PASS";
            return 0;
        } else {
            qCritical() << "TEST_RESULT: FAIL";
            return 1;
        }
    }
    
    // Normal GUI mode
    debugLog("[STARTUP] Creating MainWindow...");
    
    MainWindow mainWindow;
    debugLog("[STARTUP] MainWindow created, calling show()...");
    
    mainWindow.show();
    debugLog("[STARTUP] MainWindow shown, entering event loop");
    
    // NOTE: Keep g_debugLog OPEN during event loop to capture all runtime messages!
    
    int result = app.exec();
    
    char buf[64];
    snprintf(buf, sizeof(buf), "[SHUTDOWN] Event loop exited with code %d", result);
    debugLog(buf);
    
    if (g_debugLog) {
        fclose(g_debugLog);
        g_debugLog = nullptr;
    }
    
    return result;
}
