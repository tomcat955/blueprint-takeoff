#ifndef PDFIUMTEXTEXTRACTOR_H
#define PDFIUMTEXTEXTRACTOR_H

#include <QString>
#include <QVector>
#include <QRectF>
#include <QChar>
#include <QImage>

/**
 * @brief A single character with its bounding box in page pixels.
 */
struct CharBox {
    QChar ch;           // Original character
    QChar normalized;   // Normalized character (primes -> ', etc.)
    QRectF bboxPx;      // Bounding box in page pixels at render DPI
    float angle = 0;    // Rotation angle in radians (0 = horizontal, π/2 = 90° CCW)
    
    CharBox() = default;
    CharBox(QChar c, QChar n, const QRectF& bbox, float ang = 0) 
        : ch(c), normalized(n), bboxPx(bbox), angle(ang) {}
};

/**
 * @brief Reason why a token was split during segmentation.
 */
enum class SplitReason {
    None,           // First token or no split
    AngleMismatch,  // Adjacent chars had angle diff > threshold
    LargeGap,       // Gap exceeded k * median_char_width
    JitterJump,     // Perpendicular offset exceeded threshold
    AreaExpansion,  // Adding char would expand bbox area too much
    LineBreak       // New line detected
};

/**
 * @brief Parameters for token segmentation.
 * 
 * Tunable thresholds that control when characters are split into separate tokens.
 */
struct TokenSegmentationParams {
    double gapMultiplier = 2.5;       // Split if gap > k * median_char_width
    double jitterMultiplier = 0.8;    // Split if perpendicular offset > k2 * median_char_height
    double angleSplitRad = 0.15;      // Split if angle diff > this (in radians, ~8.6°)
    double areaExpansionMax = 0.40;   // Split if area would increase by > 40%
    double lineThresholdPx = 10.0;    // Y-distance threshold for same-line grouping
    double gapThresholdPx = 12.0;     // Base gap threshold (fallback)
    
    static TokenSegmentationParams defaults() { return TokenSegmentationParams(); }
};

/**
 * @brief A run of text (word/phrase) with its bounding box.
 * 
 * Built by clustering adjacent characters. Preserves punctuation
 * like ', ", -, primes that are critical for dimension parsing.
 */
struct TextRun {
    QString text;           // Normalized text content
    QString rawText;        // Original text with unicode chars
    QRectF bboxPx;          // Union bounding box of all chars
    QVector<CharBox> chars; // Individual character boxes
    double baselineY = 0;   // Average baseline Y for line grouping
    float angle = 0;        // Average rotation angle in radians (from chars)
    
    // Debug/inspection fields
    int charCount = 0;            // Number of characters in token
    double medianCharWidth = 0;   // Median character width in pixels
    double medianCharHeight = 0;  // Median character height in pixels
    SplitReason splitReason = SplitReason::None;  // Why this token was started
    
    TextRun() = default;
};

/**
 * @brief Extracts embedded text from PDFs using PDFium library.
 * 
 * Unlike Qt PDF's getAllText() which loses punctuation during tokenization,
 * this extractor preserves ALL characters including:
 * - Apostrophe/foot mark: '
 * - Quote/inch mark: "  
 * - Hyphen/minus: -
 * - Prime symbols: ′ ″
 * - Curly quotes: ' ' " "
 * - En/em dashes: – —
 * 
 * This enables accurate parsing of dimensions like "11' - 2"" = 134 inches.
 */
class PdfiumTextExtractor
{
public:
    PdfiumTextExtractor();
    ~PdfiumTextExtractor();

    /**
     * @brief Check if PDFium library is available.
     * @return true if PDFium was compiled in and can be loaded
     */
    static bool isAvailable();

    /**
     * @brief Extract character boxes from a PDF page.
     * 
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @param renderDpi DPI used for rendering (for coordinate scaling)
     * @param outChars Output vector of character boxes
     * @return true if extraction succeeded
     * 
     * Coordinates are in PAGE PIXELS matching the rendered image at renderDpi.
     * Y-axis is converted from PDF (bottom-up) to image (top-down).
     */
    bool extractCharBoxes(
        const QString& pdfPath,
        int pageIndex,
        int renderDpi,
        QVector<CharBox>& outChars);

    /**
     * @brief Build text runs from character boxes with advanced segmentation.
     * 
     * Algorithm:
     * 1. Group chars into lines by baseline Y AND rotation angle
     * 2. Sort chars in each line by reading direction (X for horiz, Y for vert)
     * 3. Apply segmentation rules to split into tokens:
     *    - Angle mismatch: split if adjacent chars differ by > angleSplitRad
     *    - Large gap: split if gap > gapMultiplier * median_char_width
     *    - Jitter: split if perpendicular offset > jitterMultiplier * median_char_height
     *    - Area expansion: split if bbox area would increase > areaExpansionMax
     * 4. Preserve punctuation within runs
     * 
     * @param chars Input character boxes (from extractCharBoxes)
     * @param outRuns Output vector of text runs
     * @param params Segmentation parameters (thresholds for splitting)
     * @return true if successful
     */
    bool buildTextRuns(
        const QVector<CharBox>& chars,
        QVector<TextRun>& outRuns,
        const TokenSegmentationParams& params = TokenSegmentationParams::defaults());
    
    /**
     * @brief Legacy overload for backward compatibility.
     */
    bool buildTextRuns(
        const QVector<CharBox>& chars,
        QVector<TextRun>& outRuns,
        double lineThresholdPx,
        double gapThresholdPx);

    /**
     * @brief Extract text runs directly from PDF (combines extractCharBoxes + buildTextRuns).
     * 
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @param renderDpi DPI for coordinate scaling
     * @param outRuns Output vector of text runs
     * @return true if extraction succeeded and found text
     */
    bool extractTextRuns(
        const QString& pdfPath,
        int pageIndex,
        int renderDpi,
        QVector<TextRun>& outRuns);

    /**
     * @brief Normalize a character for dimension parsing.
     * 
     * Mappings:
     * - Prime (′) and right single quote (') -> '
     * - Double prime (″) and curly quotes (" ") -> "
     * - En dash (–) and em dash (—) -> -
     * - Digits and letters: unchanged
     * 
     * @param ch Character to normalize
     * @return Normalized character
     */
    static QChar normalizeChar(QChar ch);

    /**
     * @brief Check if character is dimension-relevant punctuation.
     * @param ch Character to check
     * @return true if it's a foot/inch/hyphen mark or variant
     */
    static bool isDimensionPunctuation(QChar ch);

    /**
     * @brief Get the last error message.
     */
    QString lastError() const { return m_lastError; }
    
    /**
     * @brief Get page rotation (0=0°, 1=90°, 2=180°, 3=270°).
     * @param pdfPath Path to PDF file
     * @param pageIndex Page index
     * @return Rotation value (0-3), or -1 on error
     */
    int getPageRotation(const QString& pdfPath, int pageIndex);
    
    /**
     * @brief Get page rotation in degrees (0, 90, 180, 270).
     * @param pdfPath Path to PDF file
     * @param pageIndex Page index
     * @return Rotation in degrees (0, 90, 180, 270), or -1 on error
     */
    int getPdfRotationDeg(const QString& pdfPath, int pageIndex);
    
    /**
     * @brief Set global segmentation parameters (for CLI tuning).
     * @param params Parameters to use for all future buildTextRuns calls
     */
    static void setGlobalSegmentationParams(const TokenSegmentationParams& params);
    
    /**
     * @brief Get current global segmentation parameters.
     */
    static TokenSegmentationParams globalSegmentationParams();
    
    /**
     * @brief Get page dimensions in pixels at given DPI.
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @param renderDpi DPI for scaling
     * @param outWidth Output: page width in pixels
     * @param outHeight Output: page height in pixels
     * @return true if successful
     */
    bool getPageSize(const QString& pdfPath, int pageIndex, int renderDpi,
                     double& outWidth, double& outHeight);
    
    /**
     * @brief Render a PDF page to a QImage.
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @param renderDpi DPI for rendering
     * @param outImage Output image
     * @return true if rendering succeeded
     */
    bool renderPageToImage(const QString& pdfPath, int pageIndex, int renderDpi,
                           QImage& outImage);
    
    /**
     * @brief Get the number of pages in a PDF.
     * @param pdfPath Path to the PDF file
     * @return Page count, or -1 on error
     */
    int getPageCount(const QString& pdfPath);
    
    /**
     * @brief Search for text in a PDF page and return bounding boxes.
     * 
     * Uses PDFium's native text search (FPDFText_FindStart/FindNext).
     * Coordinates are returned in page pixels at the specified DPI,
     * with rotation fully resolved.
     * 
     * @param pdfPath Path to the PDF file
     * @param pageIndex 0-based page index
     * @param query Search query (case insensitive)
     * @param renderDpi DPI for coordinate scaling (default 150)
     * @return Vector of bounding rectangles for each match
     */
    QVector<QRectF> findText(const QString& pdfPath, int pageIndex,
                             const QString& query, int renderDpi = 150);
    
    /**
     * @brief Close the currently open PDF document.
     * 
     * Frees PDFium resources. Should be called when done with a PDF
     * to prevent resource leaks and crashes when opening new PDFs.
     */
    void closeDocument();

private:
    QString m_lastError;
    
    // PDFium handles (opaque pointers when HAS_PDFIUM is defined)
    void* m_currentDoc = nullptr;
    QString m_currentDocPath;
    
    // Internal helpers
    bool openDocument(const QString& pdfPath);
    double getPageHeight(int pageIndex);
    double getPageWidth(int pageIndex);
};

#endif // PDFIUMTEXTEXTRACTOR_H

