#ifndef PDFLINEDETECTOR_H
#define PDFLINEDETECTOR_H

#include <QImage>
#include <QPointF>
#include <QVector>
#include <QLineF>

/**
 * @brief A line segment detected in a PDF/image.
 */
struct DetectedLine {
    QPointF start;
    QPointF end;
    bool isHorizontal;
    bool isVertical;
    double length;
    
    QLineF toLineF() const { return QLineF(start, end); }
};

/**
 * @brief Detects line segments in PDF/blueprint images.
 * 
 * Uses simple threshold-based detection to find dark lines
 * on light backgrounds (typical for architectural drawings).
 * Detects both horizontal and vertical line segments.
 */
class PdfLineDetector
{
public:
    PdfLineDetector();
    
    /**
     * @brief Detect line segments in an image.
     * @param image The image to analyze
     * @return Vector of detected line segments
     */
    QVector<DetectedLine> detectLines(const QImage& image);
    
    /**
     * @brief Set the darkness threshold for line detection (0-255).
     * Pixels darker than this are considered part of a line.
     * Default: 100
     */
    void setDarknessThreshold(int threshold) { m_darknessThreshold = threshold; }
    
    /**
     * @brief Set minimum line length in pixels.
     * Shorter segments are filtered out.
     * Default: 20
     */
    void setMinLineLength(int length) { m_minLineLength = length; }
    
    /**
     * @brief Set maximum gap allowed in a line (for dashed lines).
     * Default: 5
     */
    void setMaxGap(int gap) { m_maxGap = gap; }

private:
    /**
     * @brief Scan for horizontal lines.
     */
    QVector<DetectedLine> detectHorizontalLines(const QImage& gray);
    
    /**
     * @brief Scan for vertical lines.
     */
    QVector<DetectedLine> detectVerticalLines(const QImage& gray);
    
    /**
     * @brief Merge nearby parallel lines into single lines.
     */
    QVector<DetectedLine> mergeNearbyLines(const QVector<DetectedLine>& lines);
    
    /**
     * @brief Convert image to grayscale.
     */
    QImage toGrayscale(const QImage& image);
    
    /**
     * @brief Check if a pixel is "dark" (part of a line).
     */
    bool isDark(int grayValue) const { return grayValue < m_darknessThreshold; }
    
    int m_darknessThreshold;
    int m_minLineLength;
    int m_maxGap;
};

#endif // PDFLINEDETECTOR_H











