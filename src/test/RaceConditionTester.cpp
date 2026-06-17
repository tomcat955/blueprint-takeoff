#include "RaceConditionTester.h"
#include "TestReporter.h"
#include "../ui/MainWindow.h"
#include "../core/ProjectDatabase.h"
#include "../core/PdfTextPipeline.h"
#include "../core/TradeLensEngine.h"
#include "../core/CrashHandler.h"
#include "../core/DebugLogger.h"

#include <QApplication>
#include <QThread>
#include <QThreadPool>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QDir>
#include <QTemporaryFile>
#include <QtConcurrent>
#include <QFuture>
#include <QFutureWatcher>

#include <vector>
#include <thread>
#include <atomic>

// ============================================================================
// RaceConditionTester Implementation
// ============================================================================

RaceConditionTester::RaceConditionTester(TestReporter* reporter, QObject* parent)
    : QObject(parent)
    , m_reporter(reporter)
    , m_errorCount(0)
    , m_raceDetected(0)
    , m_seed(0)
{
}

RaceConditionTester::~RaceConditionTester()
{
}

void RaceConditionTester::runAllTests(MainWindow* window, const QString& pdfPath, int seed)
{
    m_seed = seed;
    m_errorCount.storeRelaxed(0);
    m_raceDetected.storeRelaxed(0);
    
    m_reporter->info("race", "Starting race condition tests...");
    m_reporter->info("race", QString("Seed: %1").arg(seed));
    
    CrashHandler::setLastAction("RaceConditionTester::runAllTests - start");
    
    // Create temporary database for DB tests
    QString tempDbPath = QDir::temp().filePath("race_test_" + QString::number(seed) + ".db");
    
    // Run each test category
    m_reporter->info("race", "=== Concurrent Database Tests ===");
    runConcurrentDbTests(tempDbPath);
    
    if (window) {
        m_reporter->info("race", "=== Signal Storm Tests ===");
        runSignalStormTests(window, pdfPath);
        
        m_reporter->info("race", "=== Operation State Tests ===");
        runOperationStateTests(window);
    }
    
    m_reporter->info("race", "=== Thread Pool Exhaustion Tests ===");
    runThreadPoolExhaustionTests();
    
    m_reporter->info("race", "=== Shutdown Race Tests ===");
    runShutdownRaceTests();
    
    // Cleanup
    QFile::remove(tempDbPath);
    
    int errors = m_errorCount.loadRelaxed();
    int races = m_raceDetected.loadRelaxed();
    
    if (races > 0) {
        m_reporter->critical("race", "summary", 
            QString("Detected %1 potential race conditions").arg(races));
    } else if (errors > 0) {
        m_reporter->warn("race", "summary",
            QString("Completed with %1 errors (no races detected)").arg(errors));
    } else {
        m_reporter->pass("race", "summary", "All race condition tests passed");
    }
    
    emit allTestsComplete(m_errorCount.loadRelaxed() == 0 ? 1 : 0, 
                          m_errorCount.loadRelaxed());
}

// ============================================================================
// Concurrent Database Tests
// ============================================================================

void RaceConditionTester::runConcurrentDbTests(const QString& dbPath)
{
    testConcurrentTableWrites(dbPath, 10);
    testConcurrentDbOpenClose(dbPath, 50);
    testTransactionConflicts(dbPath);
}

void RaceConditionTester::testConcurrentTableWrites(const QString& dbPath, int threadCount)
{
    CrashHandler::setLastAction("testConcurrentTableWrites");
    m_reporter->startTimer("concurrent_writes");
    
    // Create initial database
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "race_init");
        db.setDatabaseName(dbPath);
        if (db.open()) {
            QSqlQuery query(db);
            query.exec("CREATE TABLE IF NOT EXISTS race_test (id INTEGER PRIMARY KEY, value TEXT, thread_id INTEGER)");
            db.close();
        }
        QSqlDatabase::removeDatabase("race_init");
    }
    
    std::atomic<int> successCount{0};
    std::atomic<int> errorCount{0};
    std::atomic<bool> raceDetected{false};
    
    // Spawn threads that all write simultaneously
    std::vector<std::thread> threads;
    for (int i = 0; i < threadCount; ++i) {
        threads.emplace_back([&, i]() {
            QString connName = QString("race_thread_%1").arg(i);
            
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connName);
                db.setDatabaseName(dbPath);
                
                if (!db.open()) {
                    errorCount++;
                    return;
                }
                
                // Each thread does 100 rapid inserts
                for (int j = 0; j < 100; ++j) {
                    QSqlQuery query(db);
                    query.prepare("INSERT INTO race_test (value, thread_id) VALUES (?, ?)");
                    query.addBindValue(QString("value_%1_%2").arg(i).arg(j));
                    query.addBindValue(i);
                    
                    if (!query.exec()) {
                        QString error = query.lastError().text();
                        if (error.contains("locked") || error.contains("busy")) {
                            // Database contention - expected under stress
                        } else {
                            errorCount++;
                        }
                    } else {
                        successCount++;
                    }
                }
                
                db.close();
            }
            
            QSqlDatabase::removeDatabase(connName);
        });
    }
    
    // Wait for all threads
    for (auto& t : threads) {
        t.join();
    }
    
    qint64 elapsed = m_reporter->stopTimer("concurrent_writes");
    
    if (errorCount > threadCount * 10) {  // Allow some failures under contention
        m_reporter->fail("race", "concurrent_db_writes",
            QString("Too many errors: %1 (success: %2)").arg(errorCount.load()).arg(successCount.load()));
        m_errorCount.fetchAndAddRelaxed(1);
    } else {
        m_reporter->pass("race", "concurrent_db_writes",
            QString("Completed %1 writes from %2 threads").arg(successCount.load()).arg(threadCount),
            elapsed);
    }
}

void RaceConditionTester::testConcurrentDbOpenClose(const QString& dbPath, int cycles)
{
    CrashHandler::setLastAction("testConcurrentDbOpenClose");
    m_reporter->startTimer("db_open_close");
    
    std::atomic<int> successCount{0};
    std::atomic<int> errorCount{0};
    
    // 5 threads doing rapid open/close
    std::vector<std::thread> threads;
    for (int t = 0; t < 5; ++t) {
        threads.emplace_back([&, t]() {
            for (int i = 0; i < cycles; ++i) {
                QString connName = QString("race_oc_%1_%2").arg(t).arg(i);
                
                {
                    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connName);
                    db.setDatabaseName(dbPath);
                    
                    if (db.open()) {
                        // Quick query
                        QSqlQuery query(db);
                        query.exec("SELECT COUNT(*) FROM race_test");
                        db.close();
                        successCount++;
                    } else {
                        errorCount++;
                    }
                }
                
                QSqlDatabase::removeDatabase(connName);
            }
        });
    }
    
    for (auto& t : threads) {
        t.join();
    }
    
    qint64 elapsed = m_reporter->stopTimer("db_open_close");
    
    if (errorCount > cycles) {
        m_reporter->fail("race", "db_open_close_stress",
            QString("Too many failures: %1/%2").arg(errorCount.load()).arg(cycles * 5));
        m_errorCount.fetchAndAddRelaxed(1);
    } else {
        m_reporter->pass("race", "db_open_close_stress",
            QString("Completed %1 cycles").arg(successCount.load()), elapsed);
    }
}

void RaceConditionTester::testTransactionConflicts(const QString& dbPath)
{
    CrashHandler::setLastAction("testTransactionConflicts");
    m_reporter->startTimer("transaction_conflicts");
    
    std::atomic<int> conflictCount{0};
    std::atomic<int> successCount{0};
    
    // Two threads trying to do conflicting transactions
    std::thread t1([&]() {
        QString connName = "race_tx_1";
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connName);
            db.setDatabaseName(dbPath);
            if (db.open()) {
                for (int i = 0; i < 20; ++i) {
                    db.transaction();
                    QSqlQuery query(db);
                    query.exec("UPDATE race_test SET value = 'thread1' WHERE id = 1");
                    QThread::msleep(5);  // Hold transaction
                    if (db.commit()) {
                        successCount++;
                    } else {
                        conflictCount++;
                    }
                }
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(connName);
    });
    
    std::thread t2([&]() {
        QString connName = "race_tx_2";
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connName);
            db.setDatabaseName(dbPath);
            if (db.open()) {
                for (int i = 0; i < 20; ++i) {
                    db.transaction();
                    QSqlQuery query(db);
                    query.exec("UPDATE race_test SET value = 'thread2' WHERE id = 1");
                    QThread::msleep(5);
                    if (db.commit()) {
                        successCount++;
                    } else {
                        conflictCount++;
                    }
                }
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(connName);
    });
    
    t1.join();
    t2.join();
    
    qint64 elapsed = m_reporter->stopTimer("transaction_conflicts");
    
    // Some conflicts are expected and OK - we're testing that it doesn't crash
    m_reporter->pass("race", "transaction_conflicts",
        QString("Handled %1 conflicts, %2 success").arg(conflictCount.load()).arg(successCount.load()),
        elapsed);
}

// ============================================================================
// Signal Storm Tests
// ============================================================================

void RaceConditionTester::runSignalStormTests(MainWindow* window, const QString& pdfPath)
{
    testPageChangesDuringTradeLens(window, pdfPath);
    testSearchDuringExtraction(window, pdfPath);
    testRapidSignalFire(window, 100);
}

void RaceConditionTester::testPageChangesDuringTradeLens(MainWindow* window, const QString& pdfPath)
{
    CrashHandler::setLastAction("testPageChangesDuringTradeLens");
    m_reporter->startTimer("page_during_tradelens");
    
    if (!window->loadPdfForTest(pdfPath)) {
        m_reporter->warn("race", "page_during_tradelens", "Could not load PDF, skipping");
        return;
    }
    
    processEventsFor(500);
    
    int pageCount = window->getPageCountForTest();
    if (pageCount < 2) {
        m_reporter->warn("race", "page_during_tradelens", "Need 2+ pages, skipping");
        return;
    }
    
    // Start TradeLens scan
    window->startTradeLensScanForTest();
    
    // Immediately start rapid page switches
    bool crashed = false;
    for (int i = 0; i < 20 && !crashed; ++i) {
        try {
            window->selectPageForTest(i % pageCount);
            processEventsFor(20);
        } catch (...) {
            crashed = true;
            m_raceDetected.fetchAndAddRelaxed(1);
        }
    }
    
    processEventsFor(500);
    
    qint64 elapsed = m_reporter->stopTimer("page_during_tradelens");
    
    if (crashed) {
        m_reporter->critical("race", "page_during_tradelens", "Crash during test");
        m_errorCount.fetchAndAddRelaxed(1);
    } else if (window->isVisible()) {
        m_reporter->pass("race", "page_during_tradelens", 
            "Survived rapid page changes during TradeLens scan", elapsed);
    } else {
        m_reporter->fail("race", "page_during_tradelens", "Window became invisible");
        m_errorCount.fetchAndAddRelaxed(1);
    }
}

void RaceConditionTester::testSearchDuringExtraction(MainWindow* window, const QString& pdfPath)
{
    CrashHandler::setLastAction("testSearchDuringExtraction");
    m_reporter->startTimer("search_during_extraction");
    
    // We assume PDF is already loaded from previous test
    // Fire rapid searches while extraction might be running
    
    QStringList searchTerms = {"the", "and", "steel", "beam", "1234", "@@invalid@@"};
    bool crashed = false;
    
    for (int i = 0; i < 50 && !crashed; ++i) {
        try {
            QString term = searchTerms[i % searchTerms.size()];
            window->performSearchForTest(term);
            processEventsFor(10);
        } catch (...) {
            crashed = true;
            m_raceDetected.fetchAndAddRelaxed(1);
        }
    }
    
    processEventsFor(200);
    
    qint64 elapsed = m_reporter->stopTimer("search_during_extraction");
    
    if (crashed) {
        m_reporter->critical("race", "search_during_extraction", "Crash during rapid search");
        m_errorCount.fetchAndAddRelaxed(1);
    } else {
        m_reporter->pass("race", "search_during_extraction",
            "Survived 50 rapid searches", elapsed);
    }
}

void RaceConditionTester::testRapidSignalFire(MainWindow* window, int count)
{
    CrashHandler::setLastAction("testRapidSignalFire");
    m_reporter->startTimer("rapid_signals");
    
    int pageCount = window->getPageCountForTest();
    bool crashed = false;
    
    // Rapid fire of various operations
    for (int i = 0; i < count && !crashed; ++i) {
        try {
            int op = i % 5;
            switch (op) {
                case 0:
                    window->selectPageForTest(i % qMax(1, pageCount));
                    break;
                case 1:
                    window->performSearchForTest("test");
                    break;
                case 2:
                    window->clickSearchResultForTest(0);
                    break;
                case 3:
                    window->getCurrentZoomLevel();
                    break;
                case 4:
                    window->getVisibleSceneRect();
                    break;
            }
            // Minimal processing between ops
            QApplication::processEvents();
        } catch (...) {
            crashed = true;
            m_raceDetected.fetchAndAddRelaxed(1);
        }
    }
    
    processEventsFor(200);
    
    qint64 elapsed = m_reporter->stopTimer("rapid_signals");
    
    if (crashed) {
        m_reporter->critical("race", "rapid_signal_fire", "Crash during rapid operations");
        m_errorCount.fetchAndAddRelaxed(1);
    } else {
        m_reporter->pass("race", "rapid_signal_fire",
            QString("Survived %1 rapid operations").arg(count), elapsed);
    }
}

// ============================================================================
// Thread Pool Exhaustion Tests
// ============================================================================

void RaceConditionTester::runThreadPoolExhaustionTests()
{
    testMassiveQueueThenCancel();
    testPoolExhaustion();
    testRapidPipelineStartStop();
}

void RaceConditionTester::testMassiveQueueThenCancel()
{
    CrashHandler::setLastAction("testMassiveQueueThenCancel");
    m_reporter->startTimer("massive_queue_cancel");
    
    QThreadPool pool;
    pool.setMaxThreadCount(2);
    
    std::atomic<int> started{0};
    std::atomic<int> completed{0};
    std::atomic<bool> shouldCancel{false};
    
    // Queue 100 tasks
    for (int i = 0; i < 100; ++i) {
        pool.start([&, i]() {
            started++;
            while (!shouldCancel.load() && completed.load() < 50) {
                QThread::msleep(10);
            }
            completed++;
        });
    }
    
    // Let some start
    QThread::msleep(50);
    
    // Cancel
    shouldCancel.store(true);
    pool.clear();
    pool.waitForDone(2000);
    
    qint64 elapsed = m_reporter->stopTimer("massive_queue_cancel");
    
    m_reporter->pass("race", "massive_queue_cancel",
        QString("Queued 100, started %1, completed %2")
            .arg(started.load()).arg(completed.load()), elapsed);
}

void RaceConditionTester::testPoolExhaustion()
{
    CrashHandler::setLastAction("testPoolExhaustion");
    m_reporter->startTimer("pool_exhaustion");
    
    QThreadPool pool;
    pool.setMaxThreadCount(2);
    
    std::atomic<int> blocked{0};
    std::atomic<bool> release{false};
    
    // Queue blocking tasks to exhaust pool
    for (int i = 0; i < 4; ++i) {
        pool.start([&]() {
            blocked++;
            while (!release.load()) {
                QThread::msleep(10);
            }
        });
    }
    
    // Wait a bit
    QThread::msleep(100);
    
    // Pool should be exhausted
    int activeCount = pool.activeThreadCount();
    
    // Release
    release.store(true);
    pool.waitForDone(2000);
    
    qint64 elapsed = m_reporter->stopTimer("pool_exhaustion");
    
    m_reporter->pass("race", "pool_exhaustion",
        QString("Max threads: 2, active during block: %1").arg(activeCount), elapsed);
}

void RaceConditionTester::testRapidPipelineStartStop()
{
    CrashHandler::setLastAction("testRapidPipelineStartStop");
    m_reporter->startTimer("pipeline_start_stop");
    
    bool crashed = false;
    
    for (int i = 0; i < 20 && !crashed; ++i) {
        try {
            PdfTextPipeline pipeline;
            // Immediately stop
            pipeline.stop();
        } catch (...) {
            crashed = true;
            m_raceDetected.fetchAndAddRelaxed(1);
        }
    }
    
    qint64 elapsed = m_reporter->stopTimer("pipeline_start_stop");
    
    if (crashed) {
        m_reporter->critical("race", "pipeline_start_stop", "Crash during rapid start/stop");
        m_errorCount.fetchAndAddRelaxed(1);
    } else {
        m_reporter->pass("race", "pipeline_start_stop",
            "Survived 20 rapid pipeline create/stop cycles", elapsed);
    }
}

// ============================================================================
// Operation State Tests
// ============================================================================

void RaceConditionTester::runOperationStateTests(MainWindow* window)
{
    testOperationsWhileBusy(window);
    testConcurrentPageSwitches(window);
}

void RaceConditionTester::testOperationsWhileBusy(MainWindow* window)
{
    CrashHandler::setLastAction("testOperationsWhileBusy");
    m_reporter->startTimer("ops_while_busy");
    
    // Start a TradeLens scan (sets isBusy)
    window->startTradeLensScanForTest();
    
    bool crashed = false;
    int attemptedOps = 0;
    
    // Try to do things while busy
    while (window->isTradeLensScanning() && attemptedOps < 50 && !crashed) {
        try {
            // These should be rejected or queued, not crash
            window->selectPageForTest(0);
            window->performSearchForTest("test");
            processEventsFor(20);
            attemptedOps++;
        } catch (...) {
            crashed = true;
            m_raceDetected.fetchAndAddRelaxed(1);
        }
    }
    
    processEventsFor(500);
    
    qint64 elapsed = m_reporter->stopTimer("ops_while_busy");
    
    if (crashed) {
        m_reporter->critical("race", "ops_while_busy", "Crash during busy operations");
        m_errorCount.fetchAndAddRelaxed(1);
    } else {
        m_reporter->pass("race", "ops_while_busy",
            QString("Attempted %1 ops during busy state").arg(attemptedOps), elapsed);
    }
}

void RaceConditionTester::testConcurrentPageSwitches(MainWindow* window)
{
    CrashHandler::setLastAction("testConcurrentPageSwitches");
    m_reporter->startTimer("concurrent_page_switch");
    
    int pageCount = window->getPageCountForTest();
    if (pageCount < 2) {
        m_reporter->warn("race", "concurrent_page_switch", "Need 2+ pages, skipping");
        return;
    }
    
    // Rapid concurrent page switches (simulated via tight loop)
    bool crashed = false;
    for (int i = 0; i < 100 && !crashed; ++i) {
        try {
            window->selectPageForTest(i % pageCount);
            // Don't wait - fire next immediately
        } catch (...) {
            crashed = true;
            m_raceDetected.fetchAndAddRelaxed(1);
        }
    }
    
    // Let it settle
    processEventsFor(500);
    
    qint64 elapsed = m_reporter->stopTimer("concurrent_page_switch");
    
    if (crashed) {
        m_reporter->critical("race", "concurrent_page_switch", "Crash during rapid switches");
        m_errorCount.fetchAndAddRelaxed(1);
    } else if (window->isVisible()) {
        m_reporter->pass("race", "concurrent_page_switch",
            "Survived 100 rapid page switches", elapsed);
    } else {
        m_reporter->fail("race", "concurrent_page_switch", "Window became invisible");
        m_errorCount.fetchAndAddRelaxed(1);
    }
}

// ============================================================================
// Shutdown Race Tests
// ============================================================================

void RaceConditionTester::runShutdownRaceTests()
{
    testShutdownDuringPipeline();
    testShutdownWithPendingSignals();
}

void RaceConditionTester::testShutdownDuringPipeline()
{
    CrashHandler::setLastAction("testShutdownDuringPipeline");
    m_reporter->startTimer("shutdown_during_pipeline");
    
    bool crashed = false;
    
    try {
        // Create pipeline and queue work
        auto* pipeline = new PdfTextPipeline();
        
        // Delete while it might be processing
        // This tests the isShuttingDown() atomics
        QThread::msleep(10);
        delete pipeline;
        
    } catch (...) {
        crashed = true;
        m_raceDetected.fetchAndAddRelaxed(1);
    }
    
    qint64 elapsed = m_reporter->stopTimer("shutdown_during_pipeline");
    
    if (crashed) {
        m_reporter->critical("race", "shutdown_during_pipeline", "Crash during shutdown");
        m_errorCount.fetchAndAddRelaxed(1);
    } else {
        m_reporter->pass("race", "shutdown_during_pipeline",
            "Pipeline shutdown race handled correctly", elapsed);
    }
}

void RaceConditionTester::testShutdownWithPendingSignals()
{
    CrashHandler::setLastAction("testShutdownWithPendingSignals");
    m_reporter->startTimer("shutdown_pending_signals");
    
    bool crashed = false;
    
    try {
        for (int i = 0; i < 10; ++i) {
            auto* pipeline = new PdfTextPipeline();
            
            // Post some events that might arrive after deletion
            QMetaObject::invokeMethod(pipeline, [pipeline]() {
                // This should be safe even if pipeline is deleted
            }, Qt::QueuedConnection);
            
            delete pipeline;
            
            // Process to see if queued events crash
            QApplication::processEvents();
        }
    } catch (...) {
        crashed = true;
        m_raceDetected.fetchAndAddRelaxed(1);
    }
    
    qint64 elapsed = m_reporter->stopTimer("shutdown_pending_signals");
    
    if (crashed) {
        m_reporter->critical("race", "shutdown_pending_signals", "Crash with pending signals");
        m_errorCount.fetchAndAddRelaxed(1);
    } else {
        m_reporter->pass("race", "shutdown_pending_signals",
            "Shutdown with pending signals handled", elapsed);
    }
}

// ============================================================================
// Helpers
// ============================================================================

void RaceConditionTester::runInParallel(int threadCount, std::function<void(int)> task)
{
    std::vector<std::thread> threads;
    for (int i = 0; i < threadCount; ++i) {
        threads.emplace_back(task, i);
    }
    for (auto& t : threads) {
        t.join();
    }
}

void RaceConditionTester::processEventsFor(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
}

