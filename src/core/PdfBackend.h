#ifndef PDFBACKEND_H
#define PDFBACKEND_H

#include <QString>
#include <QImage>
#include <QSizeF>
#include <QRectF>
#include <QVector>
#include <QMutex>
#include <QHash>
#include "PdfiumTextExtractor.h"
#include "PageOrientationNormalizer.h"

/**
 * @brief Single abstraction for all PDF operations.
 * 
 * This class provides a unified interface for PDF handling using PDFium
 * as the sole backend. All coordinates are in page pixels at the specified
 * DPI, with rotation fully resolved.
 * 
 * COORDINATE SYSTEM CONTRACT:
 * - Origin: top-left of rendered page
 * - Units: pixels at render DPI (default 150)
 * - Rotation: fully resolved before returning data
 * - All outputs (tokens, paths, search results) use this system
 * 
 * RULES FOR CONTRIBUTORS:
 * - NO other PDF libraries (Qt PDF, Poppler, MuPDF)
 * - NO UI logic in this class
 * - All PDF operations MUST go through this class
 */
class PdfBackend
{
public:
    /**
     * @brief Get the singleton instance.
     */
    static PdfBackend& instance();
    
    /**
     * @brief Open a PDF file.
     * @param path Path to the PDF file
     * @return true if opened successfully
     */
    bool openPdf(const QString& path);
    
    /**
     * @brief Close the current PDF.
     */
    void close();
    
    /**
     * @brief Check if a PDF is currently open.
     */
    bool isOpen() const;
    
    /**
     * @brief Get the path of the currently open PDF.
     */
    QString currentPath() const { return m_currentPath; }
    
    /**
     * @brief Get the number of pages in the PDF.
     * @return Page count, or 0 if no PDF is open
     */
    int pageCount() const;
    
    /**
     * @brief Get page dimensions in pixels at the specified DPI.
     * @param pageIndex 0-based page index
     * @param dpi Render DPI (default 150)
     * @return Page size in pixels, or empty QSizeF on error
     */
    QSizeF pageSizePx(int pageIndex, int dpi = 150) const;
    
    /**
     * @brief Get page rotation value.
     * @param pageIndex 0-based page index
     * @return Rotation (0=0°, 1=90°, 2=180°, 3=270°), or -1 on error
     */
    int pageRotation(int pageIndex) const;
    
    /**
     * @brief Get PDF metadata rotation in degrees (Qt-style).
     * @param pageIndex 0-based page index
     * @return Rotation in degrees (0, 90, 180, 270), or -1 on error
     */
    int getPdfRotationDeg(int pageIndex) const;
    
    /**
     * @brief Render a page to QImage.
     * 
     * The image is rendered with rotation fully applied, so the
     * returned image is always "upright" from the user's perspective.
     * 
     * @param pageIndex 0-based page index
     * @param dpi Render DPI (default 150)
     * @return Rendered image, or null image on error
     */
    QImage renderPage(int pageIndex, int dpi = 150);
    
    /**
     * @brief Extract text runs from a page.
     * 
     * Text runs are words/phrases with bounding boxes in page pixel
     * coordinates. Rotation is fully resolved.
     * 
     * @param pageIndex 0-based page index
     * @param dpi Render DPI for coordinate scaling (default 150)
     * @return Vector of text runs
     */
    QVector<TextRun> extractTextRuns(int pageIndex, int dpi = 150);
    
    /**
     * @brief Search for text in a page.
     * 
     * Returns bounding boxes for all matches. Coordinates are in
     * page pixels with rotation fully resolved.
     * 
     * @param pageIndex 0-based page index
     * @param query Search query (case insensitive)
     * @param dpi Render DPI for coordinate scaling (default 150)
     * @return Vector of bounding rectangles for matches
     */
    QVector<QRectF> findText(int pageIndex, const QString& query, int dpi = 150);
    
    /**
     * @brief Extract character boxes from a page.
     * 
     * Lower-level API for character-by-character access.
     * 
     * @param pageIndex 0-based page index
     * @param dpi Render DPI for coordinate scaling (default 150)
     * @return Vector of character boxes
     */
    QVector<CharBox> extractCharBoxes(int pageIndex, int dpi = 150);
    
    /**
     * @brief Extract full page text.
     * 
     * Concatenates all text runs into a single string with spaces.
     * Useful for running regex patterns over the entire page text.
     * 
     * @param pageIndex 0-based page index
     * @param dpi Render DPI for coordinate scaling (default 150)
     * @return Full page text, or empty string on error
     */
    QString extractFullText(int pageIndex, int dpi = 150);
    
    /**
     * @brief Get the last error message.
     */
    QString lastError() const { return m_lastError; }
    
    /**
     * @brief Check if PDFium is available.
     */
    static bool isAvailable();
    
    // =========================================================================
    // Orientation Normalization
    // =========================================================================
    
    /**
     * @brief Get the orientation detection result for a page.
     * 
     * The first call for a page triggers detection. Results are cached.
     * 
     * @param pageIndex 0-based page index
     * @param dpi DPI for coordinate calculations
     * @return Orientation result including finalRotation
     */
    PageOrientationResult getPageOrientation(int pageIndex, int dpi = 150);
    
    /**
     * @brief Set a manual rotation override for a page.
     * @param pageIndex 0-based page index
     * @param rotation Rotation degrees (0, 90, 180, 270)
     */
    void setOrientationOverride(int pageIndex, int rotation);
    
    /**
     * @brief Clear a manual rotation override for a page.
     * @param pageIndex 0-based page index
     */
    void clearOrientationOverride(int pageIndex);
    
    /**
     * @brief Check if a page has a manual rotation override.
     * @param pageIndex 0-based page index
     * @return true if override exists
     */
    bool hasOrientationOverride(int pageIndex) const;
    
    /**
     * @brief Get the manual rotation override for a page.
     * @param pageIndex 0-based page index
     * @return Rotation in degrees (0, 90, 180, 270), or 0 if no override
     */
    int getOrientationOverride(int pageIndex) const;
    
    /**
     * @brief Get raw page dimensions (MediaBox, before any rotation).
     * @param pageIndex 0-based page index
     * @param dpi Render DPI
     * @param outWidth Output width in pixels
     * @param outHeight Output height in pixels
     * @return true if successful
     */
    bool getRawPageSize(int pageIndex, int dpi, double& outWidth, double& outHeight) const;
    
    /**
     * @brief Get PDF metadata rotation for a page.
     * @param pageIndex 0-based page index
     * @return Rotation in degrees (0, 90, 180, 270)
     */
    int getPageMetadataRotation(int pageIndex) const;
    
    /**
     * @brief Get effective rotation for a page (manual override OR PDF metadata).
     * This returns the rotation that will actually be applied when rendering,
     * when orientation detection is disabled.
     * @param pageIndex 0-based page index
     * @return Rotation in degrees (0, 90, 180, 270)
     */
    int getEffectiveRotation(int pageIndex) const;
    
    /**
     * @brief Rotate page clockwise by 90 degrees (manual override).
     * @param pageIndex 0-based page index
     */
    void rotatePageClockwise(int pageIndex);
    
    /**
     * @brief Rotate page counter-clockwise by 90 degrees (manual override).
     * @param pageIndex 0-based page index
     */
    void rotatePageCounterClockwise(int pageIndex);
    
    /**
     * @brief Load orientation overrides from JSON file.
     * @param filePath Path to overrides file
     */
    void loadOrientationOverrides(const QString& filePath);
    
    /**
     * @brief Save orientation overrides to JSON file.
     * @param filePath Path to overrides file
     */
    void saveOrientationOverrides(const QString& filePath);
    
    /**
     * @brief Generate orientation report as JSON.
     * @param dpi DPI for coordinate calculations
     * @return JSON object with full report
     */
    QJsonObject generateOrientationReport(int dpi = 150);
    
    /**
     * @brief Clear cached orientation results (e.g., when switching PDFs).
     */
    void clearOrientationCache();
    
    /**
     * @brief Enable/disable automatic orientation detection.
     * 
     * When disabled, only PDFium metadata rotation is used.
     * Default: enabled.
     */
    void setOrientationDetectionEnabled(bool enabled) { m_orientationEnabled = enabled; }
    bool isOrientationDetectionEnabled() const { return m_orientationEnabled; }

private:
    PdfBackend();
    ~PdfBackend();
    
    // Non-copyable
    PdfBackend(const PdfBackend&) = delete;
    PdfBackend& operator=(const PdfBackend&) = delete;
    
    // Thread-safe access to singleton state
    // Using recursive mutex to allow nested calls (e.g., openPdf checks isOpen)
    mutable QRecursiveMutex m_mutex;
    
    PdfiumTextExtractor m_extractor;
    QString m_currentPath;
    int m_pageCount = 0;
    mutable QString m_lastError;
    
    // Orientation normalization
    PageOrientationNormalizer m_orientationNormalizer;
    QHash<int, PageOrientationResult> m_orientationCache;  // pageIndex -> result
    bool m_orientationEnabled = true;  // Default: enabled - auto-rotate on PDF load
    
    // Internal helper: apply orientation transform to coordinates
    QRectF transformToFinalOrientation(const QRectF& rect, int pageIndex, int dpi) const;
    QPointF transformToFinalOrientation(const QPointF& point, int pageIndex, int dpi) const;
};

#endif // PDFBACKEND_H

