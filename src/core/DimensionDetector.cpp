#include "DimensionDetector.h"
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

DimensionDetector::DimensionDetector()
    : m_confidenceThreshold(0.70)
{
}

DimensionMatch DimensionDetector::findBestMatch(
    const QVector<QPointF>& measurementPoints,
    const QVector<ProjectDatabase::TextBox>& ocrBoxes,
    double marginPx)
{
    DimensionMatch result;
    
    if (measurementPoints.isEmpty() || ocrBoxes.isEmpty()) {
        return result;
    }
    
    // Compute measurement bounding box and expand by margin
    QRectF measurementBbox = computeMeasurementBbox(measurementPoints);
    QRectF searchRegion = measurementBbox.adjusted(-marginPx, -marginPx, marginPx, marginPx);
    
    // Filter OCR boxes in the search region
    QVector<ProjectDatabase::TextBox> nearbyBoxes;
    for (const ProjectDatabase::TextBox& box : ocrBoxes) {
        QRectF boxRect(box.x_px, box.y_px, box.w_px, box.h_px);
        if (searchRegion.intersects(boxRect)) {
            nearbyBoxes.append(box);
        }
    }
    
    if (nearbyBoxes.isEmpty()) {
        return result;
    }
    
    // Sort boxes by reading order (top-to-bottom, left-to-right)
    std::sort(nearbyBoxes.begin(), nearbyBoxes.end(),
        [](const ProjectDatabase::TextBox& a, const ProjectDatabase::TextBox& b) {
            int lineA = static_cast<int>(a.y_px / 20);
            int lineB = static_cast<int>(b.y_px / 20);
            if (lineA != lineB) return lineA < lineB;
            return a.x_px < b.x_px;
        });
    
    QVector<DimensionMatch> candidates;
    
    // Try single tokens first
    for (const ProjectDatabase::TextBox& box : nearbyBoxes) {
        double inches;
        if (parseDimension(box.text, inches) && isReasonableLength(inches)) {
            DimensionMatch match;
            match.found = true;
            match.lengthInches = inches;
            match.sourceText = box.text;
            match.bboxPx = QRectF(box.x_px, box.y_px, box.w_px, box.h_px);
            match.confidence = box.confidence > 0 ? box.confidence : 0.8;  // Default if not provided
            match.distanceToMeasurement = distance(rectCenter(measurementBbox), rectCenter(match.bboxPx));
            candidates.append(match);
        }
    }
    
    // Try combining adjacent tokens (up to 5 tokens)
    for (int windowSize = 2; windowSize <= 5 && windowSize <= nearbyBoxes.size(); ++windowSize) {
        for (int i = 0; i <= nearbyBoxes.size() - windowSize; ++i) {
            // Check if tokens are on same line (within 20px Y)
            bool sameLine = true;
            double baseY = nearbyBoxes[i].y_px;
            for (int j = 1; j < windowSize; ++j) {
                if (std::abs(nearbyBoxes[i + j].y_px - baseY) > 20) {
                    sameLine = false;
                    break;
                }
            }
            if (!sameLine) continue;
            
            // Combine text
            QString combined;
            QRectF combinedBbox;
            double avgConfidence = 0;
            
            for (int j = 0; j < windowSize; ++j) {
                const ProjectDatabase::TextBox& box = nearbyBoxes[i + j];
                if (!combined.isEmpty()) combined += " ";
                combined += box.text;
                
                QRectF boxRect(box.x_px, box.y_px, box.w_px, box.h_px);
                if (combinedBbox.isNull()) {
                    combinedBbox = boxRect;
                } else {
                    combinedBbox = combinedBbox.united(boxRect);
                }
                avgConfidence += (box.confidence > 0 ? box.confidence : 0.8);
            }
            avgConfidence /= windowSize;
            
            double inches;
            if (parseDimension(combined, inches) && isReasonableLength(inches)) {
                // Check for duplicate (same length already found)
                bool isDuplicate = false;
                for (const DimensionMatch& existing : candidates) {
                    if (std::abs(existing.lengthInches - inches) < 0.01) {
                        isDuplicate = true;
                        break;
                    }
                }
                
                if (!isDuplicate) {
                    DimensionMatch match;
                    match.found = true;
                    match.lengthInches = inches;
                    match.sourceText = combined;
                    match.bboxPx = combinedBbox;
                    match.confidence = avgConfidence * 0.9;  // Slight penalty for combined
                    match.distanceToMeasurement = distance(rectCenter(measurementBbox), rectCenter(match.bboxPx));
                    candidates.append(match);
                }
            }
        }
    }
    
    if (candidates.isEmpty()) {
        return result;
    }
    
    // Score all candidates
    for (DimensionMatch& match : candidates) {
        double score = scoreCandidate(match, measurementBbox, marginPx);
        match.confidence = score;  // Update confidence to final score
    }
    
    // Sort by score (highest first)
    std::sort(candidates.begin(), candidates.end(),
        [](const DimensionMatch& a, const DimensionMatch& b) {
            return a.confidence > b.confidence;
        });
    
    // Return best if above threshold
    if (candidates.first().confidence >= m_confidenceThreshold) {
        return candidates.first();
    }
    
    return result;
}

bool DimensionDetector::parseDimension(const QString& text, double& outInches) const
{
    QString cleaned = text.trimmed().toUpper();
    
    // Pattern 1: Feet and inches - 10'-6", 10' 6", 10'6", 10'-6, etc.
    static QRegularExpression feetInches(
        R"((\d+)\s*['′]\s*[-–]?\s*(\d+)\s*["″]?)",
        QRegularExpression::CaseInsensitiveOption);
    
    QRegularExpressionMatch match = feetInches.match(cleaned);
    if (match.hasMatch()) {
        int feet = match.captured(1).toInt();
        int inches = match.captured(2).toInt();
        if (inches < 12) {  // Valid inches
            outInches = feet * 12.0 + inches;
            return true;
        }
    }
    
    // Pattern 2: Feet only - 10', 10 FT
    static QRegularExpression feetOnly(
        R"((\d+)\s*['′](?!\s*\d))",
        QRegularExpression::CaseInsensitiveOption);
    
    match = feetOnly.match(cleaned);
    if (match.hasMatch()) {
        int feet = match.captured(1).toInt();
        outInches = feet * 12.0;
        return true;
    }
    
    // Pattern 3: Inches only - 126", 126 IN
    static QRegularExpression inchesOnly(
        R"((\d+)\s*["″])",
        QRegularExpression::CaseInsensitiveOption);
    
    match = inchesOnly.match(cleaned);
    if (match.hasMatch()) {
        int inches = match.captured(1).toInt();
        outInches = inches;
        return true;
    }
    
    // Pattern 4: Shorthand feet-inches - 10-6 (interpreted as 10'-6")
    static QRegularExpression shorthand(
        R"(^(\d{1,2})\s*[-–]\s*(\d{1,2})$)",
        QRegularExpression::CaseInsensitiveOption);
    
    match = shorthand.match(cleaned);
    if (match.hasMatch()) {
        int feet = match.captured(1).toInt();
        int inches = match.captured(2).toInt();
        if (inches < 12 && feet > 0 && feet < 100) {
            outInches = feet * 12.0 + inches;
            return true;
        }
    }
    
    // Pattern 5: Decimal feet - 10.5'
    static QRegularExpression decimalFeet(
        R"((\d+\.?\d*)\s*['′])",
        QRegularExpression::CaseInsensitiveOption);
    
    match = decimalFeet.match(cleaned);
    if (match.hasMatch()) {
        double feet = match.captured(1).toDouble();
        outInches = feet * 12.0;
        return true;
    }
    
    return false;
}

double DimensionDetector::scoreCandidate(const DimensionMatch& match,
                                         const QRectF& measurementBbox,
                                         double marginPx) const
{
    // Start with base confidence
    double score = match.confidence;
    
    // Distance factor: closer is better (0-1 range)
    double distanceFactor = 1.0 - (match.distanceToMeasurement / marginPx);
    distanceFactor = qBound(0.0, distanceFactor, 1.0);
    score *= (0.5 + 0.5 * distanceFactor);  // Distance contributes up to 50%
    
    // Boost for feet-inches format (more specific)
    if (match.sourceText.contains('\'') && 
        (match.sourceText.contains('"') || match.sourceText.contains('-'))) {
        score *= 1.1;
    }
    
    // Slight penalty for very short or very long lengths
    if (match.lengthInches < 12 || match.lengthInches > 6000) {
        score *= 0.9;
    }
    
    return qBound(0.0, score, 1.0);
}

bool DimensionDetector::isReasonableLength(double inches) const
{
    // Accept lengths from 1 inch to 1000 feet (12000 inches)
    return inches >= 1.0 && inches <= 12000.0;
}

QRectF DimensionDetector::computeMeasurementBbox(const QVector<QPointF>& points) const
{
    if (points.isEmpty()) return QRectF();
    
    double minX = points[0].x(), maxX = points[0].x();
    double minY = points[0].y(), maxY = points[0].y();
    
    for (const QPointF& p : points) {
        minX = qMin(minX, p.x());
        maxX = qMax(maxX, p.x());
        minY = qMin(minY, p.y());
        maxY = qMax(maxY, p.y());
    }
    
    return QRectF(minX, minY, maxX - minX, maxY - minY);
}

QPointF DimensionDetector::rectCenter(const QRectF& rect) const
{
    return rect.center();
}

double DimensionDetector::distance(const QPointF& a, const QPointF& b) const
{
    double dx = b.x() - a.x();
    double dy = b.y() - a.y();
    return std::sqrt(dx * dx + dy * dy);
}











