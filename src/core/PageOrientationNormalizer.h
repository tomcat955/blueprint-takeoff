#ifndef PAGEORIENTATIONNORMALIZER_H
#define PAGEORIENTATIONNORMALIZER_H

#include <QString>
#include <QSizeF>
#include <QPointF>
#include <QRectF>
#include <QVector>
#include <QJsonObject>
#include <QJsonArray>

/**
 * @brief Policy for orientation detection (Qt-style: prefer metadata, heuristic as fallback).
 */
struct OrientationPolicy {
    bool preferMetadata = true;            // Default: prefer PDF /Rotate metadata
    bool allowHeuristicFallback = true;    // Default: allow heuristic override if confident
    double heuristicMinConfidence = 0.75;  // Only override metadata if heuristic confidence >= this
    bool perPdfOverrideEnabled = true;     // Manual overrides always win
    
    static OrientationPolicy metadataOnly() {
        OrientationPolicy p;
        p.preferMetadata = true;
        p.allowHeuristicFallback = false;
        return p;
    }
    
    static OrientationPolicy metadataPrefer() {
        OrientationPolicy p;
        p.preferMetadata = true;
        p.allowHeuristicFallback = true;
        p.heuristicMinConfidence = 0.75;
        return p;
    }
    
    static OrientationPolicy heuristicOnly() {
        OrientationPolicy p;
        p.preferMetadata = false;
        p.allowHeuristicFallback = true;
        p.heuristicMinConfidence = 0.0;
        return p;
    }
};

/**
 * @brief Result of orientation detection for a single page.
 */
struct PageOrientationResult {
    int pageIndex = 0;
    int metadataRotation = 0;    // PDF /Rotate metadata (0, 90, 180, 270) - Qt-style
    int heuristicRotation = 0;   // Heuristically detected rotation (0, 90, 180, 270)
    double heuristicConfidence = 0.0;  // Confidence of heuristic detection (0..1)
    int finalRotation = 0;       // Final rotation to apply (single source of truth)
    double confidence = 0.0;     // 0..1 confidence score for finalRotation
    QString method;              // "manual" | "metadata" | "heuristic_override" | "roi_aware" | etc.
    bool metadataOverridden = false;  // True if heuristic overrode metadata
    QSizeF finalPageSizePx;      // Page size in pixels after rotation at DPI
    
    // Legacy fields for backward compatibility
    int pdfiumRotation = 0;      // @deprecated Use metadataRotation instead
    int detectedRotation = 0;     // @deprecated Use heuristicRotation instead
    
    // Layout-aware detection results
    QRectF mainRoiRect;          // Main region of interest (in page pixel coords)
    double roiTextConfidence = 0.0;  // Confidence from ROI-weighted text voting
    int roiTextRotation = 0;    // Rotation from ROI text voting
    double roiImageConfidence = 0.0; // Confidence from ROI image voting
    int roiImageRotation = 0;   // Rotation from ROI image voting
    double titleBlockScore = 0.0; // Title block tie-breaker score
    int titleBlockRotation = 0;  // Rotation from title block analysis
    
    QJsonObject toJson() const {
        QJsonObject obj;
        obj["page_index"] = pageIndex;
        obj["metadata_rotation"] = metadataRotation;
        obj["heuristic_rotation"] = heuristicRotation;
        obj["heuristic_confidence"] = heuristicConfidence;
        obj["final_rotation"] = finalRotation;
        obj["confidence"] = confidence;
        obj["method"] = method;
        obj["metadata_overridden"] = metadataOverridden;
        obj["final_width_px"] = finalPageSizePx.width();
        obj["final_height_px"] = finalPageSizePx.height();
        
        // Legacy fields for backward compatibility
        obj["pdfium_rotation"] = metadataRotation;
        obj["detected_rotation"] = heuristicRotation;
        
        // ROI information
        if (!mainRoiRect.isEmpty()) {
            QJsonObject roi;
            roi["x"] = mainRoiRect.x();
            roi["y"] = mainRoiRect.y();
            roi["width"] = mainRoiRect.width();
            roi["height"] = mainRoiRect.height();
            obj["main_roi_rect"] = roi;
        }
        obj["roi_text_confidence"] = roiTextConfidence;
        obj["roi_text_rotation"] = roiTextRotation;
        obj["roi_image_confidence"] = roiImageConfidence;
        obj["roi_image_rotation"] = roiImageRotation;
        obj["titleblock_score"] = titleBlockScore;
        obj["titleblock_rotation"] = titleBlockRotation;
        
        return obj;
    }
};

/**
 * @brief Detects and normalizes page orientation for PDFs.
 * 
 * This component handles PDFs with incorrect or inconsistent rotation:
 * - Detects visual orientation using multiple methods (metadata, text-runs, image projection)
 * - Provides a unified finalRotation to apply to rendering and coordinates
 * - Supports manual overrides stored in a JSON settings file
 * 
 * COORDINATE SYSTEM CONTRACT:
 * - All outputs use normalized coordinates: origin top-left, pixels at DPI, rotation resolved
 * - finalRotation should be applied uniformly to rendering, text, and geometry
 */
class PageOrientationNormalizer
{
public:
    PageOrientationNormalizer();
    ~PageOrientationNormalizer();
    
    /**
     * @brief Detect the correct orientation for a page (Qt-style: prefer metadata).
     * 
     * Decision order:
     * 1. Manual override (if enabled) => finalRotation = override
     * 2. If preferMetadata and metadataRotation is valid:
     *      finalRotation = metadataRotation (confidence=0.8, method="metadata")
     * 3. If allowHeuristicFallback:
     *      compute heuristicRotation + confidence
     *      if metadata missing OR (heuristicConfidence >= minConfidence AND heuristicRotation != metadataRotation):
     *          finalRotation = heuristicRotation (method="heuristic_override")
     *      else keep metadataRotation
     * 
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @param dpi DPI for coordinate calculations
     * @param policy Orientation detection policy (default: metadata-prefer)
     * @return PageOrientationResult with detection results
     */
    PageOrientationResult detect(const QString& pdfPath, int pageIndex, int dpi = 150, 
                                  const OrientationPolicy& policy = OrientationPolicy::metadataPrefer());
    
    /**
     * @brief Detect orientation for all pages in a PDF.
     * @param pdfPath Path to the PDF file
     * @param dpi DPI for coordinate calculations
     * @param policy Orientation detection policy
     * @return Vector of results for each page
     */
    QVector<PageOrientationResult> detectAll(const QString& pdfPath, int dpi = 150,
                                              const OrientationPolicy& policy = OrientationPolicy::metadataPrefer());
    
    /**
     * @brief Set the global orientation policy.
     * @param policy Policy to use for all future detections
     */
    void setPolicy(const OrientationPolicy& policy);
    
    /**
     * @brief Get the current global orientation policy.
     * @return Current policy
     */
    OrientationPolicy policy() const { return m_policy; }
    
    /**
     * @brief Set a manual override for a specific page.
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @param rotation Override rotation (0, 90, 180, 270)
     */
    void setOverride(const QString& pdfPath, int pageIndex, int rotation);
    
    /**
     * @brief Clear a manual override for a specific page.
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     */
    void clearOverride(const QString& pdfPath, int pageIndex);
    
    /**
     * @brief Check if a manual override exists.
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @return true if override exists
     */
    bool hasOverride(const QString& pdfPath, int pageIndex) const;
    
    /**
     * @brief Get the override rotation if it exists.
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @return Override rotation, or -1 if no override
     */
    int getOverride(const QString& pdfPath, int pageIndex) const;
    
    /**
     * @brief Load overrides from JSON file.
     * @param filePath Path to the overrides JSON file
     * @return true if loaded successfully
     */
    bool loadOverrides(const QString& filePath);
    
    /**
     * @brief Save overrides to JSON file.
     * @param filePath Path to the overrides JSON file
     * @return true if saved successfully
     */
    bool saveOverrides(const QString& filePath);
    
    /**
     * @brief Generate orientation report as JSON.
     * @param pdfPath Path to the PDF file
     * @param dpi DPI for coordinate calculations
     * @return JSON object with full report
     */
    QJsonObject generateReport(const QString& pdfPath, int dpi = 150);
    
    // =========================================================================
    // Coordinate Transformation Helpers
    // =========================================================================
    
    /**
     * @brief Rotate a point into the final rotation space.
     * @param p Point in original coordinates
     * @param pageSize Original page size (before rotation)
     * @param rotationDeg Rotation to apply (0, 90, 180, 270)
     * @return Transformed point
     */
    static QPointF rotatePoint(const QPointF& p, const QSizeF& pageSize, int rotationDeg);
    
    /**
     * @brief Rotate a rectangle into the final rotation space.
     * @param r Rectangle in original coordinates
     * @param pageSize Original page size (before rotation)
     * @param rotationDeg Rotation to apply (0, 90, 180, 270)
     * @return Transformed rectangle
     */
    static QRectF rotateRect(const QRectF& r, const QSizeF& pageSize, int rotationDeg);
    
    /**
     * @brief Get the page size after rotation.
     * @param originalSize Original page size
     * @param rotationDeg Rotation applied (0, 90, 180, 270)
     * @return Page size after rotation (width/height swapped for 90/270)
     */
    static QSizeF getRotatedPageSize(const QSizeF& originalSize, int rotationDeg);
    
    /**
     * @brief Normalize rotation to 0, 90, 180, or 270.
     * @param degrees Any rotation value
     * @return Normalized rotation (0, 90, 180, or 270)
     */
    static int normalizeRotation(int degrees);
    
    /**
     * @brief Detect the main region of interest (ROI) in an image.
     * @param image The image to analyze
     * @param dpi DPI at which the image was rendered
     * @param workingDpi Target DPI for the returned ROI coordinates
     * @return ROI rectangle in workingDpi coordinates
     * 
     * Public for testing purposes.
     */
    QRectF detectMainROI(const QImage& image, int dpi, int workingDpi);

private:
    // Detection method implementations
    PageOrientationResult detectFromMetadata(const QString& pdfPath, int pageIndex, int dpi);
    PageOrientationResult detectFromTextRuns(const QString& pdfPath, int pageIndex, int dpi);
    PageOrientationResult detectFromProjection(const QString& pdfPath, int pageIndex, int dpi);
    PageOrientationResult combineResults(const PageOrientationResult& metadata,
                                         const PageOrientationResult& textRuns,
                                         const PageOrientationResult& projection);
    
    // Layout-aware detection method implementations (private)
    PageOrientationResult detectFromROITextRuns(const QString& pdfPath, int pageIndex, int dpi, const QRectF& roiRect);
    PageOrientationResult detectFromROIImage(const QImage& image, const QRectF& roiRect, int dpi);
    PageOrientationResult detectFromTitleBlock(const QImage& image, int dpi);
    PageOrientationResult combineROIResults(const PageOrientationResult& roiText,
                                             const PageOrientationResult& roiImage,
                                             const PageOrientationResult& titleBlock,
                                             int pdfiumRotation);
    
    // Text analysis helpers
    int computeDominantTextAngle(const QString& pdfPath, int pageIndex, int dpi, double& confidence);
    int computeROIDominantTextAngle(const QString& pdfPath, int pageIndex, int dpi, 
                                     const QRectF& roiRect, double& confidence);
    int angleToRotationCorrection(int dominantAngleDeg);
    
    // Image projection helpers
    double computeProjectionScore(const QImage& image, bool horizontal);
    double computeROIProjectionScore(const QImage& image, const QRectF& roiRect, bool horizontal);
    int findBestProjectionRotation(const QImage& image, double& confidence);
    int findBestROIProjectionRotation(const QImage& image, const QRectF& roiRect, double& confidence);
    
    // Override storage
    QJsonObject m_overrides;  // Key: "pdfPath|pageIndex", Value: rotation
    QString makeOverrideKey(const QString& pdfPath, int pageIndex) const;
    
    // Global policy
    OrientationPolicy m_policy = OrientationPolicy::metadataPrefer();
};

#endif // PAGEORIENTATIONNORMALIZER_H

