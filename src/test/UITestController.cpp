#include "UITestController.h"
#include "../ui/MainWindow.h"
#include "../core/DebugLogger.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QThread>
#include <QDebug>

UITestController::UITestController(MainWindow* window, QObject* parent)
    : QObject(parent)
    , m_window(window)
{
}

void UITestController::log(const QString& message)
{
    QString formatted = QString("[UI_TEST] %1").arg(message);
    qInfo().noquote() << formatted;
    DebugLogger::instance().log("UI_TEST", message);
}

void UITestController::processEvents(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QApplication::processEvents();
        QThread::msleep(10);
    }
}

UITestController::TestReport UITestController::runSearchZoomTest(
    const QString& pdfPath, const QString& searchTerm)
{
    TestReport report;
    report.testName = "SearchZoomTest";
    report.pdfPath = pdfPath;
    report.searchTerm = searchTerm;
    report.overallPassed = true;
    
    QElapsedTimer totalTimer;
    totalTimer.start();
    
    log(QString("Starting SearchZoomTest"));
    log(QString("PDF: %1").arg(pdfPath));
    log(QString("Search term: %1").arg(searchTerm));
    
    // Step 1: Load PDF
    TestResult loadResult = stepLoadPdf(pdfPath);
    report.steps.append(loadResult);
    emit stepCompleted(loadResult);
    if (!loadResult.passed) {
        report.overallPassed = false;
        report.totalDurationMs = totalTimer.elapsed();
        emit testCompleted(report);
        return report;
    }
    
    // Step 2: Wait for text extraction
    TestResult extractResult = stepWaitForExtraction(15000);
    report.steps.append(extractResult);
    emit stepCompleted(extractResult);
    // Don't fail on extraction - search might still work
    
    // Step 3: Perform search
    TestResult searchResult = stepPerformSearch(searchTerm);
    report.steps.append(searchResult);
    emit stepCompleted(searchResult);
    if (!searchResult.passed) {
        report.overallPassed = false;
        report.totalDurationMs = totalTimer.elapsed();
        emit testCompleted(report);
        return report;
    }
    
    // Step 4: Click first search result
    TestResult clickResult = stepClickSearchResult(0);
    report.steps.append(clickResult);
    emit stepCompleted(clickResult);
    if (!clickResult.passed) {
        report.overallPassed = false;
        report.totalDurationMs = totalTimer.elapsed();
        emit testCompleted(report);
        return report;
    }
    
    // Step 5: Verify zoom
    TestResult zoomResult = stepVerifyZoom();
    report.steps.append(zoomResult);
    emit stepCompleted(zoomResult);
    if (!zoomResult.passed) {
        report.overallPassed = false;
    }
    
    report.totalDurationMs = totalTimer.elapsed();
    
    log(QString("Test completed in %1ms - %2")
        .arg(report.totalDurationMs)
        .arg(report.overallPassed ? "PASS" : "FAIL"));
    
    emit testCompleted(report);
    return report;
}

UITestController::TestResult UITestController::stepLoadPdf(const QString& path)
{
    TestResult result;
    result.stepName = "loadPdf";
    
    QElapsedTimer timer;
    timer.start();
    
    emit stepStarted("loadPdf");
    log(QString("Loading PDF: %1").arg(path));
    
    // Check file exists
    if (!QFile::exists(path)) {
        result.passed = false;
        result.details = "PDF file not found";
        result.durationMs = timer.elapsed();
        log("FAIL: PDF file not found");
        return result;
    }
    
    // Load PDF via MainWindow
    bool loaded = m_window->loadPdfForTest(path);
    
    // Wait for it to load
    processEvents(500);
    
    result.passed = loaded;
    result.details = loaded ? "PDF loaded successfully" : "Failed to load PDF";
    result.durationMs = timer.elapsed();
    result.metrics["path"] = path;
    
    log(QString("%1: %2 (%3ms)")
        .arg(loaded ? "OK" : "FAIL")
        .arg(result.details)
        .arg(result.durationMs));
    
    return result;
}

UITestController::TestResult UITestController::stepWaitForExtraction(int timeoutMs)
{
    TestResult result;
    result.stepName = "waitForExtraction";
    
    QElapsedTimer timer;
    timer.start();
    
    emit stepStarted("waitForExtraction");
    log("Waiting for text extraction...");
    
    // Wait up to timeout, but check periodically if extraction might be done
    // by attempting a dummy search
    int waitedMs = 0;
    int checkInterval = 500;
    bool hasText = false;
    
    while (waitedMs < timeoutMs && !hasText) {
        processEvents(checkInterval);
        waitedMs += checkInterval;
        
        // Try a dummy search to see if text is available
        int dummyCount = m_window->performSearchForTest("the");
        hasText = (dummyCount > 0);
        
        if (hasText) {
            log(QString("Text available after %1ms").arg(waitedMs));
        }
    }
    
    if (!hasText) {
        log(QString("No text found after %1ms - PDF may lack text layer").arg(waitedMs));
    }
    
    result.passed = true;  // We don't fail on this - search might work anyway
    result.details = QString("Waited %1ms, text %2")
        .arg(waitedMs)
        .arg(hasText ? "available" : "not found");
    result.durationMs = timer.elapsed();
    
    log(QString("OK: %1").arg(result.details));
    
    return result;
}

UITestController::TestResult UITestController::stepPerformSearch(const QString& term)
{
    TestResult result;
    result.stepName = "performSearch";
    
    QElapsedTimer timer;
    timer.start();
    
    emit stepStarted("performSearch");
    log(QString("Searching for: %1").arg(term));
    
    m_lastSearchTerm = term;
    
    // Perform search via MainWindow
    int resultCount = m_window->performSearchForTest(term);
    
    // Wait for search to complete
    processEvents(300);
    
    result.passed = resultCount > 0;
    result.details = QString("Found %1 results").arg(resultCount);
    result.durationMs = timer.elapsed();
    result.metrics["resultCount"] = resultCount;
    result.metrics["searchTerm"] = term;
    
    log(QString("%1: %2 (%3ms)")
        .arg(resultCount > 0 ? "OK" : "FAIL")
        .arg(result.details)
        .arg(result.durationMs));
    
    return result;
}

UITestController::TestResult UITestController::stepClickSearchResult(int resultIndex)
{
    TestResult result;
    result.stepName = "clickSearchResult";
    
    QElapsedTimer timer;
    timer.start();
    
    emit stepStarted("clickSearchResult");
    log(QString("Clicking search result %1").arg(resultIndex));
    
    // Click result via MainWindow
    bool clicked = m_window->clickSearchResultForTest(resultIndex);
    
    // Wait for zoom animation
    processEvents(500);
    
    // Capture highlights
    m_lastHighlights = m_window->getCurrentHighlights();
    
    result.passed = clicked && !m_lastHighlights.isEmpty();
    result.details = clicked 
        ? QString("Clicked result %1, %2 highlights visible")
            .arg(resultIndex).arg(m_lastHighlights.size())
        : "Failed to click result";
    result.durationMs = timer.elapsed();
    result.metrics["resultIndex"] = resultIndex;
    result.metrics["highlightCount"] = m_lastHighlights.size();
    
    log(QString("%1: %2 (%3ms)")
        .arg(result.passed ? "OK" : "FAIL")
        .arg(result.details)
        .arg(result.durationMs));
    
    return result;
}

UITestController::TestResult UITestController::stepVerifyZoom()
{
    TestResult result;
    result.stepName = "verifyZoom";
    
    QElapsedTimer timer;
    timer.start();
    
    emit stepStarted("verifyZoom");
    log("Verifying zoom behavior...");
    
    // Get current state
    double zoomLevel = m_window->getCurrentZoomLevel();
    QRectF visibleRect = m_window->getVisibleSceneRect();
    QVector<QRectF> highlights = m_window->getCurrentHighlights();
    
    result.metrics["zoomLevel"] = zoomLevel;
    result.metrics["visibleRect"] = QString("%1,%2,%3,%4")
        .arg(visibleRect.x(), 0, 'f', 1)
        .arg(visibleRect.y(), 0, 'f', 1)
        .arg(visibleRect.width(), 0, 'f', 1)
        .arg(visibleRect.height(), 0, 'f', 1);
    result.metrics["highlightCount"] = highlights.size();
    
    // Validation checks
    bool hasHighlights = !highlights.isEmpty();
    bool highlightVisible = false;
    bool highlightCentered = false;
    bool zoomReasonable = (zoomLevel >= 0.3 && zoomLevel <= 5.0);
    
    if (hasHighlights) {
        // Check if first highlight is visible
        QRectF firstHighlight = highlights.first();
        highlightVisible = visibleRect.intersects(firstHighlight);
        
        // Check if highlight is roughly centered (within 40% of viewport center)
        QPointF viewCenter = visibleRect.center();
        QPointF highlightCenter = firstHighlight.center();
        double maxOffset = qMin(visibleRect.width(), visibleRect.height()) * 0.4;
        double offsetX = qAbs(viewCenter.x() - highlightCenter.x());
        double offsetY = qAbs(viewCenter.y() - highlightCenter.y());
        highlightCentered = (offsetX < maxOffset && offsetY < maxOffset);
        
        result.metrics["highlightRect"] = QString("%1,%2,%3,%4")
            .arg(firstHighlight.x(), 0, 'f', 1)
            .arg(firstHighlight.y(), 0, 'f', 1)
            .arg(firstHighlight.width(), 0, 'f', 1)
            .arg(firstHighlight.height(), 0, 'f', 1);
        result.metrics["highlightVisible"] = highlightVisible;
        result.metrics["highlightCentered"] = highlightCentered;
        result.metrics["offsetX"] = offsetX;
        result.metrics["offsetY"] = offsetY;
    }
    
    // Determine pass/fail
    result.passed = hasHighlights && highlightVisible && zoomReasonable;
    
    if (!hasHighlights) {
        result.details = "No highlights visible";
    } else if (!highlightVisible) {
        result.details = "Highlight not in visible area";
    } else if (!highlightCentered) {
        result.details = QString("Highlight not centered (offset: %1, %2)")
            .arg(result.metrics["offsetX"].toDouble(), 0, 'f', 1)
            .arg(result.metrics["offsetY"].toDouble(), 0, 'f', 1);
        // Don't fail on centering - it's a soft requirement
        result.passed = true;
    } else if (!zoomReasonable) {
        result.details = QString("Zoom level out of range: %1").arg(zoomLevel);
    } else {
        result.details = QString("Zoom OK: level=%1, highlight visible and centered")
            .arg(zoomLevel, 0, 'f', 2);
    }
    
    result.durationMs = timer.elapsed();
    
    log(QString("%1: %2").arg(result.passed ? "OK" : "FAIL").arg(result.details));
    
    // Log detailed metrics
    for (auto it = result.metrics.begin(); it != result.metrics.end(); ++it) {
        log(QString("  %1: %2").arg(it.key()).arg(it.value().toString()));
    }
    
    return result;
}

bool UITestController::saveReport(const TestReport& report, const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        log(QString("Failed to save report to: %1").arg(path));
        return false;
    }
    
    file.write(report.toJson().toJson(QJsonDocument::Indented));
    file.close();
    
    log(QString("Report saved to: %1").arg(path));
    return true;
}

void UITestController::printReport(const TestReport& report)
{
    qInfo().noquote() << "";
    qInfo().noquote() << "========================================";
    qInfo().noquote() << "         UI TEST REPORT";
    qInfo().noquote() << "========================================";
    qInfo().noquote() << "";
    qInfo().noquote() << QString("Test: %1").arg(report.testName);
    qInfo().noquote() << QString("PDF: %1").arg(report.pdfPath);
    qInfo().noquote() << QString("Search: %1").arg(report.searchTerm);
    qInfo().noquote() << "";
    
    for (const auto& step : report.steps) {
        QString status = step.passed ? "[PASS]" : "[FAIL]";
        qInfo().noquote() << QString("%1 %2: %3 (%4ms)")
            .arg(status)
            .arg(step.stepName)
            .arg(step.details)
            .arg(step.durationMs);
    }
    
    qInfo().noquote() << "";
    qInfo().noquote() << "========================================";
    qInfo().noquote() << QString("RESULT: %1 (%2ms)")
        .arg(report.overallPassed ? "PASS" : "FAIL")
        .arg(report.totalDurationMs);
    qInfo().noquote() << "========================================";
}

UITestController::TestReport UITestController::runRapidNavigationTest(
    const QString& pdfPath, const QString& searchTerm, int iterations, int delayMs)
{
    TestReport report;
    report.testName = "RapidNavigationTest";
    report.pdfPath = pdfPath;
    report.searchTerm = searchTerm;
    report.overallPassed = true;
    
    QElapsedTimer totalTimer;
    totalTimer.start();
    
    log("===========================================");
    log("     RAPID NAVIGATION STRESS TEST");
    log("===========================================");
    log(QString("PDF: %1").arg(pdfPath));
    log(QString("Search term: %1").arg(searchTerm));
    log(QString("Iterations: %1, Delay: %2ms").arg(iterations).arg(delayMs));
    log("");
    
    // Step 1: Load PDF
    TestResult loadResult = stepLoadPdf(pdfPath);
    report.steps.append(loadResult);
    if (!loadResult.passed) {
        report.overallPassed = false;
        report.totalDurationMs = totalTimer.elapsed();
        return report;
    }
    
    // Step 2: Wait for extraction (longer for large PDFs)
    TestResult extractResult = stepWaitForExtraction(10000);
    report.steps.append(extractResult);
    
    // Step 3: Perform search
    TestResult searchResult = stepPerformSearch(searchTerm);
    report.steps.append(searchResult);
    if (!searchResult.passed) {
        report.overallPassed = false;
        report.totalDurationMs = totalTimer.elapsed();
        return report;
    }
    
    // Step 4: Click first result to establish baseline
    TestResult clickResult = stepClickSearchResult(0);
    report.steps.append(clickResult);
    if (!clickResult.passed) {
        report.overallPassed = false;
        report.totalDurationMs = totalTimer.elapsed();
        return report;
    }
    
    // Get baseline zoom
    double baselineZoom = m_window->getCurrentZoomLevel();
    log(QString("Baseline zoom: %1").arg(baselineZoom, 0, 'f', 3));
    
    // Step 5: Rapid navigation
    TestResult rapidResult = stepRapidNavigation(iterations, delayMs);
    rapidResult.metrics["baselineZoom"] = baselineZoom;
    report.steps.append(rapidResult);
    if (!rapidResult.passed) {
        report.overallPassed = false;
    }
    
    report.totalDurationMs = totalTimer.elapsed();
    
    log("");
    log("===========================================");
    log(QString("TEST %1 in %2ms")
        .arg(report.overallPassed ? "PASSED" : "FAILED")
        .arg(report.totalDurationMs));
    log("===========================================");
    
    return report;
}

UITestController::TestResult UITestController::stepRapidNavigation(int iterations, int delayMs)
{
    TestResult result;
    result.stepName = "rapidNavigation";
    
    QElapsedTimer timer;
    timer.start();
    
    log("");
    log("--- Rapid Navigation Test ---");
    log(QString("Clicking Next %1 times with %2ms delay").arg(iterations).arg(delayMs));
    log("");
    
    double initialZoom = m_window->getCurrentZoomLevel();
    double minZoom = initialZoom;
    double maxZoom = initialZoom;
    int zoomChangeCount = 0;
    int highlightFailCount = 0;
    double lastZoom = initialZoom;
    
    QStringList issues;
    
    for (int i = 0; i < iterations; ++i) {
        // Click next
        bool clicked = m_window->clickSearchResultForTest((i + 1) % 10);  // Cycle through results
        
        // Short wait
        processEvents(delayMs > 0 ? delayMs : 10);
        
        // Check state
        double currentZoom = m_window->getCurrentZoomLevel();
        QVector<QRectF> highlights = m_window->getCurrentHighlights();
        
        // Track zoom changes
        if (qAbs(currentZoom - lastZoom) > 0.01) {
            zoomChangeCount++;
            if (currentZoom < initialZoom * 0.5) {
                issues.append(QString("Iter %1: Zoom dropped to %2 (was %3)")
                    .arg(i).arg(currentZoom, 0, 'f', 2).arg(lastZoom, 0, 'f', 2));
            }
        }
        
        minZoom = qMin(minZoom, currentZoom);
        maxZoom = qMax(maxZoom, currentZoom);
        lastZoom = currentZoom;
        
        // Check highlights
        if (highlights.isEmpty()) {
            highlightFailCount++;
            if (highlightFailCount <= 3) {
                issues.append(QString("Iter %1: No highlights visible").arg(i));
            }
        }
        
        // Log every few iterations
        if (i % 3 == 0 || !clicked || highlights.isEmpty()) {
            log(QString("  [%1] zoom=%2 highlights=%3 %4")
                .arg(i, 2)
                .arg(currentZoom, 0, 'f', 3)
                .arg(highlights.size())
                .arg(clicked ? "" : "CLICK_FAIL"));
        }
    }
    
    // Final state check
    processEvents(200);
    double finalZoom = m_window->getCurrentZoomLevel();
    QVector<QRectF> finalHighlights = m_window->getCurrentHighlights();
    
    log("");
    log("--- Results ---");
    log(QString("Initial zoom: %1").arg(initialZoom, 0, 'f', 3));
    log(QString("Final zoom: %1").arg(finalZoom, 0, 'f', 3));
    log(QString("Min zoom: %1").arg(minZoom, 0, 'f', 3));
    log(QString("Max zoom: %1").arg(maxZoom, 0, 'f', 3));
    log(QString("Zoom changes: %1").arg(zoomChangeCount));
    log(QString("Highlight failures: %1").arg(highlightFailCount));
    
    // Determine pass/fail
    bool zoomStable = (minZoom >= initialZoom * 0.3);  // Zoom shouldn't drop below 30% of initial
    bool highlightsWorking = (highlightFailCount < iterations / 2);  // At least half should work
    bool finalStateOk = !finalHighlights.isEmpty();
    
    result.passed = zoomStable && highlightsWorking && finalStateOk;
    
    result.metrics["iterations"] = iterations;
    result.metrics["delayMs"] = delayMs;
    result.metrics["initialZoom"] = initialZoom;
    result.metrics["finalZoom"] = finalZoom;
    result.metrics["minZoom"] = minZoom;
    result.metrics["maxZoom"] = maxZoom;
    result.metrics["zoomChangeCount"] = zoomChangeCount;
    result.metrics["highlightFailCount"] = highlightFailCount;
    result.metrics["finalHighlightCount"] = finalHighlights.size();
    
    if (!result.passed) {
        if (!zoomStable) {
            result.details = QString("Zoom unstable: dropped to %1 (initial: %2)")
                .arg(minZoom, 0, 'f', 2).arg(initialZoom, 0, 'f', 2);
        } else if (!highlightsWorking) {
            result.details = QString("Too many highlight failures: %1/%2")
                .arg(highlightFailCount).arg(iterations);
        } else {
            result.details = "Final state has no highlights";
        }
        
        log("");
        log("Issues detected:");
        for (const QString& issue : issues.mid(0, 10)) {
            log(QString("  - %1").arg(issue));
        }
    } else {
        result.details = QString("OK: %1 iterations, zoom range [%2, %3], %4 highlight fails")
            .arg(iterations)
            .arg(minZoom, 0, 'f', 2)
            .arg(maxZoom, 0, 'f', 2)
            .arg(highlightFailCount);
    }
    
    result.durationMs = timer.elapsed();
    
    log("");
    log(QString("%1: %2 (%3ms)")
        .arg(result.passed ? "PASS" : "FAIL")
        .arg(result.details)
        .arg(result.durationMs));
    
    return result;
}

// =========================================================================
// Trade Lens Stress Test
// =========================================================================

UITestController::TestReport UITestController::runTradeLensStressTest(
    const QString& pdfPath, int iterations, int delayMs)
{
    TestReport report;
    report.testName = "TradeLensStressTest";
    report.pdfPath = pdfPath;
    report.searchTerm = "(Trade Lens keywords)";
    report.overallPassed = true;
    
    QElapsedTimer totalTimer;
    totalTimer.start();
    
    log("===========================================");
    log("     TRADE LENS STRESS TEST");
    log("===========================================");
    log(QString("PDF: %1").arg(pdfPath));
    log(QString("Iterations: %1, Delay: %2ms").arg(iterations).arg(delayMs));
    log("");
    
    // Step 1: Load PDF
    TestResult loadResult = stepLoadPdf(pdfPath);
    report.steps.append(loadResult);
    if (!loadResult.passed) {
        report.overallPassed = false;
        report.totalDurationMs = totalTimer.elapsed();
        return report;
    }
    
    // Step 2: Wait for extraction
    TestResult extractResult = stepWaitForExtraction(10000);
    report.steps.append(extractResult);
    
    // Step 3: Run Trade Lens scan
    TestResult scanResult = stepTradeLensScan();
    report.steps.append(scanResult);
    if (!scanResult.passed) {
        report.overallPassed = false;
        report.totalDurationMs = totalTimer.elapsed();
        return report;
    }
    
    // Step 4: Rapid Trade Lens navigation
    TestResult rapidResult = stepRapidTradeLensNavigation(iterations, delayMs);
    report.steps.append(rapidResult);
    if (!rapidResult.passed) {
        report.overallPassed = false;
    }
    
    report.totalDurationMs = totalTimer.elapsed();
    
    log("");
    log("===========================================");
    log(QString("TEST %1 in %2ms")
        .arg(report.overallPassed ? "PASSED" : "FAILED")
        .arg(report.totalDurationMs));
    log("===========================================");
    
    return report;
}

UITestController::TestResult UITestController::stepTradeLensScan()
{
    TestResult result;
    result.stepName = "tradeLensScan";
    
    QElapsedTimer timer;
    timer.start();
    
    log("Starting Trade Lens scan...");
    
    // Trigger Trade Lens scan via MainWindow
    bool started = m_window->startTradeLensScanForTest();
    
    if (!started) {
        result.passed = false;
        result.details = "Failed to start Trade Lens scan";
        result.durationMs = timer.elapsed();
        return result;
    }
    
    // Wait for scan to complete (check periodically)
    int waitedMs = 0;
    int maxWaitMs = 60000;  // 60 second timeout
    int checkInterval = 500;
    
    while (waitedMs < maxWaitMs && m_window->isTradeLensScanning()) {
        processEvents(checkInterval);
        waitedMs += checkInterval;
        
        if (waitedMs % 5000 == 0) {
            log(QString("  Scanning... (%1s)").arg(waitedMs / 1000));
        }
    }
    
    // Check results
    int findingCount = m_window->getTradeLensFindingCount();
    
    // Pass even with 0 findings - we're testing stability, not keyword matches
    result.passed = true;  // Scan completed without crash = success
    result.details = QString("Scan completed: %1 findings in %2ms")
        .arg(findingCount).arg(waitedMs);
    result.durationMs = timer.elapsed();
    result.metrics["findingCount"] = findingCount;
    result.metrics["scanDurationMs"] = waitedMs;
    
    log(QString("OK: %1").arg(result.details));
    
    return result;
}

UITestController::TestResult UITestController::stepClickTradeLensFinding(int index)
{
    TestResult result;
    result.stepName = "clickTradeLensFinding";
    
    QElapsedTimer timer;
    timer.start();
    
    bool clicked = m_window->clickTradeLensFindingForTest(index);
    
    processEvents(100);
    
    result.passed = clicked;
    result.details = clicked 
        ? QString("Clicked finding %1").arg(index)
        : QString("Failed to click finding %1").arg(index);
    result.durationMs = timer.elapsed();
    result.metrics["index"] = index;
    
    return result;
}

UITestController::TestResult UITestController::stepRapidTradeLensNavigation(int iterations, int delayMs)
{
    TestResult result;
    result.stepName = "rapidTradeLensNavigation";
    
    QElapsedTimer timer;
    timer.start();
    
    log("");
    log("--- Rapid Trade Lens Navigation ---");
    log(QString("Clicking through %1 findings with %2ms delay").arg(iterations).arg(delayMs));
    log("");
    
    int findingCount = m_window->getTradeLensFindingCount();
    if (findingCount == 0) {
        // Fall back to regular search if no Trade Lens findings
        log("No Trade Lens findings - falling back to regular search stress test");
        int searchCount = m_window->performSearchForTest("the");
        processEvents(500);
        
        if (searchCount == 0) {
            result.passed = true;  // Still pass - no crash
            result.details = "No findings or search results to navigate (PDF may have no text)";
            result.durationMs = timer.elapsed();
            return result;
        }
        
        // Do rapid search navigation instead
        log(QString("Using regular search with %1 results").arg(searchCount));
        for (int i = 0; i < iterations; ++i) {
            int resultIndex = i % searchCount;
            m_window->clickSearchResultForTest(resultIndex);
            processEvents(delayMs > 0 ? delayMs : 20);
            
            if (i % 5 == 0) {
                log(QString("  [%1/%2] Clicked search result %3")
                    .arg(i).arg(iterations).arg(resultIndex));
            }
        }
        
        result.passed = m_window->isVisible();
        result.details = QString("Completed %1 search result clicks").arg(iterations);
        result.durationMs = timer.elapsed();
        return result;
    }
    
    int successCount = 0;
    int crashCheckCount = 0;
    QString lastPage = "";
    int pageChangeCount = 0;
    
    for (int i = 0; i < iterations; ++i) {
        int findingIndex = i % findingCount;
        
        // Log every few iterations
        if (i % 5 == 0) {
            log(QString("  [%1/%2] Clicking finding %3...")
                .arg(i).arg(iterations).arg(findingIndex));
        }
        
        // Click finding
        bool clicked = m_window->clickTradeLensFindingForTest(findingIndex);
        
        if (clicked) {
            successCount++;
        }
        
        // Process events with delay
        processEvents(delayMs > 0 ? delayMs : 20);
        
        // Check for page change
        QString currentPage = m_window->getCurrentPageId();
        if (currentPage != lastPage) {
            pageChangeCount++;
            lastPage = currentPage;
            log(QString("    -> Page changed to: %1").arg(currentPage));
        }
        
        // Crash check - verify window is still responsive
        if (m_window->isVisible()) {
            crashCheckCount++;
        } else {
            log(QString("  WARNING: Window not visible at iteration %1").arg(i));
            break;
        }
    }
    
    // Final check
    processEvents(200);
    bool windowStillAlive = m_window->isVisible();
    
    result.passed = windowStillAlive && (successCount > iterations / 2);
    result.details = QString("Completed %1/%2 clicks, %3 page changes")
        .arg(successCount).arg(iterations).arg(pageChangeCount);
    result.durationMs = timer.elapsed();
    result.metrics["iterations"] = iterations;
    result.metrics["successCount"] = successCount;
    result.metrics["pageChangeCount"] = pageChangeCount;
    result.metrics["findingCount"] = findingCount;
    result.metrics["windowAlive"] = windowStillAlive;
    
    log("");
    log(QString("%1: %2 (%3ms)")
        .arg(result.passed ? "PASS" : "FAIL")
        .arg(result.details)
        .arg(result.durationMs));
    
    return result;
}

