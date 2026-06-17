#ifndef SUPERDEBUGORCHESTRATOR_H
#define SUPERDEBUGORCHESTRATOR_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>

class TestReporter;
class RaceConditionTester;
class ChaosStressTester;
class StaticAnalysisRunner;
class MainWindow;

/**
 * @brief Super Debugger Crash Test Handler 9000 - Main Orchestrator
 * 
 * Coordinates all test modules:
 * - Race condition detection
 * - Chaos/stress testing
 * - Static analysis
 * 
 * WHY: Single entry point for comprehensive testing.
 * 
 * CLI Usage:
 *   BlueprintTakeoff.exe --super-debug-test <pdf-path> [options]
 * 
 * Options:
 *   --test-duration <seconds>   How long to run chaos tests (default: 60)
 *   --seed <number>             Random seed for reproducibility
 *   --skip-static               Skip clang-tidy analysis
 *   --focus <category>          Run only: race|stress|static|all
 *   --verbose                   Extra logging
 */
class SuperDebugOrchestrator : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Test configuration.
     */
    struct Config {
        QString pdfPath;                    // Test PDF path
        int durationSeconds = 60;           // Chaos test duration
        int seed = 0;                       // 0 = use time-based seed
        bool skipStatic = false;            // Skip static analysis
        QString focus = "all";              // "race", "stress", "static", or "all"
        bool verbose = false;               // Extra logging
        QString outputDir = "build";        // Output directory for reports
        QString sourceDir = "src";          // Source directory for static analysis
    };

    explicit SuperDebugOrchestrator(QObject* parent = nullptr);
    ~SuperDebugOrchestrator();

    /**
     * @brief Run the full test suite.
     * @param config Test configuration
     * @return 0 on success, 1 on failure
     */
    int run(const Config& config);

    /**
     * @brief Parse command line arguments into config.
     * @param args Command line arguments (after --super-debug-test)
     * @param config Output configuration
     * @return true if parsing succeeded
     */
    static bool parseArgs(const QStringList& args, Config& config);

    /**
     * @brief Print usage information.
     */
    static void printUsage();

signals:
    void testSuiteStarted();
    void categoryStarted(const QString& category);
    void categoryComplete(const QString& category, int passed, int failed);
    void testSuiteComplete(bool overallPassed);

private:
    /**
     * @brief Initialize test modules.
     */
    void initModules();

    /**
     * @brief Run race condition tests.
     */
    void runRaceTests(MainWindow* window, const Config& config);

    /**
     * @brief Run chaos/stress tests.
     */
    void runStressTests(MainWindow* window, const Config& config);

    /**
     * @brief Run static analysis.
     */
    void runStaticTests(const Config& config);

    /**
     * @brief Print banner.
     */
    void printBanner();

    /**
     * @brief Generate seed from time if not specified.
     */
    int generateSeed() const;

    std::unique_ptr<TestReporter> m_reporter;
    std::unique_ptr<RaceConditionTester> m_raceTester;
    std::unique_ptr<ChaosStressTester> m_stressTester;
    std::unique_ptr<StaticAnalysisRunner> m_staticRunner;
    
    int m_totalPassed;
    int m_totalFailed;
};

#endif // SUPERDEBUGORCHESTRATOR_H









