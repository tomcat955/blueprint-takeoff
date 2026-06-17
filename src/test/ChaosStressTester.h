#ifndef CHAOSSTRESSTESTER_H
#define CHAOSSTRESSTESTER_H

#include <QObject>
#include <QString>
#include <QVector>
#include <QRandomGenerator>
#include <QAtomicInt>
#include <QMutex>

class TestReporter;
class MainWindow;

/**
 * @brief Chaos and stress testing suite.
 * 
 * Hammers the application with:
 * - Rapid navigation (page, search, zoom in < 10ms intervals)
 * - Memory pressure (load large PDFs, cache exhaustion)
 * - Random feature combinations
 * - Input fuzzing (malformed queries, invalid indices)
 * - Undo/redo storm
 * 
 * WHY: Finds stability issues that only appear under extreme conditions.
 */
class ChaosStressTester : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Configuration for stress tests.
     */
    struct Config {
        int durationSeconds = 60;       // How long to run chaos
        int seed = 12345;               // Random seed for reproducibility
        int minDelayMs = 5;             // Minimum delay between actions
        int maxDelayMs = 50;            // Maximum delay between actions
        bool verbose = false;           // Extra logging
    };

    explicit ChaosStressTester(TestReporter* reporter, QObject* parent = nullptr);
    ~ChaosStressTester();

    /**
     * @brief Run all chaos/stress tests.
     */
    void runAllTests(MainWindow* window, const QString& pdfPath, const Config& config);

    // Individual test categories
    void runRapidNavigationBlitz(MainWindow* window, int durationMs);
    void runMemoryPressureTest(MainWindow* window, const QString& pdfPath);
    void runRandomFeatureCombos(MainWindow* window, int iterations);
    void runInputFuzzingTest(MainWindow* window);
    void runUndoRedoStorm(MainWindow* window, int cycles);
    void runZoomPanChaos(MainWindow* window, int iterations);

signals:
    void testProgress(int current, int total, const QString& testName);
    void allTestsComplete(int passed, int failed);

private:
    // =========================================================================
    // Rapid Navigation
    // =========================================================================
    
    /**
     * @brief Page + search + click in rapid succession.
     */
    void rapidNavAction(MainWindow* window);
    
    /**
     * @brief Random zoom operations.
     */
    void rapidZoomAction(MainWindow* window);

    // =========================================================================
    // Memory Pressure
    // =========================================================================
    
    /**
     * @brief Load all pages to exhaust cache.
     */
    void exhaustPageCache(MainWindow* window);
    
    /**
     * @brief Force garbage collection cycles.
     */
    void forceMemoryPressure();

    // =========================================================================
    // Random Feature Combos
    // =========================================================================
    
    enum class FeatureAction {
        PageSwitch,
        Search,
        ClickResult,
        TradeLensScan,
        ClickFinding,
        ZoomIn,
        ZoomOut,
        Pan,
        Undo,
        Redo,
        COUNT
    };
    
    /**
     * @brief Execute a random feature action.
     */
    void executeRandomAction(MainWindow* window, FeatureAction action);
    
    /**
     * @brief Get random action based on seed.
     */
    FeatureAction getRandomAction();

    // =========================================================================
    // Input Fuzzing
    // =========================================================================
    
    /**
     * @brief Generate malformed search query.
     */
    QString generateFuzzQuery();
    
    /**
     * @brief Generate invalid page index.
     */
    int generateFuzzPageIndex(int maxPages);

    // =========================================================================
    // Helpers
    // =========================================================================
    
    void processEventsFor(int ms);
    void randomDelay();
    bool checkWindowAlive(MainWindow* window);

    TestReporter* m_reporter;
    QRandomGenerator m_rng;
    Config m_config;
    QAtomicInt m_actionCount;
    QAtomicInt m_errorCount;
    QAtomicInt m_crashCount;
    QMutex m_mutex;
    
    // Fuzz data pools
    static const QStringList s_fuzzStrings;
    static const QVector<int> s_fuzzNumbers;
};

#endif // CHAOSSTRESSTESTER_H









