#include "PerformanceBenchmark.h"
#include "../ui/MainWindow.h"
#include "../core/PdfBackend.h"

#include <QApplication>
#include <QThread>
#include <QFile>
#include <QJsonDocument>
#include <QDebug>
#include <algorithm>
#include <numeric>

PerformanceBenchmark::PerformanceBenchmark(QObject* parent)
    : QObject(parent)
{
}

void PerformanceBenchmark::processEvents()
{
    QApplication::processEvents();
    QThread::msleep(10);
    QApplication::processEvents();
}

PerformanceBenchmark::TimingResult PerformanceBenchmark::calculateStats(
    const QString& operation, const QVector<double>& samples)
{
    TimingResult result;
    result.operation = operation;
    result.samples = samples;
    result.sampleCount = samples.size();
    
    if (samples.isEmpty()) return result;
    
    result.minMs = *std::min_element(samples.begin(), samples.end());
    result.maxMs = *std::max_element(samples.begin(), samples.end());
    result.avgMs = std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
    
    // Calculate median
    QVector<double> sorted = samples;
    std::sort(sorted.begin(), sorted.end());
    int mid = sorted.size() / 2;
    if (sorted.size() % 2 == 0) {
        result.medianMs = (sorted[mid - 1] + sorted[mid]) / 2.0;
    } else {
        result.medianMs = sorted[mid];
    }
    
    return result;
}

PerformanceBenchmark::BenchmarkReport PerformanceBenchmark::runFullBenchmark(
    MainWindow* window, const QString& pdfPath, int iterations)
{
    BenchmarkReport report;
    report.pdfPath = pdfPath;
    
    qDebug() << "\n========================================";
    qDebug() << "PERFORMANCE BENCHMARK STARTING";
    qDebug() << "PDF:" << pdfPath;
    qDebug() << "Iterations:" << iterations;
    qDebug() << "========================================\n";
    
    // Open PDF if not already open
    PdfBackend& backend = PdfBackend::instance();
    if (!backend.isOpen() || backend.currentPath() != pdfPath) {
        if (!backend.openPdf(pdfPath)) {
            qWarning() << "Failed to open PDF for benchmarking";
            return report;
        }
    }
    report.pageCount = backend.pageCount();
    
    int totalTests = 5;
    int currentTest = 0;
    
    // 1. Cached page switching
    emit progressUpdate(++currentTest, totalTests, "Cached page switching");
    qDebug() << "[BENCH] Testing cached page switching...";
    report.results.append(benchmarkCachedPageLoad(window, iterations));
    
    // 2. Uncached page switching
    emit progressUpdate(++currentTest, totalTests, "Uncached page switching");
    qDebug() << "[BENCH] Testing uncached page switching...";
    report.results.append(benchmarkUncachedPageLoad(window, iterations));
    
    // 3. PDF rendering
    emit progressUpdate(++currentTest, totalTests, "PDF rendering");
    qDebug() << "[BENCH] Testing PDF rendering...";
    report.results.append(benchmarkPdfRendering(pdfPath, 0, iterations));
    
    // 4. Page switching (mixed)
    emit progressUpdate(++currentTest, totalTests, "Page switching (mixed)");
    qDebug() << "[BENCH] Testing page switching...";
    report.results.append(benchmarkPageSwitching(window, iterations));
    
    // 5. Text search
    emit progressUpdate(++currentTest, totalTests, "Text search");
    qDebug() << "[BENCH] Testing text search...";
    report.results.append(benchmarkTextSearch(window, "steel", iterations));
    
    // Analyze results and generate suggestions
    report.optimizationSuggestions = analyzeAndSuggest(report);
    report.overallScore = calculateOverallScore(report);
    
    printSummary(report);
    
    emit benchmarkComplete(report);
    return report;
}

PerformanceBenchmark::TimingResult PerformanceBenchmark::benchmarkPageSwitching(
    MainWindow* window, int iterations)
{
    QVector<double> samples;
    int pageCount = PdfBackend::instance().pageCount();
    if (pageCount < 2) {
        qWarning() << "Need at least 2 pages for page switching benchmark";
        return calculateStats("Page Switching", samples);
    }
    
    // Warm up
    window->selectPageForTest(0);
    processEvents();
    
    for (int i = 0; i < iterations; ++i) {
        int targetPage = (i % (pageCount - 1)) + 1;  // Cycle through pages
        
        QElapsedTimer timer;
        timer.start();
        
        window->selectPageForTest(targetPage);
        processEvents();
        
        samples.append(timer.elapsed());
    }
    
    return calculateStats("Page Switching (Mixed)", samples);
}

PerformanceBenchmark::TimingResult PerformanceBenchmark::benchmarkCachedPageLoad(
    MainWindow* window, int iterations)
{
    QVector<double> samples;
    
    // First, ensure page 0 is loaded and cached
    window->selectPageForTest(0);
    processEvents();
    QThread::msleep(500);  // Wait for any background processing
    processEvents();
    
    // Now switch away and back to test cached load
    for (int i = 0; i < iterations; ++i) {
        // Switch to page 1
        window->selectPageForTest(1);
        processEvents();
        
        // Now time switching back to page 0 (should be cached)
        QElapsedTimer timer;
        timer.start();
        
        window->selectPageForTest(0);
        processEvents();
        
        samples.append(timer.elapsed());
    }
    
    return calculateStats("Cached Page Load", samples);
}

PerformanceBenchmark::TimingResult PerformanceBenchmark::benchmarkUncachedPageLoad(
    MainWindow* window, int iterations)
{
    QVector<double> samples;
    int pageCount = PdfBackend::instance().pageCount();
    
    for (int i = 0; i < iterations && i < pageCount; ++i) {
        // Clear cache for this page
        window->clearPageCacheForTest(i);
        processEvents();
        
        QElapsedTimer timer;
        timer.start();
        
        window->selectPageForTest(i);
        processEvents();
        
        // Wait for rendering to complete
        QThread::msleep(50);
        processEvents();
        
        samples.append(timer.elapsed());
    }
    
    return calculateStats("Uncached Page Load", samples);
}

PerformanceBenchmark::TimingResult PerformanceBenchmark::benchmarkPdfRendering(
    const QString& pdfPath, int pageIndex, int iterations)
{
    QVector<double> samples;
    PdfBackend& backend = PdfBackend::instance();
    
    if (!backend.isOpen()) {
        backend.openPdf(pdfPath);
    }
    
    for (int i = 0; i < iterations; ++i) {
        QElapsedTimer timer;
        timer.start();
        
        QImage image = backend.renderPage(pageIndex, 150);
        
        double elapsed = timer.elapsed();
        samples.append(elapsed);
        
        if (image.isNull()) {
            qWarning() << "Render failed on iteration" << i;
        }
    }
    
    return calculateStats("PDF Rendering (150 DPI)", samples);
}

PerformanceBenchmark::TimingResult PerformanceBenchmark::benchmarkTextSearch(
    MainWindow* window, const QString& query, int iterations)
{
    QVector<double> samples;
    
    for (int i = 0; i < iterations; ++i) {
        QElapsedTimer timer;
        timer.start();
        
        int resultCount = window->performSearchForTest(query);
        processEvents();
        
        samples.append(timer.elapsed());
        Q_UNUSED(resultCount);
    }
    
    return calculateStats("Text Search", samples);
}

QStringList PerformanceBenchmark::analyzeAndSuggest(const BenchmarkReport& report)
{
    QStringList suggestions;
    
    for (const TimingResult& result : report.results) {
        if (result.operation.contains("Uncached") && result.avgMs > 500) {
            suggestions.append(QString("SLOW: %1 averaging %.0f ms - Consider background preloading")
                .arg(result.operation).arg(result.avgMs));
        }
        
        if (result.operation.contains("Cached") && result.avgMs > 100) {
            suggestions.append(QString("SLOW: %1 averaging %.0f ms - Cache retrieval should be < 50ms")
                .arg(result.operation).arg(result.avgMs));
        }
        
        if (result.operation.contains("Rendering") && result.avgMs > 1000) {
            suggestions.append(QString("SLOW: %1 averaging %.0f ms - Consider lower DPI or progressive rendering")
                .arg(result.operation).arg(result.avgMs));
        }
        
        if (result.operation.contains("Page Switching") && result.avgMs > 200) {
            suggestions.append(QString("SLOW: %1 averaging %.0f ms - Check for blocking operations on UI thread")
                .arg(result.operation).arg(result.avgMs));
        }
        
        if (result.operation.contains("Search") && result.avgMs > 500) {
            suggestions.append(QString("SLOW: %1 averaging %.0f ms - Consider indexing or caching search results")
                .arg(result.operation).arg(result.avgMs));
        }
        
        // Check for high variance (inconsistent performance)
        if (result.sampleCount > 2 && result.maxMs > result.avgMs * 3) {
            suggestions.append(QString("HIGH VARIANCE: %1 has spikes up to %.0f ms (avg %.0f ms) - Possible GC or blocking I/O")
                .arg(result.operation).arg(result.maxMs).arg(result.avgMs));
        }
    }
    
    if (suggestions.isEmpty()) {
        suggestions.append("Performance looks good! No major issues detected.");
    }
    
    return suggestions;
}

double PerformanceBenchmark::calculateOverallScore(const BenchmarkReport& report)
{
    // Scoring: Start at 100, deduct points for slow operations
    double score = 100.0;
    
    for (const TimingResult& result : report.results) {
        if (result.operation.contains("Cached") && result.avgMs > 50) {
            score -= std::min(20.0, (result.avgMs - 50) / 10.0);
        }
        if (result.operation.contains("Uncached") && result.avgMs > 500) {
            score -= std::min(20.0, (result.avgMs - 500) / 50.0);
        }
        if (result.operation.contains("Page Switching") && result.avgMs > 100) {
            score -= std::min(30.0, (result.avgMs - 100) / 20.0);
        }
    }
    
    return std::max(0.0, score);
}

void PerformanceBenchmark::printSummary(const BenchmarkReport& report)
{
    qDebug() << "\n========================================";
    qDebug() << "BENCHMARK RESULTS";
    qDebug() << "========================================";
    qDebug() << "PDF:" << report.pdfPath;
    qDebug() << "Pages:" << report.pageCount;
    qDebug() << "";
    
    for (const TimingResult& result : report.results) {
        qDebug().noquote() << QString("%-30s  avg: %6.1f ms  min: %6.1f ms  max: %6.1f ms")
            .arg(result.operation)
            .arg(result.avgMs)
            .arg(result.minMs)
            .arg(result.maxMs);
    }
    
    qDebug() << "";
    qDebug() << "OVERALL SCORE:" << QString::number(report.overallScore, 'f', 1) << "/ 100";
    qDebug() << "";
    
    if (!report.optimizationSuggestions.isEmpty()) {
        qDebug() << "SUGGESTIONS:";
        for (const QString& suggestion : report.optimizationSuggestions) {
            qDebug().noquote() << "  •" << suggestion;
        }
    }
    
    qDebug() << "========================================\n";
}

QJsonObject PerformanceBenchmark::generateJsonReport(const BenchmarkReport& report)
{
    QJsonObject json;
    json["pdfPath"] = report.pdfPath;
    json["pageCount"] = report.pageCount;
    json["overallScore"] = report.overallScore;
    
    QJsonArray resultsArray;
    for (const TimingResult& result : report.results) {
        QJsonObject resultObj;
        resultObj["operation"] = result.operation;
        resultObj["avgMs"] = result.avgMs;
        resultObj["minMs"] = result.minMs;
        resultObj["maxMs"] = result.maxMs;
        resultObj["medianMs"] = result.medianMs;
        resultObj["sampleCount"] = result.sampleCount;
        resultsArray.append(resultObj);
    }
    json["results"] = resultsArray;
    
    QJsonArray suggestionsArray;
    for (const QString& s : report.optimizationSuggestions) {
        suggestionsArray.append(s);
    }
    json["suggestions"] = suggestionsArray;
    
    return json;
}

bool PerformanceBenchmark::saveReport(const BenchmarkReport& report, const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "Failed to save benchmark report to" << filePath;
        return false;
    }
    
    QJsonDocument doc(generateJsonReport(report));
    file.write(doc.toJson(QJsonDocument::Indented));
    file.close();
    
    qDebug() << "Benchmark report saved to" << filePath;
    return true;
}

