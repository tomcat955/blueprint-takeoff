#include "PageOrientationNormalizer.h"
#include "PdfiumTextExtractor.h"
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QImage>
#include <QtMath>
#include <algorithm>
#include <numeric>

// ============================================================================
// Constructor / Destructor
// ============================================================================

PageOrientationNormalizer::PageOrientationNormalizer()
{
}

PageOrientationNormalizer::~PageOrientationNormalizer()
{
}

// ============================================================================
// Main Detection API
// ============================================================================

PageOrientationResult PageOrientationNormalizer::detect(const QString& pdfPath, int pageIndex, int dpi, 
                                                          const OrientationPolicy& policy)
{
    PageOrientationResult result;
    result.pageIndex = pageIndex;
    
    PdfiumTextExtractor extractor;
    double width = 0, height = 0;
    extractor.getPageSize(pdfPath, pageIndex, dpi, width, height);
    int metadataRot = extractor.getPdfRotationDeg(pdfPath, pageIndex);
    if (metadataRot < 0) metadataRot = 0;
    result.metadataRotation = metadataRot;
    
    // Get page size for coordinate transforms
    result.finalPageSizePx = QSizeF(width, height);
    
    // Decision order:
    // 1) Manual override (if enabled)
    if (policy.perPdfOverrideEnabled && hasOverride(pdfPath, pageIndex)) {
        int overrideRotation = getOverride(pdfPath, pageIndex);
        // Override is the detected rotation (correction) to apply to metadata
        result.finalRotation = normalizeRotation(result.metadataRotation + overrideRotation);
        result.confidence = 1.0;
        result.method = "manual";
        result.heuristicRotation = overrideRotation;
        result.heuristicConfidence = 1.0;
        result.metadataOverridden = true;
        result.finalPageSizePx = getRotatedPageSize(QSizeF(width, height), result.finalRotation);
        
        // Set legacy fields for backward compatibility
        result.pdfiumRotation = result.metadataRotation;
        result.detectedRotation = overrideRotation;
        
        qDebug() << "[ORIENTATION] Page" << pageIndex << "using manual override:" << overrideRotation
                 << "metadata=" << result.metadataRotation << "final=" << result.finalRotation;
        return result;
    }
    
    // 2) If preferMetadata and metadataRotation is valid
    if (policy.preferMetadata && metadataRot >= 0) {
        result.finalRotation = normalizeRotation(metadataRot);
        result.confidence = 0.8;
        result.method = "metadata";
        result.metadataOverridden = false;
        
        // Set legacy fields
        result.pdfiumRotation = metadataRot;
        result.detectedRotation = 0;
        
        // 3) If allowHeuristicFallback, compute heuristic and potentially override
        if (policy.allowHeuristicFallback) {
            // Run heuristic detection (ROI-aware or fallback)
            PageOrientationResult heuristicResult;
            
            // Try ROI-aware detection first
            const int ROI_DPI = 96;
            QImage lowResImage;
            if (extractor.renderPageToImage(pdfPath, pageIndex, ROI_DPI, lowResImage) && !lowResImage.isNull()) {
                QRectF roiRect = detectMainROI(lowResImage, ROI_DPI, dpi);
                if (!roiRect.isEmpty() && roiRect.width() > 0 && roiRect.height() > 0) {
                PageOrientationResult roiText = detectFromROITextRuns(pdfPath, pageIndex, dpi, roiRect);
                PageOrientationResult roiImage = detectFromROIImage(lowResImage, roiRect, dpi);
                PageOrientationResult titleBlock = detectFromTitleBlock(lowResImage, dpi);
                heuristicResult = combineROIResults(roiText, roiImage, titleBlock, metadataRot);
                heuristicResult.metadataRotation = metadataRot;
                    heuristicResult.mainRoiRect = roiRect;
                }
            }
            
            // Fallback to original methods if ROI failed
            if (heuristicResult.method.isEmpty() || heuristicResult.confidence < 0.3) {
                PageOrientationResult textRuns = detectFromTextRuns(pdfPath, pageIndex, dpi);
                PageOrientationResult projection = detectFromProjection(pdfPath, pageIndex, dpi);
                PageOrientationResult metadata = detectFromMetadata(pdfPath, pageIndex, dpi);
                heuristicResult = combineResults(metadata, textRuns, projection);
            }
            
            result.heuristicRotation = heuristicResult.detectedRotation;
            result.heuristicConfidence = heuristicResult.confidence;
            
            // Override metadata if:
            // - Heuristic confidence >= minConfidence AND
            // - Heuristic rotation != metadata rotation
            // OR
            // - Heuristic detects 0° (content already correctly oriented) with any confidence
            //   This handles cases where PDF metadata is wrong but content is already correct
            bool shouldOverride = false;
            if (normalizeRotation(result.heuristicRotation) != normalizeRotation(result.metadataRotation)) {
                if (normalizeRotation(result.heuristicRotation) == 0 && result.heuristicConfidence > 0.1) {
                    // Content is already correctly oriented - always trust heuristic over wrong metadata
                    shouldOverride = true;
                    result.confidence = qMax(result.heuristicConfidence, 0.5);  // Boost confidence for 0° detection
                } else if (result.heuristicConfidence >= policy.heuristicMinConfidence) {
                    // High confidence heuristic override
                    shouldOverride = true;
                    result.confidence = result.heuristicConfidence;
                }
            }
            
            if (shouldOverride) {
                result.finalRotation = normalizeRotation(result.heuristicRotation);
                result.method = "heuristic_override";
                result.metadataOverridden = true;
                
                // Set legacy fields
                result.detectedRotation = result.heuristicRotation;
            }
            // Otherwise keep metadata (already set above)
        }
        
        result.finalPageSizePx = getRotatedPageSize(QSizeF(width, height), result.finalRotation);
        
        qDebug() << "[ORIENTATION] Page" << pageIndex 
                 << "metadata=" << result.metadataRotation
                 << "heuristic=" << result.heuristicRotation << "(conf=" << result.heuristicConfidence << ")"
                 << "final=" << result.finalRotation
                 << "method=" << result.method
                 << "overridden=" << result.metadataOverridden;
        
        return result;
    }
    
    // 4) If not preferring metadata, use heuristic only
    if (policy.allowHeuristicFallback) {
        // Use ROI-aware or fallback heuristic detection
        const int ROI_DPI = 96;
        QImage lowResImage;
        if (extractor.renderPageToImage(pdfPath, pageIndex, ROI_DPI, lowResImage) && !lowResImage.isNull()) {
            QRectF roiRect = detectMainROI(lowResImage, ROI_DPI, dpi);
            if (!roiRect.isEmpty() && roiRect.width() > 0 && roiRect.height() > 0) {
                PageOrientationResult roiText = detectFromROITextRuns(pdfPath, pageIndex, dpi, roiRect);
                PageOrientationResult roiImage = detectFromROIImage(lowResImage, roiRect, dpi);
                PageOrientationResult titleBlock = detectFromTitleBlock(lowResImage, dpi);
                result = combineROIResults(roiText, roiImage, titleBlock, metadataRot);
                result.mainRoiRect = roiRect;
                result.metadataRotation = metadataRot;
            }
        }
        
        if (result.method.isEmpty() || result.confidence < 0.3) {
            PageOrientationResult textRuns = detectFromTextRuns(pdfPath, pageIndex, dpi);
            PageOrientationResult projection = detectFromProjection(pdfPath, pageIndex, dpi);
            PageOrientationResult metadata = detectFromMetadata(pdfPath, pageIndex, dpi);
            result = combineResults(metadata, textRuns, projection);
        }
        
        result.heuristicRotation = result.detectedRotation;
        result.heuristicConfidence = result.confidence;
        result.finalRotation = normalizeRotation(result.heuristicRotation);
        result.method = "heuristic_only";
        result.metadataOverridden = true;  // Ignoring metadata
        
        // Set legacy fields
        result.pdfiumRotation = result.metadataRotation;
        result.detectedRotation = result.heuristicRotation;
        
        result.finalPageSizePx = getRotatedPageSize(QSizeF(width, height), result.finalRotation);
        
        qDebug() << "[ORIENTATION] Page" << pageIndex 
                 << "heuristic_only: rotation=" << result.finalRotation
                 << "confidence=" << result.confidence;
        
        return result;
    }
    
    // Fallback: use metadata even if not preferred
    result.finalRotation = normalizeRotation(metadataRot);
    result.confidence = 0.5;
    result.method = "metadata_fallback";
    result.finalPageSizePx = getRotatedPageSize(QSizeF(width, height), result.finalRotation);
    
    // Set legacy fields
    result.pdfiumRotation = metadataRot;
    result.detectedRotation = 0;
    
    return result;
}

QVector<PageOrientationResult> PageOrientationNormalizer::detectAll(const QString& pdfPath, int dpi,
                                                                      const OrientationPolicy& policy)
{
    QVector<PageOrientationResult> results;
    
    PdfiumTextExtractor extractor;
    int pageCount = extractor.getPageCount(pdfPath);
    if (pageCount <= 0) {
        qWarning() << "[ORIENTATION] Failed to get page count for" << pdfPath;
        return results;
    }
    
    for (int i = 0; i < pageCount; ++i) {
        results.append(detect(pdfPath, i, dpi, policy));
    }
    
    return results;
}

void PageOrientationNormalizer::setPolicy(const OrientationPolicy& policy)
{
    m_policy = policy;
    qDebug() << "[ORIENTATION] Policy updated: preferMetadata=" << policy.preferMetadata
             << "allowHeuristic=" << policy.allowHeuristicFallback
             << "minConfidence=" << policy.heuristicMinConfidence;
}

// ============================================================================
// Detection Methods
// ============================================================================

PageOrientationResult PageOrientationNormalizer::detectFromMetadata(const QString& pdfPath, int pageIndex, int dpi)
{
    PageOrientationResult result;
    result.pageIndex = pageIndex;
    result.method = "metadata";
    
    PdfiumTextExtractor extractor;
    
    // Get PDFium rotation in degrees (0, 90, 180, 270)
    int metadataRot = extractor.getPdfRotationDeg(pdfPath, pageIndex);
    if (metadataRot < 0) metadataRot = 0;
    
    result.metadataRotation = metadataRot;
    result.heuristicRotation = 0;
    result.heuristicConfidence = 0.0;
    result.finalRotation = normalizeRotation(metadataRot);
    result.confidence = 0.3;  // Low confidence - PDFs often have wrong metadata
    result.metadataOverridden = false;
    
    // Legacy fields
    result.pdfiumRotation = metadataRot;
    result.detectedRotation = 0;
    
    // Get page size
    double width = 0, height = 0;
    if (extractor.getPageSize(pdfPath, pageIndex, dpi, width, height)) {
        result.finalPageSizePx = getRotatedPageSize(QSizeF(width, height), result.finalRotation);
    }
    
    return result;
}

PageOrientationResult PageOrientationNormalizer::detectFromTextRuns(const QString& pdfPath, int pageIndex, int dpi)
{
    PageOrientationResult result;
    result.pageIndex = pageIndex;
    result.method = "text_runs";
    
    PdfiumTextExtractor extractor;
    
    // Get PDFium rotation in degrees
    int metadataRot = extractor.getPdfRotationDeg(pdfPath, pageIndex);
    if (metadataRot < 0) metadataRot = 0;
    result.metadataRotation = metadataRot;
    
    // Get page size
    double width = 0, height = 0;
    extractor.getPageSize(pdfPath, pageIndex, dpi, width, height);
    
    // Compute dominant text angle
    double confidence = 0.0;
    int dominantAngle = computeDominantTextAngle(pdfPath, pageIndex, dpi, confidence);
    
    if (confidence < 0.1) {
        // Not enough text to determine orientation
        result.heuristicRotation = 0;
        result.heuristicConfidence = 0.0;
        result.detectedRotation = 0;
        result.confidence = 0.0;
    } else {
        result.heuristicRotation = angleToRotationCorrection(dominantAngle);
        result.heuristicConfidence = confidence;
        result.detectedRotation = result.heuristicRotation;
        result.confidence = confidence;
    }
    
    result.finalRotation = normalizeRotation(result.heuristicRotation);
    result.finalPageSizePx = getRotatedPageSize(QSizeF(width, height), result.finalRotation);
    
    // Legacy fields
    result.pdfiumRotation = metadataRot;
    
    return result;
}

PageOrientationResult PageOrientationNormalizer::detectFromProjection(const QString& pdfPath, int pageIndex, int dpi)
{
    PageOrientationResult result;
    result.pageIndex = pageIndex;
    result.method = "projection";
    
    PdfiumTextExtractor extractor;
    
    // Get PDFium rotation in degrees
    int metadataRot = extractor.getPdfRotationDeg(pdfPath, pageIndex);
    if (metadataRot < 0) metadataRot = 0;
    result.metadataRotation = metadataRot;
    
    // Get page size
    double width = 0, height = 0;
    extractor.getPageSize(pdfPath, pageIndex, dpi, width, height);
    
    // Render at low resolution for analysis (96 DPI)
    QImage image;
    if (!extractor.renderPageToImage(pdfPath, pageIndex, 96, image)) {
        result.heuristicRotation = 0;
        result.heuristicConfidence = 0.0;
        result.detectedRotation = 0;
        result.confidence = 0.0;
        result.finalRotation = normalizeRotation(metadataRot);
        result.finalPageSizePx = getRotatedPageSize(QSizeF(width, height), result.finalRotation);
        
        // Legacy fields
        result.pdfiumRotation = metadataRot;
        return result;
    }
    
    // Convert to grayscale
    QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
    
    // Find best rotation using projection analysis
    double confidence = 0.0;
    int bestRotation = findBestProjectionRotation(grayImage, confidence);
    
    result.heuristicRotation = bestRotation;
    result.heuristicConfidence = confidence;
    result.detectedRotation = bestRotation;
    result.confidence = confidence;
    result.finalRotation = normalizeRotation(bestRotation);
    result.finalPageSizePx = getRotatedPageSize(QSizeF(width, height), result.finalRotation);
    
    // Legacy fields
    result.pdfiumRotation = metadataRot;
    
    return result;
}

PageOrientationResult PageOrientationNormalizer::combineResults(
    const PageOrientationResult& metadata,
    const PageOrientationResult& textRuns,
    const PageOrientationResult& projection)
{
    PageOrientationResult result;
    result.metadataRotation = metadata.metadataRotation;
    result.pageIndex = metadata.pageIndex;
    
    // Priority: text_runs > projection > metadata
    // But only if confidence is high enough
    
    const double TEXT_RUNS_THRESHOLD = 0.5;
    const double PROJECTION_THRESHOLD = 0.4;
    
    if (textRuns.confidence >= TEXT_RUNS_THRESHOLD) {
        // Text runs have high confidence - use them
        result.heuristicRotation = textRuns.heuristicRotation;
        result.heuristicConfidence = textRuns.confidence;
        result.detectedRotation = textRuns.detectedRotation;
        result.confidence = textRuns.confidence;
        result.method = "text_runs";
        
        // Boost confidence if projection agrees
        if (projection.heuristicRotation == textRuns.heuristicRotation && projection.confidence > 0.3) {
            result.confidence = qMin(1.0, result.confidence + 0.1);
            result.method = "hybrid";
        }
    } else if (projection.confidence >= PROJECTION_THRESHOLD) {
        // Use projection analysis
        result.heuristicRotation = projection.heuristicRotation;
        result.heuristicConfidence = projection.confidence;
        result.detectedRotation = projection.detectedRotation;
        result.confidence = projection.confidence;
        result.method = "projection";
    } else {
        // Fall back to metadata (no additional rotation)
        result.heuristicRotation = 0;
        result.heuristicConfidence = 0.0;
        result.detectedRotation = 0;
        result.confidence = metadata.confidence;
        result.method = "metadata";
    }
    
    result.finalRotation = normalizeRotation(result.heuristicRotation);
    result.finalPageSizePx = textRuns.finalPageSizePx;  // Use the page size from any method
    result.metadataOverridden = false;  // This is heuristic detection, not override
    
    // Legacy fields
    result.pdfiumRotation = result.metadataRotation;
    
    return result;
}

// ============================================================================
// Text Analysis Helpers
// ============================================================================

int PageOrientationNormalizer::computeDominantTextAngle(const QString& pdfPath, int pageIndex, int dpi, double& confidence)
{
    PdfiumTextExtractor extractor;
    QVector<TextRun> runs;
    
    if (!extractor.extractTextRuns(pdfPath, pageIndex, dpi, runs) || runs.isEmpty()) {
        confidence = 0.0;
        return 0;
    }
    
    // Bucket angles into 0, 90, 180, 270 degree bins
    // Each bin accumulates the total bbox area of text runs at that angle
    double buckets[4] = {0, 0, 0, 0};  // 0°, 90°, 180°, 270°
    double totalArea = 0;
    
    for (const TextRun& run : runs) {
        double area = run.bboxPx.width() * run.bboxPx.height();
        if (area <= 0) continue;
        
        // Convert angle from radians to degrees, normalize to 0-360
        double angleDeg = qRadiansToDegrees(run.angle);
        while (angleDeg < 0) angleDeg += 360;
        while (angleDeg >= 360) angleDeg -= 360;
        
        // Determine which bucket this angle falls into (within ±45° tolerance)
        int bucket = -1;
        if (angleDeg < 45 || angleDeg >= 315) {
            bucket = 0;  // ~0°
        } else if (angleDeg >= 45 && angleDeg < 135) {
            bucket = 1;  // ~90°
        } else if (angleDeg >= 135 && angleDeg < 225) {
            bucket = 2;  // ~180°
        } else {
            bucket = 3;  // ~270°
        }
        
        buckets[bucket] += area;
        totalArea += area;
    }
    
    if (totalArea <= 0) {
        confidence = 0.0;
        return 0;
    }
    
    // Find dominant bucket
    int dominantBucket = 0;
    double maxArea = buckets[0];
    for (int i = 1; i < 4; ++i) {
        if (buckets[i] > maxArea) {
            maxArea = buckets[i];
            dominantBucket = i;
        }
    }
    
    // Compute confidence as dominance ratio
    double dominance = maxArea / totalArea;
    
    // Require at least 60% dominance and multiple text runs
    if (dominance < 0.6 || runs.size() < 5) {
        confidence = dominance * 0.5;  // Reduce confidence
    } else {
        confidence = dominance;
    }
    
    // Also factor in token count
    confidence *= qMin(1.0, runs.size() / 50.0);
    
    qDebug() << "[ORIENTATION] Text analysis: buckets=" 
             << buckets[0] << buckets[1] << buckets[2] << buckets[3]
             << "dominant=" << (dominantBucket * 90) << "confidence=" << confidence;
    
    return dominantBucket * 90;  // Return angle in degrees
}

int PageOrientationNormalizer::angleToRotationCorrection(int dominantAngleDeg)
{
    // If text is at angle X, we need to rotate by (360-X) to make it horizontal (0°)
    // But we only support 0, 90, 180, 270
    
    switch (normalizeRotation(dominantAngleDeg)) {
        case 0:
            return 0;    // Text is already horizontal
        case 90:
            return 270;  // Text is at 90°, rotate 270° to bring to 0°
        case 180:
            return 180;  // Text is upside down, rotate 180°
        case 270:
            return 90;   // Text is at 270°, rotate 90° to bring to 0°
        default:
            return 0;
    }
}

// ============================================================================
// Image Projection Helpers
// ============================================================================

double PageOrientationNormalizer::computeProjectionScore(const QImage& image, bool horizontal)
{
    if (image.isNull()) return 0.0;
    
    int width = image.width();
    int height = image.height();
    
    // Compute projection profile (sum of dark pixels per row/column)
    QVector<int> profile;
    
    if (horizontal) {
        // Row projection
        profile.resize(height);
        for (int y = 0; y < height; ++y) {
            int sum = 0;
            const uchar* line = image.constScanLine(y);
            for (int x = 0; x < width; ++x) {
                // Dark pixels have low values
                sum += (255 - line[x]);
            }
            profile[y] = sum;
        }
    } else {
        // Column projection
        profile.resize(width);
        for (int x = 0; x < width; ++x) {
            int sum = 0;
            for (int y = 0; y < height; ++y) {
                const uchar* line = image.constScanLine(y);
                sum += (255 - line[x]);
            }
            profile[x] = sum;
        }
    }
    
    if (profile.isEmpty()) return 0.0;
    
    // Compute variance of profile (higher variance = more distinct text lines)
    double mean = std::accumulate(profile.begin(), profile.end(), 0.0) / profile.size();
    double variance = 0.0;
    for (int val : profile) {
        double diff = val - mean;
        variance += diff * diff;
    }
    variance /= profile.size();
    
    // Also compute "peakiness" - number of local maxima
    int peaks = 0;
    for (int i = 1; i < profile.size() - 1; ++i) {
        if (profile[i] > profile[i-1] && profile[i] > profile[i+1]) {
            peaks++;
        }
    }
    
    // Combined score
    return variance + peaks * 100;
}

int PageOrientationNormalizer::findBestProjectionRotation(const QImage& image, double& confidence)
{
    if (image.isNull()) {
        confidence = 0.0;
        return 0;
    }
    
    struct RotationScore {
        int rotation;
        double score;
    };
    
    QVector<RotationScore> scores;
    
    // Test each rotation
    for (int rot : {0, 90, 180, 270}) {
        QImage rotated;
        if (rot == 0) {
            rotated = image;
        } else {
            QTransform transform;
            transform.rotate(rot);
            rotated = image.transformed(transform);
        }
        
        // Compute horizontal and vertical projection scores
        double hScore = computeProjectionScore(rotated, true);   // Row projection
        double vScore = computeProjectionScore(rotated, false);  // Column projection
        
        // For correctly oriented text:
        // - Horizontal projection should have high variance (text lines)
        // - The ratio hScore/vScore should be higher for correct orientation
        double ratio = (vScore > 0) ? hScore / vScore : hScore;
        
        scores.append({rot, ratio});
        
        qDebug() << "[ORIENTATION] Projection rot=" << rot 
                 << "hScore=" << hScore << "vScore=" << vScore << "ratio=" << ratio;
    }
    
    // Sort by score (descending)
    std::sort(scores.begin(), scores.end(), [](const RotationScore& a, const RotationScore& b) {
        return a.score > b.score;
    });
    
    // Compute confidence based on margin between best and second-best
    if (scores.size() >= 2 && scores[1].score > 0) {
        double margin = (scores[0].score - scores[1].score) / scores[1].score;
        confidence = qBound(0.0, margin, 1.0);
    } else {
        confidence = 0.5;
    }
    
    return scores[0].rotation;
}

// ============================================================================
// Override Management
// ============================================================================

QString PageOrientationNormalizer::makeOverrideKey(const QString& pdfPath, int pageIndex) const
{
    return QString("%1|%2").arg(pdfPath).arg(pageIndex);
}

void PageOrientationNormalizer::setOverride(const QString& pdfPath, int pageIndex, int rotation)
{
    QString key = makeOverrideKey(pdfPath, pageIndex);
    m_overrides[key] = normalizeRotation(rotation);
    qDebug() << "[ORIENTATION] Set override:" << key << "=" << rotation;
}

void PageOrientationNormalizer::clearOverride(const QString& pdfPath, int pageIndex)
{
    QString key = makeOverrideKey(pdfPath, pageIndex);
    m_overrides.remove(key);
    qDebug() << "[ORIENTATION] Cleared override:" << key;
}

bool PageOrientationNormalizer::hasOverride(const QString& pdfPath, int pageIndex) const
{
    QString key = makeOverrideKey(pdfPath, pageIndex);
    return m_overrides.contains(key);
}

int PageOrientationNormalizer::getOverride(const QString& pdfPath, int pageIndex) const
{
    QString key = makeOverrideKey(pdfPath, pageIndex);
    if (m_overrides.contains(key)) {
        return m_overrides[key].toInt();
    }
    return -1;
}

bool PageOrientationNormalizer::loadOverrides(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "[ORIENTATION] Failed to open overrides file:" << filePath;
        return false;
    }
    
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    file.close();
    
    if (error.error != QJsonParseError::NoError) {
        qWarning() << "[ORIENTATION] Failed to parse overrides:" << error.errorString();
        return false;
    }
    
    m_overrides = doc.object();
    qDebug() << "[ORIENTATION] Loaded" << m_overrides.size() << "overrides from" << filePath;
    return true;
}

bool PageOrientationNormalizer::saveOverrides(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "[ORIENTATION] Failed to save overrides file:" << filePath;
        return false;
    }
    
    QJsonDocument doc(m_overrides);
    file.write(doc.toJson(QJsonDocument::Indented));
    file.close();
    
    qDebug() << "[ORIENTATION] Saved" << m_overrides.size() << "overrides to" << filePath;
    return true;
}

// ============================================================================
// Report Generation
// ============================================================================

QJsonObject PageOrientationNormalizer::generateReport(const QString& pdfPath, int dpi)
{
    QJsonObject report;
    report["pdf_path"] = pdfPath;
    report["dpi"] = dpi;
    
    QVector<PageOrientationResult> results = detectAll(pdfPath, dpi, m_policy);
    
    QJsonArray pagesArray;
    for (const PageOrientationResult& result : results) {
        pagesArray.append(result.toJson());
    }
    report["pages"] = pagesArray;
    
    return report;
}

// ============================================================================
// Coordinate Transformation Helpers (Static)
// ============================================================================

int PageOrientationNormalizer::normalizeRotation(int degrees)
{
    int normalized = degrees % 360;
    if (normalized < 0) normalized += 360;
    
    // Snap to nearest 90°
    if (normalized < 45) return 0;
    if (normalized < 135) return 90;
    if (normalized < 225) return 180;
    if (normalized < 315) return 270;
    return 0;
}

QSizeF PageOrientationNormalizer::getRotatedPageSize(const QSizeF& originalSize, int rotationDeg)
{
    int rot = normalizeRotation(rotationDeg);
    if (rot == 90 || rot == 270) {
        return QSizeF(originalSize.height(), originalSize.width());
    }
    return originalSize;
}

QPointF PageOrientationNormalizer::rotatePoint(const QPointF& p, const QSizeF& pageSize, int rotationDeg)
{
    int rot = normalizeRotation(rotationDeg);
    double w = pageSize.width();
    double h = pageSize.height();
    
    switch (rot) {
        case 0:
            return p;
        case 90:
            // (x, y) -> (h - y, x) when rotating 90° CW
            return QPointF(h - p.y(), p.x());
        case 180:
            // (x, y) -> (w - x, h - y)
            return QPointF(w - p.x(), h - p.y());
        case 270:
            // (x, y) -> (y, w - x) when rotating 270° CW (90° CCW)
            return QPointF(p.y(), w - p.x());
        default:
            return p;
    }
}

QRectF PageOrientationNormalizer::rotateRect(const QRectF& r, const QSizeF& pageSize, int rotationDeg)
{
    if (r.isEmpty()) return r;
    
    // Rotate all four corners
    QPointF topLeft = rotatePoint(r.topLeft(), pageSize, rotationDeg);
    QPointF topRight = rotatePoint(r.topRight(), pageSize, rotationDeg);
    QPointF bottomLeft = rotatePoint(r.bottomLeft(), pageSize, rotationDeg);
    QPointF bottomRight = rotatePoint(r.bottomRight(), pageSize, rotationDeg);
    
    // Find the bounding box of the rotated corners
    double minX = qMin(qMin(topLeft.x(), topRight.x()), qMin(bottomLeft.x(), bottomRight.x()));
    double maxX = qMax(qMax(topLeft.x(), topRight.x()), qMax(bottomLeft.x(), bottomRight.x()));
    double minY = qMin(qMin(topLeft.y(), topRight.y()), qMin(bottomLeft.y(), bottomRight.y()));
    double maxY = qMax(qMax(topLeft.y(), topRight.y()), qMax(bottomLeft.y(), bottomRight.y()));
    
    return QRectF(minX, minY, maxX - minX, maxY - minY);
}

// ============================================================================
// Layout-Aware ROI Detection Methods
// ============================================================================

QRectF PageOrientationNormalizer::detectMainROI(const QImage& image, int dpi, int workingDpi)
{
    if (image.isNull()) return QRectF();
    
    // Convert to grayscale if needed
    QImage gray = image;
    if (gray.format() != QImage::Format_Grayscale8) {
        gray = gray.convertToFormat(QImage::Format_Grayscale8);
    }
    
    int width = gray.width();
    int height = gray.height();
    
    // Create ink mask (dark pixels threshold)
    const int INK_THRESHOLD = 200;  // Pixels darker than this are considered ink
    QVector<QVector<bool>> inkMask(height, QVector<bool>(width, false));
    int totalInkPixels = 0;
    
    for (int y = 0; y < height; ++y) {
        const uchar* scanLine = gray.constScanLine(y);
        for (int x = 0; x < width; ++x) {
            if (scanLine[x] < INK_THRESHOLD) {
                inkMask[y][x] = true;
                totalInkPixels++;
            }
        }
    }
    
    if (totalInkPixels == 0) {
        return QRectF();  // No ink found
    }
    
    // Method 1: Find largest connected component using flood fill
    QRectF largestComponent;
    int maxComponentSize = 0;
    QVector<QVector<bool>> visited(height, QVector<bool>(width, false));
    
    // Flood fill helper
    auto floodFill = [&](int startX, int startY) -> QRectF {
        if (startX < 0 || startX >= width || startY < 0 || startY >= height) {
            return QRectF();
        }
        if (visited[startY][startX] || !inkMask[startY][startX]) {
            return QRectF();
        }
        
        int minX = startX, maxX = startX;
        int minY = startY, maxY = startY;
        int componentSize = 0;
        
        QVector<QPoint> stack;
        stack.append(QPoint(startX, startY));
        visited[startY][startX] = true;
        
        while (!stack.isEmpty()) {
            QPoint p = stack.takeLast();
            int x = p.x();
            int y = p.y();
            componentSize++;
            
            minX = qMin(minX, x);
            maxX = qMax(maxX, x);
            minY = qMin(minY, y);
            maxY = qMax(maxY, y);
            
            // Check 4-connected neighbors
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    if ((dx == 0) == (dy == 0)) continue;  // Only 4-connected
                    int nx = x + dx;
                    int ny = y + dy;
                    if (nx >= 0 && nx < width && ny >= 0 && ny < height) {
                        if (!visited[ny][nx] && inkMask[ny][nx]) {
                            visited[ny][nx] = true;
                            stack.append(QPoint(nx, ny));
                        }
                    }
                }
            }
        }
        
        if (componentSize > maxComponentSize) {
            maxComponentSize = componentSize;
            return QRectF(minX, minY, maxX - minX + 1, maxY - minY + 1);
        }
        return QRectF();
    };
    
    // Find all connected components
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (!visited[y][x] && inkMask[y][x]) {
                QRectF component = floodFill(x, y);
                if (!component.isEmpty() && component.width() * component.height() > maxComponentSize) {
                    largestComponent = component;
                    maxComponentSize = component.width() * component.height();
                }
            }
        }
    }
    
    // Method 2: If no large component found, use histogram-based dense region
    if (largestComponent.isEmpty() || maxComponentSize < totalInkPixels * 0.1) {
        // Compute horizontal and vertical histograms
        QVector<int> hHist(width, 0);
        QVector<int> vHist(height, 0);
        
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (inkMask[y][x]) {
                    hHist[x]++;
                    vHist[y]++;
                }
            }
        }
        
        // Find dense regions (where histogram values are above threshold)
        int hThreshold = *std::max_element(hHist.begin(), hHist.end()) * 0.3;
        int vThreshold = *std::max_element(vHist.begin(), vHist.end()) * 0.3;
        
        int minX = 0, maxX = width - 1;
        int minY = 0, maxY = height - 1;
        
        // Find left edge
        for (int x = 0; x < width; ++x) {
            if (hHist[x] > hThreshold) {
                minX = x;
                break;
            }
        }
        
        // Find right edge
        for (int x = width - 1; x >= 0; --x) {
            if (hHist[x] > hThreshold) {
                maxX = x;
                break;
            }
        }
        
        // Find top edge
        for (int y = 0; y < height; ++y) {
            if (vHist[y] > vThreshold) {
                minY = y;
                break;
            }
        }
        
        // Find bottom edge
        for (int y = height - 1; y >= 0; --y) {
            if (vHist[y] > vThreshold) {
                maxY = y;
                break;
            }
        }
        
        largestComponent = QRectF(minX, minY, maxX - minX + 1, maxY - minY + 1);
    }
    
    // Scale ROI from low DPI to working DPI
    double scale = static_cast<double>(workingDpi) / static_cast<double>(dpi);
    QRectF scaledROI(largestComponent.x() * scale,
                      largestComponent.y() * scale,
                      largestComponent.width() * scale,
                      largestComponent.height() * scale);
    
    qDebug() << "[ORIENTATION] Detected main ROI:" << scaledROI << "at" << dpi << "DPI, scaled to" << workingDpi;
    
    return scaledROI;
}

PageOrientationResult PageOrientationNormalizer::detectFromROITextRuns(const QString& pdfPath, int pageIndex, int dpi, const QRectF& roiRect)
{
    PageOrientationResult result;
    result.pageIndex = pageIndex;
    result.method = "roi_text";
    
    PdfiumTextExtractor extractor;
    QVector<TextRun> allRuns;
    
    if (!extractor.extractTextRuns(pdfPath, pageIndex, dpi, allRuns) || allRuns.isEmpty()) {
        result.confidence = 0.0;
        return result;
    }
    
    // Get page size for center calculation
    double pageWidth = 0, pageHeight = 0;
    extractor.getPageSize(pdfPath, pageIndex, dpi, pageWidth, pageHeight);
    QPointF pageCenter(pageWidth / 2.0, pageHeight / 2.0);
    
    // Filter text runs to those inside ROI
    QVector<TextRun> roiRuns;
    const double MIN_AREA = 100.0;  // Minimum bbox area
    const double MIN_HEIGHT = 5.0;  // Minimum bbox height
    
    for (const TextRun& run : allRuns) {
        double area = run.bboxPx.width() * run.bboxPx.height();
        if (area < MIN_AREA || run.bboxPx.height() < MIN_HEIGHT) {
            continue;  // Skip tiny runs
        }
        
        // Check if center of bbox is inside ROI
        QPointF center = run.bboxPx.center();
        if (roiRect.contains(center)) {
            roiRuns.append(run);
        }
    }
    
    if (roiRuns.isEmpty()) {
        result.confidence = 0.0;
        return result;
    }
    
    // Weight each run by area and distance from page center
    double buckets[4] = {0, 0, 0, 0};  // 0°, 90°, 180°, 270°
    double totalWeight = 0;
    const double CENTER_DECAY = 0.001;  // k in exp(-dist/k)
    
    for (const TextRun& run : roiRuns) {
        double area = run.bboxPx.width() * run.bboxPx.height();
        QPointF center = run.bboxPx.center();
        double distToCenter = QLineF(center, pageCenter).length();
        double centerWeight = qExp(-distToCenter * CENTER_DECAY);
        double weight = area * centerWeight;
        
        // Convert angle to bucket
        double angleDeg = qRadiansToDegrees(run.angle);
        while (angleDeg < 0) angleDeg += 360;
        while (angleDeg >= 360) angleDeg -= 360;
        
        int bucket = 0;
        if (angleDeg < 45 || angleDeg >= 315) {
            bucket = 0;  // ~0°
        } else if (angleDeg >= 45 && angleDeg < 135) {
            bucket = 1;  // ~90°
        } else if (angleDeg >= 135 && angleDeg < 225) {
            bucket = 2;  // ~180°
        } else {
            bucket = 3;  // ~270°
        }
        
        buckets[bucket] += weight;
        totalWeight += weight;
    }
    
    if (totalWeight <= 0) {
        result.confidence = 0.0;
        return result;
    }
    
    // Find dominant bucket
    int dominantBucket = 0;
    double maxWeight = buckets[0];
    for (int i = 1; i < 4; ++i) {
        if (buckets[i] > maxWeight) {
            maxWeight = buckets[i];
            dominantBucket = i;
        }
    }
    
    // Compute confidence
    double dominance = maxWeight / totalWeight;
    result.confidence = dominance;
    
    // Require at least 50% dominance
    if (dominance < 0.5) {
        result.confidence *= 0.7;  // Reduce confidence
    }
    
    // Convert dominant angle to rotation correction
    int dominantAngle = dominantBucket * 90;
    int correction = angleToRotationCorrection(dominantAngle);
    result.heuristicRotation = correction;
    result.heuristicConfidence = result.confidence;
    result.detectedRotation = correction;
    result.roiTextRotation = correction;
    result.roiTextConfidence = result.confidence;
    
    // Get metadata rotation
    int metadataRot = extractor.getPdfRotationDeg(pdfPath, pageIndex);
    if (metadataRot < 0) metadataRot = 0;
    result.metadataRotation = metadataRot;
    
    // Legacy fields
    result.pdfiumRotation = metadataRot;
    
    qDebug() << "[ORIENTATION] ROI text voting: buckets=" 
             << buckets[0] << buckets[1] << buckets[2] << buckets[3]
             << "dominant=" << dominantAngle << "confidence=" << result.confidence
             << "runs=" << roiRuns.size() << "/" << allRuns.size();
    
    return result;
}

PageOrientationResult PageOrientationNormalizer::detectFromROIImage(const QImage& image, const QRectF& roiRect, int dpi)
{
    PageOrientationResult result;
    result.method = "roi_image";
    
    if (image.isNull() || roiRect.isEmpty()) {
        result.confidence = 0.0;
        return result;
    }
    
    // Extract ROI from image
    QRect roiRectInt(static_cast<int>(roiRect.x()),
                     static_cast<int>(roiRect.y()),
                     static_cast<int>(roiRect.width()),
                     static_cast<int>(roiRect.height()));
    
    // Clamp to image bounds
    roiRectInt = roiRectInt.intersected(image.rect());
    if (roiRectInt.isEmpty()) {
        result.confidence = 0.0;
        return result;
    }
    
    QImage roiImage = image.copy(roiRectInt);
    
    // Use existing projection method on ROI
    double confidence = 0.0;
    int bestRotation = findBestROIProjectionRotation(roiImage, QRectF(0, 0, roiImage.width(), roiImage.height()), confidence);
    
    result.detectedRotation = bestRotation;
    result.confidence = confidence;
    result.roiImageRotation = bestRotation;
    result.roiImageConfidence = confidence;
    
    qDebug() << "[ORIENTATION] ROI image voting: rotation=" << bestRotation 
             << "confidence=" << confidence;
    
    return result;
}

PageOrientationResult PageOrientationNormalizer::detectFromTitleBlock(const QImage& image, int dpi)
{
    PageOrientationResult result;
    result.method = "titleblock";
    
    if (image.isNull()) {
        result.confidence = 0.0;
        return result;
    }
    
    int width = image.width();
    int height = image.height();
    const double BAND_THICKNESS = 0.12;  // 12% of page dimension
    
    // Score each edge band
    double scores[4] = {0, 0, 0, 0};  // top, right, bottom, left
    int rotations[4] = {0, 270, 180, 90};  // Rotation that would put this band at bottom
    
    // Top band
    int topBandHeight = static_cast<int>(height * BAND_THICKNESS);
    QRect topBand(0, 0, width, topBandHeight);
    
    // Right band
    int rightBandWidth = static_cast<int>(width * BAND_THICKNESS);
    QRect rightBand(width - rightBandWidth, 0, rightBandWidth, height);
    
    // Bottom band
    int bottomBandHeight = static_cast<int>(height * BAND_THICKNESS);
    QRect bottomBand(0, height - bottomBandHeight, width, bottomBandHeight);
    
    // Left band
    int leftBandWidth = static_cast<int>(width * BAND_THICKNESS);
    QRect leftBand(0, 0, leftBandWidth, height);
    
    // Score each band (simplified: use ink density as proxy for table-like structure)
    auto scoreBand = [&](const QRect& band) -> double {
        QImage bandImage = image.copy(band);
        if (bandImage.isNull()) return 0.0;
        
        // Convert to grayscale
        if (bandImage.format() != QImage::Format_Grayscale8) {
            bandImage = bandImage.convertToFormat(QImage::Format_Grayscale8);
        }
        
        int darkPixels = 0;
        int totalPixels = bandImage.width() * bandImage.height();
        const int INK_THRESHOLD = 200;
        
        for (int y = 0; y < bandImage.height(); ++y) {
            const uchar* scanLine = bandImage.constScanLine(y);
            for (int x = 0; x < bandImage.width(); ++x) {
                if (scanLine[x] < INK_THRESHOLD) {
                    darkPixels++;
                }
            }
        }
        
        // Score based on ink density
        double density = static_cast<double>(darkPixels) / totalPixels;
        return density;
    };
    
    scores[0] = scoreBand(topBand);      // Top -> rotation 0
    scores[1] = scoreBand(rightBand);    // Right -> rotation 270
    scores[2] = scoreBand(bottomBand);   // Bottom -> rotation 180
    scores[3] = scoreBand(leftBand);     // Left -> rotation 90
    
    // Find highest scoring band
    int bestBand = 0;
    double maxScore = scores[0];
    for (int i = 1; i < 4; ++i) {
        if (scores[i] > maxScore) {
            maxScore = scores[i];
            bestBand = i;
        }
    }
    
    // Only use if score is significantly higher than others
    double secondMax = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (i != bestBand && scores[i] > secondMax) {
            secondMax = scores[i];
        }
    }
    
    if (maxScore > secondMax * 1.2 && maxScore > 0.1) {
        result.detectedRotation = rotations[bestBand];
        result.confidence = qMin(1.0, (maxScore - secondMax) / maxScore);
        result.titleBlockRotation = result.detectedRotation;
        result.titleBlockScore = maxScore;
    } else {
        result.confidence = 0.0;
    }
    
    qDebug() << "[ORIENTATION] Title block scores: top=" << scores[0] 
             << "right=" << scores[1] << "bottom=" << scores[2] 
             << "left=" << scores[3] << "best=" << bestBand;
    
    return result;
}

PageOrientationResult PageOrientationNormalizer::combineROIResults(const PageOrientationResult& roiText,
                                                                     const PageOrientationResult& roiImage,
                                                                     const PageOrientationResult& titleBlock,
                                                                     int metadataRotation)
{
    PageOrientationResult result;
    result.metadataRotation = metadataRotation;
    result.method = "roi_aware";
    
    // Initialize scores for each rotation (0, 90, 180, 270)
    double scores[4] = {0, 0, 0, 0};
    
    // ROI text voting (weight: 0.55, or 0.70 if confidence > 0.75)
    double textWeight = (roiText.roiTextConfidence > 0.75) ? 0.70 : 0.55;
    if (roiText.roiTextConfidence > 0.3) {
        int rot = normalizeRotation(roiText.roiTextRotation);
        scores[rot / 90] += textWeight * roiText.roiTextConfidence;
    }
    
    // ROI image voting (weight: 0.35)
    if (roiImage.roiImageConfidence > 0.3) {
        int rot = normalizeRotation(roiImage.roiImageRotation);
        scores[rot / 90] += 0.35 * roiImage.roiImageConfidence;
    }
    
    // Title block tie-breaker (weight: 0.10, only if main scores are close)
    double maxScore = *std::max_element(scores, scores + 4);
    double secondMax = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (scores[i] < maxScore && scores[i] > secondMax) {
            secondMax = scores[i];
        }
    }
    
    const double EPS = 0.15;  // Hysteresis threshold
    if (maxScore - secondMax < EPS && titleBlock.titleBlockScore > 0.1) {
        int rot = normalizeRotation(titleBlock.titleBlockRotation);
        scores[rot / 90] += 0.10 * titleBlock.confidence;
    }
    
    // Find best rotation
    int bestRot = 0;
    maxScore = scores[0];
    for (int i = 1; i < 4; ++i) {
        if (scores[i] > maxScore) {
            maxScore = scores[i];
            bestRot = i;
        }
    }
    
    // Apply hysteresis: if scores are too close, keep metadata rotation
    secondMax = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (i != bestRot && scores[i] > secondMax) {
            secondMax = scores[i];
        }
    }
    
    if (maxScore - secondMax < EPS) {
        // Scores too close, use metadata rotation (no additional correction)
        result.heuristicRotation = 0;
        result.heuristicConfidence = 0.5;  // Low confidence
        result.detectedRotation = 0;
        result.confidence = 0.5;
        result.method = "roi_aware_hysteresis";
    } else {
        result.heuristicRotation = bestRot * 90;
        result.heuristicConfidence = qMin(1.0, maxScore);
        result.detectedRotation = result.heuristicRotation;
        result.confidence = result.heuristicConfidence;
    }
    
    // Copy ROI-specific fields
    result.roiTextConfidence = roiText.roiTextConfidence;
    result.roiTextRotation = roiText.roiTextRotation;
    result.roiImageConfidence = roiImage.roiImageConfidence;
    result.roiImageRotation = roiImage.roiImageRotation;
    result.titleBlockScore = titleBlock.titleBlockScore;
    result.titleBlockRotation = titleBlock.titleBlockRotation;
    
    result.finalRotation = normalizeRotation(result.heuristicRotation);
    result.metadataOverridden = false;  // This is heuristic, not override (policy decides)
    
    // Legacy fields
    result.pdfiumRotation = result.metadataRotation;
    
    qDebug() << "[ORIENTATION] ROI fusion: scores=" 
             << scores[0] << scores[1] << scores[2] << scores[3]
             << "best=" << result.heuristicRotation << "confidence=" << result.confidence;
    
    return result;
}

int PageOrientationNormalizer::computeROIDominantTextAngle(const QString& pdfPath, int pageIndex, int dpi, 
                                                             const QRectF& roiRect, double& confidence)
{
    // This is a helper that can be used by detectFromROITextRuns
    // For now, we'll use the implementation in detectFromROITextRuns directly
    confidence = 0.0;
    return 0;
}

double PageOrientationNormalizer::computeROIProjectionScore(const QImage& image, const QRectF& roiRect, bool horizontal)
{
    if (image.isNull() || roiRect.isEmpty()) return 0.0;
    
    // Extract ROI
    QRect roiRectInt(static_cast<int>(roiRect.x()),
                     static_cast<int>(roiRect.y()),
                     static_cast<int>(roiRect.width()),
                     static_cast<int>(roiRect.height()));
    roiRectInt = roiRectInt.intersected(image.rect());
    if (roiRectInt.isEmpty()) return 0.0;
    
    QImage roiImage = image.copy(roiRectInt);
    return computeProjectionScore(roiImage, horizontal);
}

int PageOrientationNormalizer::findBestROIProjectionRotation(const QImage& image, const QRectF& roiRect, double& confidence)
{
    if (image.isNull() || roiRect.isEmpty()) {
        confidence = 0.0;
        return 0;
    }
    
    // Extract ROI
    QRect roiRectInt(static_cast<int>(roiRect.x()),
                     static_cast<int>(roiRect.y()),
                     static_cast<int>(roiRect.width()),
                     static_cast<int>(roiRect.height()));
    roiRectInt = roiRectInt.intersected(image.rect());
    if (roiRectInt.isEmpty()) {
        confidence = 0.0;
        return 0;
    }
    
    QImage roiImage = image.copy(roiRectInt);
    return findBestProjectionRotation(roiImage, confidence);
}

