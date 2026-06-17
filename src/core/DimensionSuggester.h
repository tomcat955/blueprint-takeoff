#ifndef DIMENSIONSUGGESTER_H
#define DIMENSIONSUGGESTER_H

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>
#include "ProjectDatabase.h"

/**
 * @brief Quality metrics for a dimension token.
 */
struct DimensionQualityMetrics {
    int digitCount = 0;           // Count of digit characters
    int dashCount = 0;            // Count of dash/hyphen characters
    int repeatedCharRuns = 0;     // Count of runs of 3+ identical chars
    int maxRepeatedRun = 0;       // Length of longest repeated run
    int length = 0;               // Total character count
    bool hasLetters = false;      // Contains alphabetic characters
    bool hasQuotes = false;       // Contains quote marks
    int consecutiveDigits = 0;    // Longest run of consecutive digits
};

/**
 * @brief Result of quality gate check.
 */
struct QualityGateResult {
    bool passed = true;
    QString rejectionReason;      // Empty if passed
    DimensionQualityMetrics metrics;
};

/**
 * @brief A suggested dimension parsed from OCR text near a segment.
 */
struct DimensionSuggestion {
    QString sourceText;      // Original text, e.g., "10'-6""
    double lengthInches;     // Parsed length in inches, e.g., 126.0
    double confidence;       // Proximity/quality score (0-1, higher = better)
    QRectF textBbox;         // Bounding box of source text
    double distanceToSegment; // Distance from text center to segment
    QString matchedPattern;  // Which pattern matched (for debugging)
    QualityGateResult qualityCheck; // Quality gate result
};

/**
 * @brief Parses OCR text near measurement segments to suggest dimension values.
 * 
 * Looks for common dimension formats like:
 * - 10'-6" (feet and inches)
 * - 10' 6" (feet and inches with space)
 * - 10-6 (shorthand)
 * - 126" (inches only)
 * - 10' (feet only)
 */
class DimensionSuggester
{
public:
    DimensionSuggester() = default;
    
    /**
     * @brief Find dimension suggestions near a segment.
     * @param segA Start point of segment (page pixels)
     * @param segB End point of segment (page pixels)
     * @param ocrBoxes OCR word boxes from the page
     * @param marginPx Margin around segment to search (page pixels)
     * @return Vector of suggestions sorted by confidence (best first)
     */
    QVector<DimensionSuggestion> suggestForSegment(
        QPointF segA, QPointF segB,
        const QVector<ProjectDatabase::TextBox>& ocrBoxes,
        double marginPx = 250.0) const;
    
    /**
     * @brief Try to parse a dimension string to inches.
     * @param text Text to parse (e.g., "10'-6"", "126"")
     * @param outInches Output: parsed length in inches
     * @return true if successfully parsed
     */
    static bool parseToInches(const QString& text, double& outInches);
    
    /**
     * @brief Try to parse a dimension with pattern name and quality check.
     * @param text Text to parse
     * @param outInches Output: parsed length in inches
     * @param outPatternName Output: name of matched pattern
     * @param outQuality Output: quality gate result
     * @return true if successfully parsed and passed quality gate
     */
    static bool parseWithQuality(const QString& text, double& outInches, 
                                 QString& outPatternName, QualityGateResult& outQuality);
    
    /**
     * @brief Compute quality metrics for a text token.
     * @param text Text to analyze
     * @return Quality metrics
     */
    static DimensionQualityMetrics computeQualityMetrics(const QString& text);
    
    /**
     * @brief Check if a token passes the quality gate.
     * @param text Text to check
     * @param parsedInches Parsed inches value (if dimension)
     * @param metrics Pre-computed quality metrics
     * @return Quality gate result
     */
    static QualityGateResult checkQualityGate(const QString& text, double parsedInches,
                                              const DimensionQualityMetrics& metrics);

private:
    /**
     * @brief Check if text matches a dimension pattern and parse it.
     */
    bool matchesDimensionPattern(const QString& text, double& outInches) const;
    
    /**
     * @brief Calculate distance from a point to a line segment.
     */
    double distanceToSegment(QPointF p, QPointF a, QPointF b) const;
    
    /**
     * @brief Get center point of a rectangle.
     */
    QPointF rectCenter(const QRectF& rect) const;
    
    /**
     * @brief Build expanded search region around a segment.
     */
    QRectF buildSearchRegion(QPointF segA, QPointF segB, double margin) const;
};

#endif // DIMENSIONSUGGESTER_H

