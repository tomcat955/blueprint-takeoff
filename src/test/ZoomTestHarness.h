#ifndef ZOOMTESTHARNESS_H
#define ZOOMTESTHARNESS_H

#include <QObject>
#include <QRectF>
#include <QString>
#include <QVector>

class BlueprintView;

/**
 * @brief Test harness for automated zoom functionality validation.
 * 
 * Provides methods to:
 * - Trigger zoom operations programmatically
 * - Capture before/after state
 * - Validate expected vs actual results
 * - Generate test reports
 */
class ZoomTestHarness : public QObject
{
    Q_OBJECT

public:
    struct TestResult {
        QString testName;
        bool passed;
        QString message;
        QRectF inputRect;
        QRectF expectedVisibleArea;
        QRectF actualVisibleArea;
        double expectedScale;
        double actualScale;
    };

    struct ZoomState {
        QRectF visibleSceneRect;
        double scale;
        QPointF centerPoint;
        QSize viewportSize;
    };

    explicit ZoomTestHarness(BlueprintView* view, QObject* parent = nullptr);

    /**
     * @brief Run all zoom tests and return results.
     */
    QVector<TestResult> runAllTests();

    /**
     * @brief Test zoom to a specific rectangle.
     */
    TestResult testZoomToRect(const QString& testName, const QRectF& rect, 
                               double fillRatio, double expectedScale);

    /**
     * @brief Capture current zoom state.
     */
    ZoomState captureState() const;

    /**
     * @brief Verify the target rect is visible and properly sized.
     * @param rect The rectangle that should be visible
     * @param fillRatio Expected fill ratio
     * @return true if validation passes
     */
    bool validateZoom(const QRectF& rect, double fillRatio) const;

    /**
     * @brief Generate a test report string.
     */
    QString generateReport(const QVector<TestResult>& results) const;

    /**
     * @brief Write test report to file.
     */
    void writeReportToFile(const QVector<TestResult>& results, const QString& path);

signals:
    void testStarted(const QString& testName);
    void testCompleted(const TestResult& result);
    void allTestsCompleted(int passed, int failed);

private:
    BlueprintView* m_view;
};

#endif // ZOOMTESTHARNESS_H











