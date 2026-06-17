#ifndef TESTREPORTER_H
#define TESTREPORTER_H

#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <QElapsedTimer>
#include <QDateTime>
#include <QMutex>
#include <QFile>
#include <QTextStream>

#include <functional>

/**
 * @brief Test result severity levels for categorizing issues.
 */
enum class TestSeverity {
    INFO,       // Informational message
    PASS,       // Test passed
    WARN,       // Warning - potential issue
    FAIL,       // Test failed
    CRITICAL    // Critical failure - possible crash risk
};

/**
 * @brief Single test result entry.
 */
struct TestResult {
    QString category;       // e.g., "race", "stress", "static"
    QString testName;       // Specific test identifier
    TestSeverity severity;
    QString message;
    QString details;        // Extended details/stack trace
    qint64 durationMs;
    QVariantMap metrics;    // Arbitrary key-value metrics
    QDateTime timestamp;
    
    TestResult() : severity(TestSeverity::INFO), durationMs(0) {
        timestamp = QDateTime::currentDateTime();
    }
};

/**
 * @brief Progress callback for live dashboard updates.
 * 
 * Parameters: currentTest, totalTests, currentCategory, message
 */
using ProgressCallback = std::function<void(int, int, const QString&, const QString&)>;

/**
 * @brief Multi-format test reporter with console, JSON, and HTML dashboard output.
 * 
 * Thread-safe for concurrent test result submission.
 * 
 * Usage:
 *   TestReporter reporter;
 *   reporter.setOutputPaths("build/report.json", "build/console.log", "build/dashboard.html");
 *   reporter.begin("Super Debug Test", 100);
 *   reporter.recordResult(result);
 *   reporter.end();
 */
class TestReporter
{
public:
    TestReporter();
    ~TestReporter();
    
    // =========================================================================
    // Configuration
    // =========================================================================
    
    /**
     * @brief Set output file paths for all report formats.
     */
    void setOutputPaths(const QString& jsonPath, 
                        const QString& consolePath, 
                        const QString& htmlPath);
    
    /**
     * @brief Enable/disable verbose console output.
     */
    void setVerbose(bool verbose) { m_verbose = verbose; }
    
    /**
     * @brief Set progress callback for live updates.
     */
    void setProgressCallback(ProgressCallback callback);
    
    // =========================================================================
    // Test Session Control
    // =========================================================================
    
    /**
     * @brief Begin a new test session.
     * @param sessionName Human-readable session name
     * @param expectedTests Expected number of tests (for progress)
     */
    void begin(const QString& sessionName, int expectedTests);
    
    /**
     * @brief End the test session and write all reports.
     */
    void end();
    
    /**
     * @brief Record a single test result (thread-safe).
     */
    void recordResult(const TestResult& result);
    
    /**
     * @brief Convenience method to record a PASS result.
     */
    void pass(const QString& category, const QString& testName, 
              const QString& message, qint64 durationMs = 0);
    
    /**
     * @brief Convenience method to record a FAIL result.
     */
    void fail(const QString& category, const QString& testName,
              const QString& message, const QString& details = QString());
    
    /**
     * @brief Convenience method to record a WARN result.
     */
    void warn(const QString& category, const QString& testName,
              const QString& message, const QString& details = QString());
    
    /**
     * @brief Convenience method to record a CRITICAL result.
     */
    void critical(const QString& category, const QString& testName,
                  const QString& message, const QString& details = QString());
    
    /**
     * @brief Convenience method to record an INFO message.
     */
    void info(const QString& category, const QString& message);
    
    /**
     * @brief Start a named timer for a test.
     */
    void startTimer(const QString& testName);
    
    /**
     * @brief Stop timer and return elapsed milliseconds.
     */
    qint64 stopTimer(const QString& testName);
    
    // =========================================================================
    // Summary
    // =========================================================================
    
    int passCount() const { return m_passCount; }
    int failCount() const { return m_failCount; }
    int warnCount() const { return m_warnCount; }
    int criticalCount() const { return m_criticalCount; }
    bool overallPassed() const { return m_failCount == 0 && m_criticalCount == 0; }
    
    /**
     * @brief Get summary string for console output.
     */
    QString summaryText() const;

private:
    void writeConsole(const TestResult& result);
    void writeJsonReport();
    void writeHtmlDashboard();
    QString severityToString(TestSeverity severity) const;
    QString severityToColor(TestSeverity severity) const;
    QString escapeHtml(const QString& text) const;
    
    // Configuration
    QString m_jsonPath;
    QString m_consolePath;
    QString m_htmlPath;
    bool m_verbose;
    ProgressCallback m_progressCallback;
    
    // Session state
    QString m_sessionName;
    QDateTime m_sessionStart;
    QDateTime m_sessionEnd;
    int m_expectedTests;
    bool m_sessionActive;
    
    // Results (protected by mutex)
    mutable QMutex m_mutex;
    QVector<TestResult> m_results;
    int m_passCount;
    int m_failCount;
    int m_warnCount;
    int m_criticalCount;
    
    // Timers
    QMap<QString, QElapsedTimer> m_timers;
    
    // Console file handle
    QFile* m_consoleFile;
    QTextStream* m_consoleStream;
};

#endif // TESTREPORTER_H









