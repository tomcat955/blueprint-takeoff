/**
 * @file test_pdf_highlight.cpp
 * @brief Unit test for PDF text search highlighting
 * 
 * This test verifies that findTextRects() returns correct bounding box coordinates
 * for text found in PDFs. It uses a sample PDF with known text content.
 * 
 * Run with: BlueprintTakeoff.exe --run-tests
 */

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QTextStream>
#include <QRectF>
#include <QVector>

#include "../src/core/PdfTextExtractor.h"

// Test configuration
const QString TEST_PDF = "test/sample.pdf";
const QString LOG_FILE = "test_results.log";

// Expected content in the sample PDF (from pdfobject.com/pdf/sample.pdf)
// This PDF contains text like "Sample PDF" and other content
const QString TEST_QUERY = "PDF";  // Should definitely be in any PDF about PDFs

struct TestResult {
    QString testName;
    bool passed;
    QString message;
};

QVector<TestResult> results;

void log(const QString& msg) {
    qDebug().noquote() << msg;
    
    QFile f(LOG_FILE);
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream s(&f);
        s << msg << "\n";
        f.close();
    }
}

void runTest(const QString& name, bool condition, const QString& successMsg, const QString& failMsg) {
    TestResult result;
    result.testName = name;
    result.passed = condition;
    result.message = condition ? successMsg : failMsg;
    results.append(result);
    
    QString status = condition ? "[PASS]" : "[FAIL]";
    log(QString("%1 %2: %3").arg(status).arg(name).arg(result.message));
}

bool runPdfHighlightTests() {
    log("========================================");
    log("PDF Highlight Test Suite");
    log("========================================");
    log("");
    
    // Check if test PDF exists
    bool pdfExists = QFile::exists(TEST_PDF);
    runTest("PDF exists", pdfExists, 
        QString("Found %1").arg(TEST_PDF),
        QString("Missing %1 - download it first").arg(TEST_PDF));
    
    if (!pdfExists) {
        log("\nCannot continue without test PDF.");
        return false;
    }
    
    // Create extractor
    PdfTextExtractor extractor;
    
    // Test 1: findTextRects returns results
    log("");
    log("Test: findTextRects for '" + TEST_QUERY + "'");
    QVector<QRectF> rects = extractor.findTextRects(TEST_PDF, 0, TEST_QUERY);
    
    runTest("findTextRects returns results", !rects.isEmpty(),
        QString("Found %1 rect(s)").arg(rects.size()),
        "No rects returned - search found nothing");
    
    if (rects.isEmpty()) {
        log("\nNo results to validate. Check if PDF has text layer.");
        return false;
    }
    
    // Test 2: Coordinates are reasonable (positive, not too large)
    QRectF firstRect = rects.first();
    log(QString("\nFirst rect: x=%1, y=%2, w=%3, h=%4")
        .arg(firstRect.x(), 0, 'f', 2)
        .arg(firstRect.y(), 0, 'f', 2)
        .arg(firstRect.width(), 0, 'f', 2)
        .arg(firstRect.height(), 0, 'f', 2));
    
    bool xValid = firstRect.x() >= 0 && firstRect.x() < 2000;
    bool yValid = firstRect.y() >= 0 && firstRect.y() < 3000;
    bool wValid = firstRect.width() > 5 && firstRect.width() < 500;
    bool hValid = firstRect.height() > 5 && firstRect.height() < 100;
    
    runTest("X coordinate reasonable", xValid,
        QString("x=%1 is in valid range [0, 2000)").arg(firstRect.x(), 0, 'f', 2),
        QString("x=%1 is out of expected range").arg(firstRect.x(), 0, 'f', 2));
    
    runTest("Y coordinate reasonable", yValid,
        QString("y=%1 is in valid range [0, 3000)").arg(firstRect.y(), 0, 'f', 2),
        QString("y=%1 is out of expected range").arg(firstRect.y(), 0, 'f', 2));
    
    runTest("Width reasonable", wValid,
        QString("w=%1 is in valid range (5, 500)").arg(firstRect.width(), 0, 'f', 2),
        QString("w=%1 is out of expected range - might be whole page!").arg(firstRect.width(), 0, 'f', 2));
    
    runTest("Height reasonable", hValid,
        QString("h=%1 is in valid range (5, 100)").arg(firstRect.height(), 0, 'f', 2),
        QString("h=%1 is out of expected range").arg(firstRect.height(), 0, 'f', 2));
    
    // Test 3: Rect is valid
    runTest("Rect is valid", firstRect.isValid(),
        "Rect has valid geometry",
        "Rect has invalid geometry (width or height <= 0)");
    
    // Summary
    log("");
    log("========================================");
    int passed = 0, failed = 0;
    for (const TestResult& r : results) {
        if (r.passed) passed++;
        else failed++;
    }
    log(QString("Results: %1 passed, %2 failed").arg(passed).arg(failed));
    log("========================================");
    
    return failed == 0;
}

// Export for use from main app
extern "C" {
    bool runHighlightTests() {
        // Clear log file
        QFile::remove(LOG_FILE);
        return runPdfHighlightTests();
    }
}











