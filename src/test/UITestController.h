#ifndef UITESTCONTROLLER_H
#define UITESTCONTROLLER_H

#include <QObject>
#include <QString>
#include <QVector>
#include <QRectF>
#include <QVariantMap>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

class MainWindow;

/**
 * @brief Orchestrates automated UI tests for the Blueprint Takeoff application.
 * 
 * Provides programmatic control over UI interactions:
 * - Loading PDFs
 * - Performing searches
 * - Clicking search results
 * - Verifying zoom behavior
 * 
 * All operations are logged and results can be exported to JSON.
 */
class UITestController : public QObject
{
    Q_OBJECT

public:
    struct TestResult {
        QString stepName;
        bool passed;
        QString details;
        QVariantMap metrics;
        qint64 durationMs;
        
        QJsonObject toJson() const {
            QJsonObject obj;
            obj["step"] = stepName;
            obj["passed"] = passed;
            obj["details"] = details;
            obj["duration_ms"] = durationMs;
            if (!metrics.isEmpty()) {
                obj["metrics"] = QJsonObject::fromVariantMap(metrics);
            }
            return obj;
        }
    };

    struct TestReport {
        QString testName;
        QString pdfPath;
        QString searchTerm;
        QVector<TestResult> steps;
        bool overallPassed;
        qint64 totalDurationMs;
        
        QJsonDocument toJson() const {
            QJsonObject obj;
            obj["testName"] = testName;
            obj["pdfPath"] = pdfPath;
            obj["searchTerm"] = searchTerm;
            obj["overallPassed"] = overallPassed;
            obj["totalDuration_ms"] = totalDurationMs;
            
            QJsonArray stepsArray;
            for (const auto& step : steps) {
                stepsArray.append(step.toJson());
            }
            obj["steps"] = stepsArray;
            
            return QJsonDocument(obj);
        }
    };

    explicit UITestController(MainWindow* window, QObject* parent = nullptr);
    ~UITestController() override = default;

    /**
     * @brief Run the complete search-zoom test workflow.
     * @param pdfPath Path to PDF file to test with
     * @param searchTerm Term to search for
     * @return Test report with all step results
     */
    TestReport runSearchZoomTest(const QString& pdfPath, const QString& searchTerm);

    /**
     * @brief Run rapid navigation stress test.
     * @param pdfPath Path to PDF file to test with
     * @param searchTerm Term to search for
     * @param iterations Number of rapid Next clicks
     * @param delayMs Delay between clicks (0 = as fast as possible)
     * @return Test report with detailed zoom tracking
     */
    TestReport runRapidNavigationTest(const QString& pdfPath, const QString& searchTerm,
                                       int iterations = 10, int delayMs = 50);

    /**
     * @brief Run individual test steps.
     */
    TestResult stepLoadPdf(const QString& path);
    TestResult stepWaitForExtraction(int timeoutMs = 30000);
    TestResult stepPerformSearch(const QString& term);
    TestResult stepClickSearchResult(int resultIndex);
    TestResult stepVerifyZoom();
    TestResult stepRapidNavigation(int iterations, int delayMs);

    /**
     * @brief Run Trade Lens stress test - rapidly clicking through findings.
     * @param pdfPath Path to PDF file to test with
     * @param iterations Number of finding clicks
     * @param delayMs Delay between clicks
     * @return Test report with crash logging
     */
    TestReport runTradeLensStressTest(const QString& pdfPath, int iterations = 50, int delayMs = 100);
    
    TestResult stepTradeLensScan();
    TestResult stepClickTradeLensFinding(int index);
    TestResult stepRapidTradeLensNavigation(int iterations, int delayMs);

    /**
     * @brief Save test report to JSON file.
     */
    bool saveReport(const TestReport& report, const QString& path);

    /**
     * @brief Print test report to console.
     */
    void printReport(const TestReport& report);

signals:
    void stepStarted(const QString& stepName);
    void stepCompleted(const TestResult& result);
    void testCompleted(const TestReport& report);

private:
    MainWindow* m_window;
    QVector<QRectF> m_lastHighlights;
    QString m_lastSearchTerm;
    
    // Helper methods
    void log(const QString& message);
    void processEvents(int ms = 100);
};

#endif // UITESTCONTROLLER_H

