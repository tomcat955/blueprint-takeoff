#ifndef DIMENSIONDETECTOR_H
#define DIMENSIONDETECTOR_H

#include <QString>
#include <QVector>
#include <QPointF>
#include <QRectF>
#include "ProjectDatabase.h"

/**
 * @brief Result of dimension detection.
 */
struct DimensionMatch {
    bool found = false;              // Whether a valid match was found
    double lengthInches = 0.0;       // Parsed length in inches
    QString sourceText;              // Original OCR text, e.g., "10'-6""
    QRectF bboxPx;                   // Bounding box in page pixels
    double confidence = 0.0;         // Confidence score 0.0 to 1.0
    double distanceToMeasurement = 0.0;  // Distance from measurement center
};

/**
 * @brief Detects dimension text near measurements using OCR text boxes.
 * 
 * Analyzes OCR text boxes near a measurement to find dimension annotations
 * (e.g., "10'-6"", "126"", "3'-0"") and returns the best match with confidence.
 */
class DimensionDetector
{
public:
    DimensionDetector();
    
    /**
     * @brief Find the best dimension match near a measurement.
     * @param measurementPoints Points of the measurement in page pixels
     * @param ocrBoxes OCR text boxes for the page
     * @param marginPx Search margin around measurement bounding box (default 250px)
     * @return DimensionMatch with best result (check .found)
     */
    DimensionMatch findBestMatch(
        const QVector<QPointF>& measurementPoints,
        const QVector<ProjectDatabase::TextBox>& ocrBoxes,
        double marginPx = 250.0);
    
    /**
     * @brief Set minimum confidence threshold for accepting a match.
     * @param threshold Value between 0.0 and 1.0 (default 0.70)
     */
    void setConfidenceThreshold(double threshold) { m_confidenceThreshold = threshold; }
    
    /**
     * @brief Get the current confidence threshold.
     */
    double confidenceThreshold() const { return m_confidenceThreshold; }

private:
    /**
     * @brief Parse dimension text to inches.
     * @param text Text to parse
     * @param outInches Parsed value in inches (output)
     * @return true if parsed successfully
     */
    bool parseDimension(const QString& text, double& outInches) const;
    
    /**
     * @brief Calculate score for a candidate match.
     * @param match The candidate match
     * @param measurementBbox Bounding box of the measurement
     * @param marginPx The search margin
     * @return Score between 0.0 and 1.0
     */
    double scoreCandidate(const DimensionMatch& match, 
                          const QRectF& measurementBbox,
                          double marginPx) const;
    
    /**
     * @brief Check if a length value is reasonable.
     * @param inches Length in inches
     * @return true if within reasonable bounds (1" to 12000")
     */
    bool isReasonableLength(double inches) const;
    
    /**
     * @brief Compute bounding box of measurement points.
     */
    QRectF computeMeasurementBbox(const QVector<QPointF>& points) const;
    
    /**
     * @brief Calculate center of a rectangle.
     */
    QPointF rectCenter(const QRectF& rect) const;
    
    /**
     * @brief Calculate distance between two points.
     */
    double distance(const QPointF& a, const QPointF& b) const;
    
    double m_confidenceThreshold;
};

#endif // DIMENSIONDETECTOR_H











