#ifndef PERFORMANCEBENCHMARK_H
#define PERFORMANCEBENCHMARK_H

#include <QObject>
#include <QString>
#include <QVector>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QJsonArray>

class MainWindow;

/**
 * @brief Performance benchmarking and optimization analysis.
 * 
 * Measures timing for key operations:
 * - Page switching (cached vs uncached)
 * - PDF rendering
 * - Text extraction
 * - Search operations
 * - Cache effectiveness
 * 
 * Generates reports with optimization suggestions.
 */
class PerformanceBenchmark : public QObject
{
    Q_OBJECT

public:
    struct TimingResult {
        QString operation;
        double minMs = 0;
        double maxMs = 0;
        double avgMs = 0;
        double medianMs = 0;
        int sampleCount = 0;
        QVector<double> samples;
    };

    struct BenchmarkReport {
        QString pdfPath;
        int pageCount = 0;
        QVector<TimingResult> results;
        QStringList optimizationSuggestions;
        double overallScore = 0;  // 0-100, higher is better
    };

    explicit PerformanceBenchmark(QObject* parent = nullptr);
    ~PerformanceBenchmark() = default;

    /**
     * @brief Run full benchmark suite.
     * @param window MainWindow instance
     * @param pdfPath PDF file to test with
     * @param iterations Number of iterations per test
     * @return Benchmark report with timings and suggestions
     */
    BenchmarkReport runFullBenchmark(MainWindow* window, const QString& pdfPath, int iterations = 10);

    /**
     * @brief Benchmark page switching performance.
     */
    TimingResult benchmarkPageSwitching(MainWindow* window, int iterations);

    /**
     * @brief Benchmark cached vs uncached page loads.
     */
    TimingResult benchmarkCachedPageLoad(MainWindow* window, int iterations);
    TimingResult benchmarkUncachedPageLoad(MainWindow* window, int iterations);

    /**
     * @brief Benchmark PDF rendering.
     */
    TimingResult benchmarkPdfRendering(const QString& pdfPath, int pageIndex, int iterations);

    /**
     * @brief Benchmark text search.
     */
    TimingResult benchmarkTextSearch(MainWindow* window, const QString& query, int iterations);

    /**
     * @brief Generate JSON report.
     */
    QJsonObject generateJsonReport(const BenchmarkReport& report);

    /**
     * @brief Save report to file.
     */
    bool saveReport(const BenchmarkReport& report, const QString& filePath);

    /**
     * @brief Print summary to console.
     */
    void printSummary(const BenchmarkReport& report);

signals:
    void progressUpdate(int current, int total, const QString& currentTest);
    void benchmarkComplete(const BenchmarkReport& report);

private:
    TimingResult calculateStats(const QString& operation, const QVector<double>& samples);
    QStringList analyzeAndSuggest(const BenchmarkReport& report);
    double calculateOverallScore(const BenchmarkReport& report);
    void processEvents();
};

#endif // PERFORMANCEBENCHMARK_H

