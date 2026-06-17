#include "DimensionSuggester.h"
#include <QRegularExpression>
#include <cmath>
#include <algorithm>
#include <optional>

namespace {

/**
 * @brief Normalize unicode characters to ASCII equivalents.
 * 
 * Converts:
 * - Prime (′) and right single quote (') -> apostrophe (')
 * - Double prime (″) and curly quotes (" ") -> quote (")
 * - En dash (–) and em dash (—) -> hyphen (-)
 * - Diameter (Ø) and similar -> stripped
 */
QString normalizeText(const QString& text) {
    QString result = text;
    
    // Normalize foot marks: prime and curly quotes -> '
    result.replace(QChar(0x2032), QChar('\'')); // ′ prime
    result.replace(QChar(0x2019), QChar('\'')); // ' right single quotation
    result.replace(QChar(0x2018), QChar('\'')); // ' left single quotation
    
    // Normalize inch marks: double prime and curly quotes -> "
    result.replace(QChar(0x2033), QChar('"'));  // ″ double prime
    result.replace(QChar(0x201D), QChar('"'));  // " right double quotation
    result.replace(QChar(0x201C), QChar('"'));  // " left double quotation
    
    // Normalize dashes: en/em dash -> hyphen
    result.replace(QChar(0x2013), QChar('-'));  // – en dash
    result.replace(QChar(0x2014), QChar('-'));  // — em dash
    
    return result;
}

/**
 * @brief Strip leading non-numeric prefix symbols like Ø, R, ∅, etc.
 */
QString stripPrefixSymbols(const QString& text) {
    QString result = text.trimmed();
    
    // Common dimension prefix symbols
    static QRegularExpression prefixPattern(
        R"(^[ØORØ∅#×xX\s]+)",
        QRegularExpression::CaseInsensitiveOption);
    
    result.replace(prefixPattern, "");
    return result.trimmed();
}

/**
 * @brief Parse a fraction string "a/b" to a double.
 * @param fracStr Fraction string like "3/8" or "1/2"
 * @return The fraction value, or std::nullopt if invalid
 */
std::optional<double> parseFraction(const QString& fracStr) {
    static QRegularExpression fracPattern(R"((\d+)\s*/\s*(\d+))");
    
    QRegularExpressionMatch match = fracPattern.match(fracStr);
    if (!match.hasMatch()) {
        return std::nullopt;
    }
    
    int numerator = match.captured(1).toInt();
    int denominator = match.captured(2).toInt();
    
    if (denominator == 0) {
        return std::nullopt;
    }
    
    return static_cast<double>(numerator) / static_cast<double>(denominator);
}

/**
 * @brief Parse a mixed number or fraction inch string.
 * 
 * Supported forms:
 * - "3/8" -> 0.375 (pure fraction)
 * - "1-1/2" or "1 1/2" -> 1.5 (mixed number)
 * - "2-3/8" -> 2.375 (mixed number)
 * 
 * @param inchStr The inch component string (without inch mark)
 * @return The value in inches, or std::nullopt if invalid
 */
std::optional<double> parseFractionalInches(const QString& inchStr) {
    QString cleaned = inchStr.trimmed();
    
    // Check if this contains a fraction (must have '/')
    if (!cleaned.contains('/')) {
        return std::nullopt;
    }
    
    // Pattern: mixed number "n-a/b" or "n a/b" where n is whole part
    static QRegularExpression mixedPattern(
        R"(^(\d+)\s*[-\s]\s*(\d+)\s*/\s*(\d+)$)");
    
    QRegularExpressionMatch match = mixedPattern.match(cleaned);
    if (match.hasMatch()) {
        int wholePart = match.captured(1).toInt();
        int numerator = match.captured(2).toInt();
        int denominator = match.captured(3).toInt();
        
        if (denominator == 0) {
            return std::nullopt;
        }
        
        return wholePart + static_cast<double>(numerator) / static_cast<double>(denominator);
    }
    
    // Pattern: pure fraction "a/b"
    static QRegularExpression purePattern(R"(^(\d+)\s*/\s*(\d+)$)");
    match = purePattern.match(cleaned);
    if (match.hasMatch()) {
        int numerator = match.captured(1).toInt();
        int denominator = match.captured(2).toInt();
        
        if (denominator == 0) {
            return std::nullopt;
        }
        
        return static_cast<double>(numerator) / static_cast<double>(denominator);
    }
    
    return std::nullopt;
}

} // anonymous namespace

QVector<DimensionSuggestion> DimensionSuggester::suggestForSegment(
    QPointF segA, QPointF segB,
    const QVector<ProjectDatabase::TextBox>& ocrBoxes,
    double marginPx) const
{
    QVector<DimensionSuggestion> suggestions;
    
    if (ocrBoxes.isEmpty()) {
        return suggestions;
    }
    
    // Build search region around segment
    QRectF searchRegion = buildSearchRegion(segA, segB, marginPx);
    
    // Calculate segment center for distance scoring
    QPointF segCenter((segA.x() + segB.x()) / 2.0, (segA.y() + segB.y()) / 2.0);
    
    // Collect all text boxes in the search region
    QVector<ProjectDatabase::TextBox> nearbyBoxes;
    for (const ProjectDatabase::TextBox& box : ocrBoxes) {
        QRectF boxRect(box.x_px, box.y_px, box.w_px, box.h_px);
        if (searchRegion.intersects(boxRect)) {
            nearbyBoxes.append(box);
        }
    }
    
    if (nearbyBoxes.isEmpty()) {
        return suggestions;
    }
    
    // Sort by reading order (top-to-bottom, left-to-right)
    std::sort(nearbyBoxes.begin(), nearbyBoxes.end(),
        [](const ProjectDatabase::TextBox& a, const ProjectDatabase::TextBox& b) {
            // Group by approximate Y (within 20 pixels = same line)
            int lineA = static_cast<int>(a.y_px / 20);
            int lineB = static_cast<int>(b.y_px / 20);
            if (lineA != lineB) return lineA < lineB;
            return a.x_px < b.x_px;
        });
    
    // Try individual text boxes
    for (const ProjectDatabase::TextBox& box : nearbyBoxes) {
        double inches;
        if (matchesDimensionPattern(box.text, inches)) {
            DimensionSuggestion sugg;
            sugg.sourceText = box.text;
            sugg.lengthInches = inches;
            sugg.textBbox = QRectF(box.x_px, box.y_px, box.w_px, box.h_px);
            sugg.distanceToSegment = distanceToSegment(rectCenter(sugg.textBbox), segA, segB);
            
            // Calculate confidence based on distance (closer = better)
            // Max confidence at distance 0, min at marginPx
            sugg.confidence = qMax(0.0, 1.0 - (sugg.distanceToSegment / marginPx));
            
            // Boost confidence for feet+inches format
            if (box.text.contains('\'') && (box.text.contains('"') || box.text.contains('-'))) {
                sugg.confidence = qMin(1.0, sugg.confidence + 0.2);
            }
            
            suggestions.append(sugg);
        }
    }
    
    // Try combining adjacent words into 2-6 word windows
    for (int windowSize = 2; windowSize <= 6 && windowSize <= nearbyBoxes.size(); ++windowSize) {
        for (int i = 0; i <= nearbyBoxes.size() - windowSize; ++i) {
            QString combined;
            QRectF combinedRect;
            
            for (int j = 0; j < windowSize; ++j) {
                const ProjectDatabase::TextBox& box = nearbyBoxes[i + j];
                if (!combined.isEmpty()) combined += " ";
                combined += box.text;
                
                QRectF boxRect(box.x_px, box.y_px, box.w_px, box.h_px);
                if (combinedRect.isNull()) {
                    combinedRect = boxRect;
                } else {
                    combinedRect = combinedRect.united(boxRect);
                }
            }
            
            double inches;
            if (matchesDimensionPattern(combined, inches)) {
                // Check if this is a duplicate (same inches value)
                bool isDuplicate = false;
                for (const DimensionSuggestion& existing : suggestions) {
                    if (qAbs(existing.lengthInches - inches) < 0.01) {
                        isDuplicate = true;
                        break;
                    }
                }
                
                if (!isDuplicate) {
                    DimensionSuggestion sugg;
                    sugg.sourceText = combined;
                    sugg.lengthInches = inches;
                    sugg.textBbox = combinedRect;
                    sugg.distanceToSegment = distanceToSegment(rectCenter(sugg.textBbox), segA, segB);
                    sugg.confidence = qMax(0.0, 1.0 - (sugg.distanceToSegment / marginPx));
                    
                    // Slight penalty for combined text (prefer single-box matches)
                    sugg.confidence *= 0.9;
                    
                    suggestions.append(sugg);
                }
            }
        }
    }
    
    // Sort by confidence (best first)
    std::sort(suggestions.begin(), suggestions.end(),
        [](const DimensionSuggestion& a, const DimensionSuggestion& b) {
            return a.confidence > b.confidence;
        });
    
    // Return top suggestions (limit to 5)
    if (suggestions.size() > 5) {
        suggestions.resize(5);
    }
    
    return suggestions;
}

bool DimensionSuggester::parseToInches(const QString& text, double& outInches)
{
    DimensionSuggester suggester;
    return suggester.matchesDimensionPattern(text, outInches);
}

bool DimensionSuggester::matchesDimensionPattern(const QString& text, double& outInches) const
{
    // Step 1: Normalize unicode characters and clean up
    QString normalized = normalizeText(text);
    QString cleaned = stripPrefixSymbols(normalized).toUpper();
    
    if (cleaned.isEmpty()) {
        return false;
    }
    
    QRegularExpressionMatch match;
    
    // =========================================================================
    // Pattern 1: Feet + inches + optional fraction
    // Matches: 11'-2 3/8", 10'-6", 10' 6", 10'-6, 10'6", 10' - 6", etc.
    // =========================================================================
    static QRegularExpression feetInchesFrac(
        R"((\d+)\s*'\s*-?\s*(\d+)(?:\s*[-\s]\s*(\d+)\s*/\s*(\d+))?\s*"?)",
        QRegularExpression::CaseInsensitiveOption);
    
    match = feetInchesFrac.match(cleaned);
    if (match.hasMatch()) {
        int feet = match.captured(1).toInt();
        int wholeInches = match.captured(2).toInt();
        double fracInches = 0.0;
        
        // Check for fraction part (groups 3 and 4)
        if (!match.captured(3).isEmpty() && !match.captured(4).isEmpty()) {
            int numerator = match.captured(3).toInt();
            int denominator = match.captured(4).toInt();
            if (denominator > 0) {
                fracInches = static_cast<double>(numerator) / static_cast<double>(denominator);
            }
        }
        
        outInches = feet * 12.0 + wholeInches + fracInches;
        return true;
    }
    
    // =========================================================================
    // Pattern 2: Feet only (must have foot mark)
    // Matches: 10', 10 ft, etc.
    // =========================================================================
    static QRegularExpression feetOnly(
        R"((\d+)\s*'(?!\s*\d))",
        QRegularExpression::CaseInsensitiveOption);
    
    match = feetOnly.match(cleaned);
    if (match.hasMatch()) {
        int feet = match.captured(1).toInt();
        outInches = feet * 12.0;
        return true;
    }
    
    // =========================================================================
    // Pattern 3: Mixed number inches (must have fraction AND inch mark)
    // Matches: 1-1/2", 2 3/8", etc.
    // NOTE: This must come BEFORE pure integers to avoid partial matches
    // =========================================================================
    static QRegularExpression mixedInches(
        R"((\d+)\s*[-\s]\s*(\d+)\s*/\s*(\d+)\s*")",
        QRegularExpression::CaseInsensitiveOption);
    
    match = mixedInches.match(cleaned);
    if (match.hasMatch()) {
        int wholePart = match.captured(1).toInt();
        int numerator = match.captured(2).toInt();
        int denominator = match.captured(3).toInt();
        
        if (denominator > 0) {
            outInches = wholePart + static_cast<double>(numerator) / static_cast<double>(denominator);
            return true;
        }
    }
    
    // =========================================================================
    // Pattern 4: Pure fraction inches (must have '/' AND inch mark)
    // Matches: 3/8", 7/16", etc.
    // =========================================================================
    static QRegularExpression fracInchesOnly(
        R"((\d+)\s*/\s*(\d+)\s*")",
        QRegularExpression::CaseInsensitiveOption);
    
    match = fracInchesOnly.match(cleaned);
    if (match.hasMatch()) {
        int numerator = match.captured(1).toInt();
        int denominator = match.captured(2).toInt();
        
        if (denominator > 0) {
            outInches = static_cast<double>(numerator) / static_cast<double>(denominator);
            return true;
        }
    }
    
    // =========================================================================
    // Pattern 5: Whole inches only (must have inch mark)
    // Matches: 126", 48", etc.
    // NOTE: This must come AFTER fraction patterns
    // =========================================================================
    static QRegularExpression inchesOnly(
        R"((\d+)\s*")",
        QRegularExpression::CaseInsensitiveOption);
    
    match = inchesOnly.match(cleaned);
    if (match.hasMatch()) {
        int inches = match.captured(1).toInt();
        outInches = inches;
        return true;
    }
    
    // =========================================================================
    // Pattern 6: Shorthand feet-inches (NO fraction slash allowed)
    // Matches: 10-6 (interpreted as 10'-6")
    // CRITICAL: Must NOT contain '/' to avoid confusion with fractions
    // =========================================================================
    if (!cleaned.contains('/')) {
        static QRegularExpression shorthand(
            R"(^(\d{1,2})\s*-\s*(\d{1,2})$)",
            QRegularExpression::CaseInsensitiveOption);
        
        match = shorthand.match(cleaned);
        if (match.hasMatch()) {
            int feet = match.captured(1).toInt();
            int inches = match.captured(2).toInt();
            // Only accept if inches < 12 (to avoid matching dates like 10-25)
            if (inches < 12) {
                outInches = feet * 12.0 + inches;
                return true;
            }
        }
    }
    
    // =========================================================================
    // Pattern 7: Decimal feet
    // Matches: 10.5', 10.5 ft
    // =========================================================================
    static QRegularExpression decimalFeet(
        R"((\d+\.?\d*)\s*')",
        QRegularExpression::CaseInsensitiveOption);
    
    match = decimalFeet.match(cleaned);
    if (match.hasMatch()) {
        double feet = match.captured(1).toDouble();
        outInches = feet * 12.0;
        return true;
    }
    
    return false;
}

double DimensionSuggester::distanceToSegment(QPointF p, QPointF a, QPointF b) const
{
    // Vector from A to B
    double abx = b.x() - a.x();
    double aby = b.y() - a.y();
    
    // Vector from A to P
    double apx = p.x() - a.x();
    double apy = p.y() - a.y();
    
    // Squared length of AB
    double abLen2 = abx * abx + aby * aby;
    
    if (abLen2 < 1e-10) {
        // Degenerate segment
        return std::sqrt(apx * apx + apy * apy);
    }
    
    // Parameter t: projection of AP onto AB, normalized
    double t = (apx * abx + apy * aby) / abLen2;
    t = qBound(0.0, t, 1.0);
    
    // Closest point on segment
    double closestX = a.x() + t * abx;
    double closestY = a.y() + t * aby;
    
    // Distance from P to closest point
    double dx = p.x() - closestX;
    double dy = p.y() - closestY;
    return std::sqrt(dx * dx + dy * dy);
}

QPointF DimensionSuggester::rectCenter(const QRectF& rect) const
{
    return rect.center();
}

QRectF DimensionSuggester::buildSearchRegion(QPointF segA, QPointF segB, double margin) const
{
    double minX = qMin(segA.x(), segB.x()) - margin;
    double maxX = qMax(segA.x(), segB.x()) + margin;
    double minY = qMin(segA.y(), segB.y()) - margin;
    double maxY = qMax(segA.y(), segB.y()) + margin;
    
    return QRectF(minX, minY, maxX - minX, maxY - minY);
}

// =========================================================================
// Quality Gate Implementation
// =========================================================================

DimensionQualityMetrics DimensionSuggester::computeQualityMetrics(const QString& text)
{
    DimensionQualityMetrics metrics;
    metrics.length = text.length();
    
    QChar prevChar;
    int currentRun = 1;
    int maxConsecutiveDigits = 0;
    int currentDigitRun = 0;
    
    for (int i = 0; i < text.length(); ++i) {
        QChar ch = text[i];
        
        // Count character types
        if (ch.isDigit()) {
            metrics.digitCount++;
            currentDigitRun++;
            maxConsecutiveDigits = qMax(maxConsecutiveDigits, currentDigitRun);
        } else {
            currentDigitRun = 0;
        }
        
        if (ch == '-' || ch == QChar(0x2013) || ch == QChar(0x2014)) {
            metrics.dashCount++;
        }
        
        if (ch.isLetter()) {
            metrics.hasLetters = true;
        }
        
        if (ch == '"' || ch == '\'' || ch == QChar(0x2032) || ch == QChar(0x2033) ||
            ch == QChar(0x2018) || ch == QChar(0x2019) || ch == QChar(0x201C) || ch == QChar(0x201D)) {
            metrics.hasQuotes = true;
        }
        
        // Track repeated character runs
        if (i > 0 && ch == prevChar) {
            currentRun++;
        } else {
            if (currentRun >= 3) {
                metrics.repeatedCharRuns++;
                metrics.maxRepeatedRun = qMax(metrics.maxRepeatedRun, currentRun);
            }
            currentRun = 1;
        }
        
        prevChar = ch;
    }
    
    // Check final run
    if (currentRun >= 3) {
        metrics.repeatedCharRuns++;
        metrics.maxRepeatedRun = qMax(metrics.maxRepeatedRun, currentRun);
    }
    
    metrics.consecutiveDigits = maxConsecutiveDigits;
    
    return metrics;
}

QualityGateResult DimensionSuggester::checkQualityGate(const QString& text, double parsedInches,
                                                       const DimensionQualityMetrics& metrics)
{
    QualityGateResult result;
    result.metrics = metrics;
    result.passed = true;
    
    // Rule 1: Reject if > 10 consecutive digits
    if (metrics.consecutiveDigits > 10) {
        result.passed = false;
        result.rejectionReason = QString("Too many consecutive digits (%1 > 10)")
                                    .arg(metrics.consecutiveDigits);
        return result;
    }
    
    // Rule 2: Reject if > 6 consecutive identical characters
    if (metrics.maxRepeatedRun > 6) {
        result.passed = false;
        result.rejectionReason = QString("Repeated character run too long (%1 > 6)")
                                    .arg(metrics.maxRepeatedRun);
        return result;
    }
    
    // Rule 3: Reject if length > 30 AND contains both letters and quotes
    // (likely a merged note/title block text)
    if (metrics.length > 30 && metrics.hasLetters && metrics.hasQuotes) {
        result.passed = false;
        result.rejectionReason = QString("Long text (%1 chars) with letters+quotes - likely merged text")
                                    .arg(metrics.length);
        return result;
    }
    
    // Rule 4: Reject unreasonable parsed values
    // > 2000 inches (166+ feet) is suspicious unless clearly feet-based
    if (parsedInches > 2000.0) {
        // Check if it looks like a reasonable feet dimension
        bool isFeetBased = text.contains('\'');
        double feet = parsedInches / 12.0;
        
        // Even for feet-based, > 500 feet is very suspicious
        if (!isFeetBased || feet > 500.0) {
            result.passed = false;
            result.rejectionReason = QString("Unreasonable value: %1\" (%2') - likely parsing error")
                                        .arg(QString::number(parsedInches, 'f', 1))
                                        .arg(QString::number(feet, 'f', 1));
            return result;
        }
    }
    
    // Rule 5: Reject if mostly non-dimension characters
    // A valid dimension should have at least some digits
    if (metrics.digitCount == 0) {
        result.passed = false;
        result.rejectionReason = "No digits found";
        return result;
    }
    
    // Rule 6: Reject if digit ratio is too low compared to length
    // (too much noise text)
    double digitRatio = static_cast<double>(metrics.digitCount) / metrics.length;
    if (metrics.length > 15 && digitRatio < 0.2) {
        result.passed = false;
        result.rejectionReason = QString("Low digit ratio (%1% < 20%) - likely text, not dimension")
                                    .arg(QString::number(digitRatio * 100, 'f', 1));
        return result;
    }
    
    return result;
}

bool DimensionSuggester::parseWithQuality(const QString& text, double& outInches,
                                          QString& outPatternName, QualityGateResult& outQuality)
{
    // First compute quality metrics
    DimensionQualityMetrics metrics = computeQualityMetrics(text);
    
    // Try to parse the dimension
    DimensionSuggester suggester;
    if (!suggester.matchesDimensionPattern(text, outInches)) {
        outPatternName = "none";
        outQuality.passed = false;
        outQuality.rejectionReason = "No dimension pattern matched";
        outQuality.metrics = metrics;
        return false;
    }
    
    // Determine which pattern matched (simplified - could enhance)
    QString normalized = normalizeText(text).toUpper();
    if (normalized.contains('\'') && (normalized.contains('"') || normalized.contains('-'))) {
        if (normalized.contains('/')) {
            outPatternName = "feet_inches_fraction";
        } else {
            outPatternName = "feet_inches";
        }
    } else if (normalized.contains('\'')) {
        outPatternName = "feet_only";
    } else if (normalized.contains('/')) {
        if (normalized.contains('-') || normalized.contains(' ')) {
            outPatternName = "mixed_number_inches";
        } else {
            outPatternName = "fraction_inches";
        }
    } else if (normalized.contains('"')) {
        outPatternName = "whole_inches";
    } else if (normalized.contains('-')) {
        outPatternName = "shorthand";
    } else {
        outPatternName = "unknown";
    }
    
    // Run quality gate
    outQuality = checkQualityGate(text, outInches, metrics);
    
    return outQuality.passed;
}

