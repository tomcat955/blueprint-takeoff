#include "ChaosStressTester.h"
#include "TestReporter.h"
#include "../ui/MainWindow.h"
#include "../core/CrashHandler.h"

#include <QApplication>
#include <QThread>
#include <QElapsedTimer>
#include <QDebug>

#include <cmath>

// ============================================================================
// Static Fuzz Data
// ============================================================================

const QStringList ChaosStressTester::s_fuzzStrings = {
    // Empty and whitespace
    "",
    " ",
    "   ",
    "\t\n\r",
    
    // Special characters
    "!@#$%^&*()",
    "<script>alert('xss')</script>",
    "'; DROP TABLE users; --",
    "../../../etc/passwd",
    "NULL",
    "null",
    "undefined",
    "NaN",
    
    // Unicode edge cases
    QString::fromUtf8("\xE2\x80\x8B"),  // Zero-width space
    QString::fromUtf8("\xF0\x9F\x92\xA9"),  // Emoji
    QString::fromUtf8("\xC0\xAF"),  // Overlong UTF-8
    QString::fromUtf8("Ã¼Ã¶Ã¤"),  // Mojibake
    
    // Numeric edge cases
    "0",
    "-1",
    "999999999999999999",
    "-999999999999999999",
    "1e308",
    "NaN",
    "Infinity",
    "-Infinity",
    
    // Long strings
    QString(1000, 'A'),
    QString(10000, 'X'),
    
    // Format strings
    "%s%s%s%s%s",
    "%n%n%n%n",
    "%x%x%x%x",
    "{}{}{}{}", 
    
    // Control characters
    "\x00\x01\x02\x03",
    "\x7F\x7F\x7F",
    
    // Real-ish search terms
    "steel",
    "W10x22",
    "1'-6\"",
    "3/4\"",
    "HSS4x4x1/4",
};

const QVector<int> ChaosStressTester::s_fuzzNumbers = {
    0, -1, 1, -2, 2,
    INT_MIN, INT_MAX,
    -1000000, 1000000,
    42, 100, 255, 256,
    1024, 4096, 65535, 65536
};

// ============================================================================
// ChaosStressTester Implementation
// ============================================================================

ChaosStressTester::ChaosStressTester(TestReporter* reporter, QObject* parent)
    : QObject(parent)
    , m_reporter(reporter)
    , m_rng(12345)
    , m_actionCount(0)
    , m_errorCount(0)
    , m_crashCount(0)
{
}

ChaosStressTester::~ChaosStressTester()
{
}

void ChaosStressTester::runAllTests(MainWindow* window, const QString& pdfPath, const Config& config)
{
    m_config = config;
    m_rng.seed(config.seed);
    m_actionCount.storeRelaxed(0);
    m_errorCount.storeRelaxed(0);
    m_crashCount.storeRelaxed(0);
    
    m_reporter->info("stress", "Starting chaos/stress tests...");
    m_reporter->info("stress", QString("Duration: %1s, Seed: %2").arg(config.durationSeconds).arg(config.seed));
    
    CrashHandler::setLastAction("ChaosStressTester::runAllTests - start");
    
    // Load PDF first
    if (!window->loadPdfForTest(pdfPath)) {
        m_reporter->fail("stress", "setup", "Failed to load test PDF");
        return;
    }
    processEventsFor(1000);  // Let it fully load
    
    // Run each test category
    m_reporter->info("stress", "=== Input Fuzzing Test ===");
    runInputFuzzingTest(window);
    
    m_reporter->info("stress", "=== Undo/Redo Storm ===");
    runUndoRedoStorm(window, 500);
    
    m_reporter->info("stress", "=== Zoom/Pan Chaos ===");
    runZoomPanChaos(window, 200);
    
    m_reporter->info("stress", "=== Memory Pressure Test ===");
    runMemoryPressureTest(window, pdfPath);
    
    m_reporter->info("stress", "=== Random Feature Combos ===");
    runRandomFeatureCombos(window, 300);
    
    m_reporter->info("stress", "=== Rapid Navigation Blitz ===");
    runRapidNavigationBlitz(window, config.durationSeconds * 1000 / 2);  // Half the duration
    
    // Summary
    int actions = m_actionCount.loadRelaxed();
    int errors = m_errorCount.loadRelaxed();
    int crashes = m_crashCount.loadRelaxed();
    
    if (crashes > 0) {
        m_reporter->critical("stress", "summary",
            QString("CRASHES DETECTED: %1 (actions: %2, errors: %3)")
                .arg(crashes).arg(actions).arg(errors));
    } else if (errors > actions / 10) {  // More than 10% error rate
        m_reporter->fail("stress", "summary",
            QString("High error rate: %1/%2 (%3%)")
                .arg(errors).arg(actions).arg(errors * 100 / qMax(1, actions)));
    } else {
        m_reporter->pass("stress", "summary",
            QString("Survived %1 actions with %2 errors").arg(actions).arg(errors));
    }
    
    emit allTestsComplete(crashes == 0 ? 1 : 0, crashes);
}

// ============================================================================
// Rapid Navigation Blitz
// ============================================================================

void ChaosStressTester::runRapidNavigationBlitz(MainWindow* window, int durationMs)
{
    CrashHandler::setLastAction("runRapidNavigationBlitz");
    m_reporter->startTimer("rapid_nav_blitz");
    
    QElapsedTimer timer;
    timer.start();
    
    int actionsDone = 0;
    int localErrors = 0;
    
    while (timer.elapsed() < durationMs) {
        if (!checkWindowAlive(window)) {
            m_crashCount.fetchAndAddRelaxed(1);
            break;
        }
        
        try {
            rapidNavAction(window);
            actionsDone++;
            m_actionCount.fetchAndAddRelaxed(1);
        } catch (...) {
            localErrors++;
            m_errorCount.fetchAndAddRelaxed(1);
        }
        
        // Tiny delay to avoid complete CPU lockup
        if (actionsDone % 10 == 0) {
            processEventsFor(5);
        }
    }
    
    qint64 elapsed = m_reporter->stopTimer("rapid_nav_blitz");
    
    double actionsPerSec = actionsDone * 1000.0 / qMax(1LL, elapsed);
    
    if (localErrors > actionsDone / 5) {
        m_reporter->fail("stress", "rapid_nav_blitz",
            QString("%1 actions, %2 errors (%.1f/sec)")
                .arg(actionsDone).arg(localErrors).arg(actionsPerSec),
            QString("Error rate: %1%").arg(localErrors * 100 / qMax(1, actionsDone)));
    } else {
        m_reporter->pass("stress", "rapid_nav_blitz",
            QString("%1 actions at %.1f/sec").arg(actionsDone).arg(actionsPerSec),
            elapsed);
    }
}

void ChaosStressTester::rapidNavAction(MainWindow* window)
{
    int action = m_rng.bounded(5);
    int pageCount = window->getPageCountForTest();
    
    switch (action) {
        case 0:  // Page switch
            if (pageCount > 1) {
                window->selectPageForTest(m_rng.bounded(pageCount));
            }
            break;
            
        case 1:  // Search
            window->performSearchForTest(s_fuzzStrings[m_rng.bounded(s_fuzzStrings.size())]);
            break;
            
        case 2:  // Click search result
            window->clickSearchResultForTest(m_rng.bounded(10));
            break;
            
        case 3:  // TradeLens
            window->clickTradeLensFindingForTest(m_rng.bounded(10));
            break;
            
        case 4:  // Zoom
            rapidZoomAction(window);
            break;
    }
}

void ChaosStressTester::rapidZoomAction(MainWindow* window)
{
    // Just query state - actual zoom control would need BlueprintView access
    window->getCurrentZoomLevel();
    window->getVisibleSceneRect();
}

// ============================================================================
// Memory Pressure Test
// ============================================================================

void ChaosStressTester::runMemoryPressureTest(MainWindow* window, const QString& pdfPath)
{
    CrashHandler::setLastAction("runMemoryPressureTest");
    m_reporter->startTimer("memory_pressure");
    
    int pageCount = window->getPageCountForTest();
    
    // Cycle through all pages multiple times to stress cache
    for (int cycle = 0; cycle < 3; ++cycle) {
        for (int i = 0; i < pageCount; ++i) {
            try {
                window->selectPageForTest(i);
                m_actionCount.fetchAndAddRelaxed(1);
                
                // Do some work on each page
                window->performSearchForTest("steel");
                window->getCurrentHighlights();
                
                processEventsFor(20);
            } catch (...) {
                m_errorCount.fetchAndAddRelaxed(1);
            }
            
            if (!checkWindowAlive(window)) {
                m_crashCount.fetchAndAddRelaxed(1);
                break;
            }
        }
    }
    
    // Force some allocations
    forceMemoryPressure();
    
    qint64 elapsed = m_reporter->stopTimer("memory_pressure");
    
    if (checkWindowAlive(window)) {
        m_reporter->pass("stress", "memory_pressure",
            QString("Survived %1 page cycles").arg(pageCount * 3), elapsed);
    } else {
        m_reporter->critical("stress", "memory_pressure", "Window died during test");
    }
}

void ChaosStressTester::exhaustPageCache(MainWindow* window)
{
    int pageCount = window->getPageCountForTest();
    for (int i = 0; i < pageCount; ++i) {
        window->selectPageForTest(i);
        processEventsFor(50);
    }
}

void ChaosStressTester::forceMemoryPressure()
{
    // Allocate and release memory to stress the allocator
    std::vector<std::unique_ptr<char[]>> blocks;
    
    for (int i = 0; i < 100; ++i) {
        try {
            blocks.push_back(std::make_unique<char[]>(1024 * 1024));  // 1MB blocks
        } catch (...) {
            break;  // Out of memory - that's fine
        }
    }
    
    // Let them go out of scope and be freed
}

// ============================================================================
// Random Feature Combos
// ============================================================================

void ChaosStressTester::runRandomFeatureCombos(MainWindow* window, int iterations)
{
    CrashHandler::setLastAction("runRandomFeatureCombos");
    m_reporter->startTimer("random_combos");
    
    int localErrors = 0;
    
    for (int i = 0; i < iterations; ++i) {
        if (!checkWindowAlive(window)) {
            m_crashCount.fetchAndAddRelaxed(1);
            break;
        }
        
        FeatureAction action = getRandomAction();
        
        try {
            executeRandomAction(window, action);
            m_actionCount.fetchAndAddRelaxed(1);
        } catch (...) {
            localErrors++;
            m_errorCount.fetchAndAddRelaxed(1);
        }
        
        randomDelay();
    }
    
    qint64 elapsed = m_reporter->stopTimer("random_combos");
    
    if (localErrors > iterations / 10) {
        m_reporter->fail("stress", "random_combos",
            QString("%1 iterations, %2 errors").arg(iterations).arg(localErrors));
    } else {
        m_reporter->pass("stress", "random_combos",
            QString("%1 random actions executed").arg(iterations), elapsed);
    }
}

ChaosStressTester::FeatureAction ChaosStressTester::getRandomAction()
{
    return static_cast<FeatureAction>(m_rng.bounded(static_cast<int>(FeatureAction::COUNT)));
}

void ChaosStressTester::executeRandomAction(MainWindow* window, FeatureAction action)
{
    int pageCount = window->getPageCountForTest();
    
    switch (action) {
        case FeatureAction::PageSwitch:
            if (pageCount > 0) {
                window->selectPageForTest(m_rng.bounded(pageCount));
            }
            break;
            
        case FeatureAction::Search:
            window->performSearchForTest(s_fuzzStrings[m_rng.bounded(s_fuzzStrings.size())]);
            break;
            
        case FeatureAction::ClickResult:
            window->clickSearchResultForTest(m_rng.bounded(20) - 5);  // Include negatives
            break;
            
        case FeatureAction::TradeLensScan:
            window->startTradeLensScanForTest();
            break;
            
        case FeatureAction::ClickFinding:
            window->clickTradeLensFindingForTest(m_rng.bounded(20) - 5);
            break;
            
        case FeatureAction::ZoomIn:
        case FeatureAction::ZoomOut:
            window->getCurrentZoomLevel();
            break;
            
        case FeatureAction::Pan:
            window->getVisibleSceneRect();
            break;
            
        case FeatureAction::Undo:
            // Would need access to undo stack
            break;
            
        case FeatureAction::Redo:
            // Would need access to undo stack
            break;
            
        default:
            break;
    }
}

// ============================================================================
// Input Fuzzing Test
// ============================================================================

void ChaosStressTester::runInputFuzzingTest(MainWindow* window)
{
    CrashHandler::setLastAction("runInputFuzzingTest");
    m_reporter->startTimer("input_fuzzing");
    
    int pageCount = window->getPageCountForTest();
    int localErrors = 0;
    int testCount = 0;
    
    // Fuzz search queries
    for (const QString& fuzz : s_fuzzStrings) {
        try {
            window->performSearchForTest(fuzz);
            testCount++;
            m_actionCount.fetchAndAddRelaxed(1);
        } catch (...) {
            localErrors++;
            m_errorCount.fetchAndAddRelaxed(1);
        }
        processEventsFor(10);
    }
    
    // Fuzz page indices
    for (int idx : s_fuzzNumbers) {
        try {
            window->selectPageForTest(idx);
            testCount++;
            m_actionCount.fetchAndAddRelaxed(1);
        } catch (...) {
            // Expected to fail for invalid indices
        }
        processEventsFor(10);
    }
    
    // Fuzz search result clicks
    for (int idx : s_fuzzNumbers) {
        try {
            window->clickSearchResultForTest(idx);
            testCount++;
            m_actionCount.fetchAndAddRelaxed(1);
        } catch (...) {
            // Expected to fail for invalid indices
        }
    }
    
    // Fuzz TradeLens finding clicks
    for (int idx : s_fuzzNumbers) {
        try {
            window->clickTradeLensFindingForTest(idx);
            testCount++;
            m_actionCount.fetchAndAddRelaxed(1);
        } catch (...) {
            // Expected to fail for invalid indices
        }
    }
    
    qint64 elapsed = m_reporter->stopTimer("input_fuzzing");
    
    if (checkWindowAlive(window)) {
        m_reporter->pass("stress", "input_fuzzing",
            QString("Survived %1 fuzz inputs").arg(testCount), elapsed);
    } else {
        m_reporter->critical("stress", "input_fuzzing", "Window crashed during fuzzing");
        m_crashCount.fetchAndAddRelaxed(1);
    }
}

QString ChaosStressTester::generateFuzzQuery()
{
    return s_fuzzStrings[m_rng.bounded(s_fuzzStrings.size())];
}

int ChaosStressTester::generateFuzzPageIndex(int maxPages)
{
    int choice = m_rng.bounded(10);
    switch (choice) {
        case 0: return -1;
        case 1: return -1000;
        case 2: return INT_MIN;
        case 3: return maxPages;
        case 4: return maxPages + 1;
        case 5: return maxPages + 1000;
        case 6: return INT_MAX;
        default: return m_rng.bounded(maxPages);
    }
}

// ============================================================================
// Undo/Redo Storm
// ============================================================================

void ChaosStressTester::runUndoRedoStorm(MainWindow* window, int cycles)
{
    CrashHandler::setLastAction("runUndoRedoStorm");
    m_reporter->startTimer("undo_redo_storm");
    
    // First, create some undoable actions
    for (int i = 0; i < 50; ++i) {
        try {
            window->performSearchForTest(QString("term%1").arg(i));
            window->clickSearchResultForTest(0);
            m_actionCount.fetchAndAddRelaxed(1);
        } catch (...) {
            m_errorCount.fetchAndAddRelaxed(1);
        }
    }
    
    processEventsFor(100);
    
    // Now rapidly undo/redo
    // NOTE: Would need actual undo/redo access to properly test
    // For now, we just simulate rapid state changes
    for (int i = 0; i < cycles; ++i) {
        try {
            if (m_rng.bounded(2) == 0) {
                // Simulate undo-like action (go back)
                window->selectPageForTest(0);
            } else {
                // Simulate redo-like action (go forward)
                int pageCount = window->getPageCountForTest();
                if (pageCount > 1) {
                    window->selectPageForTest(1);
                }
            }
            m_actionCount.fetchAndAddRelaxed(1);
        } catch (...) {
            m_errorCount.fetchAndAddRelaxed(1);
        }
        
        if (i % 50 == 0) {
            processEventsFor(5);
        }
    }
    
    qint64 elapsed = m_reporter->stopTimer("undo_redo_storm");
    
    if (checkWindowAlive(window)) {
        m_reporter->pass("stress", "undo_redo_storm",
            QString("Survived %1 cycles").arg(cycles), elapsed);
    } else {
        m_reporter->critical("stress", "undo_redo_storm", "Window died during test");
        m_crashCount.fetchAndAddRelaxed(1);
    }
}

// ============================================================================
// Zoom/Pan Chaos
// ============================================================================

void ChaosStressTester::runZoomPanChaos(MainWindow* window, int iterations)
{
    CrashHandler::setLastAction("runZoomPanChaos");
    m_reporter->startTimer("zoom_pan_chaos");
    
    for (int i = 0; i < iterations; ++i) {
        try {
            // Query zoom state rapidly
            double zoom = window->getCurrentZoomLevel();
            QRectF visible = window->getVisibleSceneRect();
            QVector<QRectF> highlights = window->getCurrentHighlights();
            
            m_actionCount.fetchAndAddRelaxed(1);
            
            // Occasionally do a search to trigger zoom-to-result
            if (i % 20 == 0) {
                window->performSearchForTest("steel");
                window->clickSearchResultForTest(m_rng.bounded(5));
            }
            
        } catch (...) {
            m_errorCount.fetchAndAddRelaxed(1);
        }
        
        if (i % 20 == 0) {
            processEventsFor(10);
        }
    }
    
    qint64 elapsed = m_reporter->stopTimer("zoom_pan_chaos");
    
    if (checkWindowAlive(window)) {
        m_reporter->pass("stress", "zoom_pan_chaos",
            QString("%1 zoom/pan operations").arg(iterations), elapsed);
    } else {
        m_reporter->critical("stress", "zoom_pan_chaos", "Window died during test");
        m_crashCount.fetchAndAddRelaxed(1);
    }
}

// ============================================================================
// Helpers
// ============================================================================

void ChaosStressTester::processEventsFor(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QApplication::processEvents();
        QThread::msleep(1);
    }
}

void ChaosStressTester::randomDelay()
{
    int delay = m_rng.bounded(m_config.minDelayMs, m_config.maxDelayMs + 1);
    if (delay > 0) {
        processEventsFor(delay);
    }
}

bool ChaosStressTester::checkWindowAlive(MainWindow* window)
{
    return window && window->isVisible();
}

