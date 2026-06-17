#ifndef RACECONDITIONTESTER_H
#define RACECONDITIONTESTER_H

#include <QObject>
#include <QString>
#include <QVector>
#include <QMutex>
#include <QAtomicInt>
#include <functional>

class TestReporter;
class MainWindow;
class ProjectDatabase;

/**
 * @brief Race condition and thread safety tester.
 * 
 * Probes for race conditions in:
 * - Concurrent database writes
 * - Signal/slot timing attacks
 * - Thread pool exhaustion
 * - Operation state violations
 * - Shutdown race conditions
 * 
 * SAFETY: This class intentionally tries to break things.
 * Only run on test data, never on production projects.
 */
class RaceConditionTester : public QObject
{
    Q_OBJECT

public:
    explicit RaceConditionTester(TestReporter* reporter, QObject* parent = nullptr);
    ~RaceConditionTester();

    /**
     * @brief Run all race condition tests.
     * @param window MainWindow instance for UI tests
     * @param pdfPath Path to test PDF
     * @param seed Random seed for reproducibility
     */
    void runAllTests(MainWindow* window, const QString& pdfPath, int seed);

    /**
     * @brief Run specific test category.
     */
    void runConcurrentDbTests(const QString& dbPath);
    void runSignalStormTests(MainWindow* window, const QString& pdfPath);
    void runThreadPoolExhaustionTests();
    void runOperationStateTests(MainWindow* window);
    void runShutdownRaceTests();

signals:
    void testProgress(int current, int total, const QString& testName);
    void allTestsComplete(int passed, int failed);

private:
    // =========================================================================
    // Concurrent Database Tests
    // =========================================================================
    
    /**
     * @brief Spawn N threads all writing to same table simultaneously.
     */
    void testConcurrentTableWrites(const QString& dbPath, int threadCount);
    
    /**
     * @brief Test rapid open/close cycles from multiple threads.
     */
    void testConcurrentDbOpenClose(const QString& dbPath, int cycles);
    
    /**
     * @brief Test transaction conflicts.
     */
    void testTransactionConflicts(const QString& dbPath);

    // =========================================================================
    // Signal Storm Tests
    // =========================================================================
    
    /**
     * @brief Rapid page changes while TradeLens scan is running.
     */
    void testPageChangesDuringTradeLens(MainWindow* window, const QString& pdfPath);
    
    /**
     * @brief Rapid search while text extraction is running.
     */
    void testSearchDuringExtraction(MainWindow* window, const QString& pdfPath);
    
    /**
     * @brief Fire many signals in tight loop.
     */
    void testRapidSignalFire(MainWindow* window, int count);

    // =========================================================================
    // Thread Pool Exhaustion Tests
    // =========================================================================
    
    /**
     * @brief Queue 100+ tasks then rapidly cancel.
     */
    void testMassiveQueueThenCancel();
    
    /**
     * @brief Queue blocking tasks to exhaust pool.
     */
    void testPoolExhaustion();
    
    /**
     * @brief Rapid start/stop of pipelines.
     */
    void testRapidPipelineStartStop();

    // =========================================================================
    // Operation State Tests
    // =========================================================================
    
    /**
     * @brief Attempt operations while opState.isBusy() is true.
     */
    void testOperationsWhileBusy(MainWindow* window);
    
    /**
     * @brief Attempt concurrent page switches.
     */
    void testConcurrentPageSwitches(MainWindow* window);

    // =========================================================================
    // Shutdown Race Tests
    // =========================================================================
    
    /**
     * @brief Shutdown during active pipeline work.
     */
    void testShutdownDuringPipeline();
    
    /**
     * @brief Shutdown with pending signals.
     */
    void testShutdownWithPendingSignals();

    // =========================================================================
    // Helpers
    // =========================================================================
    
    void runInParallel(int threadCount, std::function<void(int)> task);
    void processEventsFor(int ms);
    
    TestReporter* m_reporter;
    QAtomicInt m_errorCount;
    QAtomicInt m_raceDetected;
    QMutex m_testMutex;
    int m_seed;
};

#endif // RACECONDITIONTESTER_H









