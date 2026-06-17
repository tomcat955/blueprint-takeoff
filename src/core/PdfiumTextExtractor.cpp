#include "PdfiumTextExtractor.h"
#include <QDebug>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QReadWriteLock>
#include <algorithm>
#include <numeric>
#include <mutex>  // For std::call_once
#define _USE_MATH_DEFINES
#include <cmath>

#ifdef HAS_PDFIUM
#include <fpdfview.h>
#include <fpdf_text.h>
#include <fpdf_edit.h>

// Thread-safe PDFium library initialization
static std::once_flag s_pdfiumInitFlag;

// =============================================================================
// GLOBAL PDFIUM OPERATIONS MUTEX  
// =============================================================================
// PDFium has thread-safety issues when multiple instances access the library
// concurrently. We serialize all FPDF operations to prevent crashes.
// Using QRecursiveMutex to allow nested calls within the same thread.
static QRecursiveMutex s_pdfiumMutex;

static void initPdfiumOnce() {
    std::call_once(s_pdfiumInitFlag, []() {
        FPDF_InitLibrary();
        qDebug() << "[PDFIUM] Library initialized (thread-safe)";
    });
}
#endif

// =========================================================================
// Global segmentation parameters (for CLI tuning) - Thread-safe access
// =========================================================================
static TokenSegmentationParams s_globalSegParams = TokenSegmentationParams::defaults();
static QReadWriteLock s_globalSegParamsLock;

void PdfiumTextExtractor::setGlobalSegmentationParams(const TokenSegmentationParams& params) {
    QWriteLocker locker(&s_globalSegParamsLock);
    s_globalSegParams = params;
    qDebug() << "[PDFIUM] Segmentation params set:"
             << "gapMult=" << params.gapMultiplier
             << "jitterMult=" << params.jitterMultiplier
             << "angleSplit=" << (params.angleSplitRad * 180.0 / M_PI) << "deg"
             << "areaMax=" << (params.areaExpansionMax * 100) << "%";
}

TokenSegmentationParams PdfiumTextExtractor::globalSegmentationParams() {
    QReadLocker locker(&s_globalSegParamsLock);
    return s_globalSegParams;
}

PdfiumTextExtractor::PdfiumTextExtractor()
{
#ifdef HAS_PDFIUM
    initPdfiumOnce();
#endif
}

PdfiumTextExtractor::~PdfiumTextExtractor()
{
    closeDocument();
}

bool PdfiumTextExtractor::isAvailable()
{
#ifdef HAS_PDFIUM
    return true;
#else
    return false;
#endif
}

void PdfiumTextExtractor::closeDocument()
{
#ifdef HAS_PDFIUM
    QMutexLocker lock(&s_pdfiumMutex);
    if (m_currentDoc) {
        FPDF_CloseDocument(static_cast<FPDF_DOCUMENT>(m_currentDoc));
        m_currentDoc = nullptr;
        m_currentDocPath.clear();
    }
#endif
}

bool PdfiumTextExtractor::openDocument(const QString& pdfPath)
{
#ifdef HAS_PDFIUM
    // Return cached document if same path
    if (m_currentDoc && m_currentDocPath == pdfPath) {
        return true;
    }
    
    QMutexLocker lock(&s_pdfiumMutex);
    
    // Check again after acquiring lock (another thread might have opened it)
    if (m_currentDoc && m_currentDocPath == pdfPath) {
        return true;
    }
    
    // Close existing document
    if (m_currentDoc) {
        FPDF_CloseDocument(static_cast<FPDF_DOCUMENT>(m_currentDoc));
        m_currentDoc = nullptr;
        m_currentDocPath.clear();
    }
    
    // Open the document
    QByteArray pathUtf8 = pdfPath.toUtf8();
    FPDF_DOCUMENT doc = FPDF_LoadDocument(pathUtf8.constData(), nullptr);
    
    if (!doc) {
        unsigned long error = FPDF_GetLastError();
        m_lastError = QString("Failed to open PDF: error code %1").arg(error);
        qWarning() << "[PDFIUM]" << m_lastError;
        return false;
    }
    
    m_currentDoc = doc;
    m_currentDocPath = pdfPath;
    return true;
#else
    Q_UNUSED(pdfPath)
    m_lastError = "PDFium not available";
    return false;
#endif
}

double PdfiumTextExtractor::getPageHeight(int pageIndex)
{
#ifdef HAS_PDFIUM
    QMutexLocker lock(&s_pdfiumMutex);
    if (!m_currentDoc) return 0.0;
    
    FPDF_PAGE page = FPDF_LoadPage(static_cast<FPDF_DOCUMENT>(m_currentDoc), pageIndex);
    if (!page) return 0.0;
    
    double height = FPDF_GetPageHeight(page);
    FPDF_ClosePage(page);
    return height;
#else
    Q_UNUSED(pageIndex)
    return 0.0;
#endif
}

double PdfiumTextExtractor::getPageWidth(int pageIndex)
{
#ifdef HAS_PDFIUM
    QMutexLocker lock(&s_pdfiumMutex);
    if (!m_currentDoc) return 0.0;
    
    FPDF_PAGE page = FPDF_LoadPage(static_cast<FPDF_DOCUMENT>(m_currentDoc), pageIndex);
    if (!page) return 0.0;
    
    double width = FPDF_GetPageWidth(page);
    FPDF_ClosePage(page);
    return width;
#else
    Q_UNUSED(pageIndex)
    return 0.0;
#endif
}

bool PdfiumTextExtractor::getPageSize(const QString& pdfPath, int pageIndex, int renderDpi,
                                       double& outWidth, double& outHeight)
{
#ifdef HAS_PDFIUM
    QMutexLocker lock(&s_pdfiumMutex);
    if (!openDocument(pdfPath)) {
        return false;
    }
    
    FPDF_PAGE page = FPDF_LoadPage(static_cast<FPDF_DOCUMENT>(m_currentDoc), pageIndex);
    if (!page) {
        m_lastError = QString("Failed to load page %1").arg(pageIndex);
        return false;
    }
    
    double widthPts = FPDF_GetPageWidth(page);
    double heightPts = FPDF_GetPageHeight(page);
    int rotation = FPDFPage_GetRotation(page);
    
    FPDF_ClosePage(page);
    
    // Scale from points to pixels
    double scale = static_cast<double>(renderDpi) / 72.0;
    
    // Handle page rotation (swaps dimensions)
    if (rotation == 1 || rotation == 3) {
        outWidth = heightPts * scale;
        outHeight = widthPts * scale;
    } else {
        outWidth = widthPts * scale;
        outHeight = heightPts * scale;
    }
    
    return true;
#else
    Q_UNUSED(pdfPath)
    Q_UNUSED(pageIndex)
    Q_UNUSED(renderDpi)
    Q_UNUSED(outWidth)
    Q_UNUSED(outHeight)
    m_lastError = "PDFium not available";
    return false;
#endif
}

int PdfiumTextExtractor::getPageRotation(const QString& pdfPath, int pageIndex)
{
#ifdef HAS_PDFIUM
    static QMutex s_fileOpenMutex;
    QMutexLocker lock(&s_fileOpenMutex);
    if (!openDocument(pdfPath)) {
        return -1;
    }
    
    FPDF_PAGE page = FPDF_LoadPage(static_cast<FPDF_DOCUMENT>(m_currentDoc), pageIndex);
    if (!page) {
        m_lastError = QString("Failed to load page %1").arg(pageIndex);
        return -1;
    }
    
    int rotation = FPDFPage_GetRotation(page);
    FPDF_ClosePage(page);
    return rotation;
#else
    Q_UNUSED(pdfPath)
    Q_UNUSED(pageIndex)
    return -1;
#endif
}

int PdfiumTextExtractor::getPdfRotationDeg(const QString& pdfPath, int pageIndex)
{
    int rot = getPageRotation(pdfPath, pageIndex);
    if (rot < 0) return -1;
    return rot * 90;  // Convert 0-3 to degrees (0, 90, 180, 270)
}

bool PdfiumTextExtractor::renderPageToImage(const QString& pdfPath, int pageIndex, int renderDpi,
                                            QImage& outImage)
{
#ifdef HAS_PDFIUM
    QMutexLocker lock(&s_pdfiumMutex);
    if (!openDocument(pdfPath)) {
        return false;
    }
    
    FPDF_PAGE page = FPDF_LoadPage(static_cast<FPDF_DOCUMENT>(m_currentDoc), pageIndex);
    if (!page) {
        m_lastError = QString("Failed to load page %1").arg(pageIndex);
        return false;
    }
    
    // Get page dimensions in points (MediaBox)
    double widthPts = FPDF_GetPageWidth(page);
    double heightPts = FPDF_GetPageHeight(page);
    int rotation = FPDFPage_GetRotation(page);  // Get PDF metadata rotation for logging
    
    // Scale from points to pixels
    double scale = static_cast<double>(renderDpi) / 72.0;
    
    // Render the raw MediaBox content without rotation
    // The content in this PDF is already in correct visual orientation
    int widthPx = static_cast<int>(widthPts * scale);
    int heightPx = static_cast<int>(heightPts * scale);
    
    qDebug() << "[PDFIUM RENDER] Page" << pageIndex 
             << "pdfRotate=" << rotation << "(ignored - rendering raw MediaBox)"
             << "mediaBox=" << widthPts << "x" << heightPts
             << "bitmap=" << widthPx << "x" << heightPx;
    
    // Create bitmap with white background
    FPDF_BITMAP bitmap = FPDFBitmap_Create(widthPx, heightPx, 0);
    if (!bitmap) {
        m_lastError = "Failed to create bitmap";
        FPDF_ClosePage(page);
        return false;
    }
    
    // Fill with white
    FPDFBitmap_FillRect(bitmap, 0, 0, widthPx, heightPx, 0xFFFFFFFF);
    
    // Render page to bitmap WITHOUT rotation - raw MediaBox content
    FPDF_RenderPageBitmap(bitmap, page, 0, 0, widthPx, heightPx, 0, 0);
    
    // Convert PDFium bitmap (BGRA) to QImage
    int stride = FPDFBitmap_GetStride(bitmap);
    void* buffer = FPDFBitmap_GetBuffer(bitmap);
    
    // Create QImage from the buffer (make a copy since we'll destroy the bitmap)
    QImage img(static_cast<uchar*>(buffer), widthPx, heightPx, stride, QImage::Format_ARGB32);
    outImage = img.copy();  // Deep copy before destroying bitmap
    
    // Cleanup
    FPDFBitmap_Destroy(bitmap);
    FPDF_ClosePage(page);
    
    return true;
#else
    Q_UNUSED(pdfPath)
    Q_UNUSED(pageIndex)
    Q_UNUSED(renderDpi)
    Q_UNUSED(outImage)
    m_lastError = "PDFium not available";
    return false;
#endif
}

QChar PdfiumTextExtractor::normalizeChar(QChar ch)
{
    ushort code = ch.unicode();
    
    // Prime and apostrophe variants -> '
    // U+2032 PRIME (′)
    // U+2019 RIGHT SINGLE QUOTATION MARK (')
    // U+02BC MODIFIER LETTER APOSTROPHE (ʼ)
    // U+0027 APOSTROPHE (')
    if (code == 0x2032 || code == 0x2019 || code == 0x02BC) {
        return QChar('\'');
    }
    
    // Double prime and quote variants -> "
    // U+2033 DOUBLE PRIME (″)
    // U+201C LEFT DOUBLE QUOTATION MARK (")
    // U+201D RIGHT DOUBLE QUOTATION MARK (")
    // U+0022 QUOTATION MARK (")
    if (code == 0x2033 || code == 0x201C || code == 0x201D) {
        return QChar('"');
    }
    
    // Dash variants -> -
    // U+2013 EN DASH (–)
    // U+2014 EM DASH (—)
    // U+2212 MINUS SIGN (−)
    // U+002D HYPHEN-MINUS (-)
    if (code == 0x2013 || code == 0x2014 || code == 0x2212) {
        return QChar('-');
    }
    
    // Keep everything else as-is
    return ch;
}

bool PdfiumTextExtractor::isDimensionPunctuation(QChar ch)
{
    ushort code = ch.unicode();
    
    // Foot/inch marks and variants
    if (code == '\'' || code == '"' || 
        code == 0x2032 || code == 0x2033 ||  // Prime, double prime
        code == 0x2019 || code == 0x201C || code == 0x201D ||  // Curly quotes
        code == 0x02BC) {  // Modifier apostrophe
        return true;
    }
    
    // Dashes and hyphens
    if (code == '-' || code == 0x2013 || code == 0x2014 || code == 0x2212) {
        return true;
    }
    
    return false;
}

bool PdfiumTextExtractor::extractCharBoxes(
    const QString& pdfPath,
    int pageIndex,
    int renderDpi,
    QVector<CharBox>& outChars)
{
    outChars.clear();
    
#ifdef HAS_PDFIUM
    QMutexLocker lock(&s_pdfiumMutex);
    if (!openDocument(pdfPath)) {
        return false;
    }
    
    FPDF_DOCUMENT doc = static_cast<FPDF_DOCUMENT>(m_currentDoc);
    
    // Load the page
    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) {
        m_lastError = QString("Failed to load page %1").arg(pageIndex);
        return false;
    }
    
    // Load text page for text extraction
    FPDF_TEXTPAGE textPage = FPDFText_LoadPage(page);
    if (!textPage) {
        m_lastError = QString("Failed to load text page %1").arg(pageIndex);
        FPDF_ClosePage(page);
        return false;
    }
    
    // Get page dimensions for coordinate conversion
    double pageWidthPts = FPDF_GetPageWidth(page);
    double pageHeightPts = FPDF_GetPageHeight(page);
    int pdfRotation = FPDFPage_GetRotation(page);  // 0=0°, 1=90°, 2=180°, 3=270° (for logging only)
    
    // IMPORTANT: We render with rotation=0 (raw MediaBox), so text coordinates
    // should also be in raw MediaBox space. Don't apply rotation transformation here.
    // Any rotation is applied later by PdfBackend after both image and coordinates are extracted.
    int rotation = 0;  // Always use 0 - we render without rotation
    Q_UNUSED(pdfRotation);  // Just for logging/debugging
    
    // Scale factor: PDF points to pixels at renderDpi
    double scale = static_cast<double>(renderDpi) / 72.0;
    
    // Since we render without rotation, dimensions are raw MediaBox dimensions
    double renderWidthPts = pageWidthPts;
    double renderHeightPts = pageHeightPts;
    
    double renderWidthPx = renderWidthPts * scale;
    double renderHeightPx = renderHeightPts * scale;
    
    // Get character count
    int charCount = FPDFText_CountChars(textPage);
    qDebug() << "[PDFIUM] Page" << pageIndex << "has" << charCount << "characters";
    
    outChars.reserve(charCount);
    
    for (int i = 0; i < charCount; ++i) {
        // Get the unicode character
        unsigned int unicode = FPDFText_GetUnicode(textPage, i);
        
        // Skip control characters and null
        if (unicode < 32 && unicode != 9 && unicode != 10 && unicode != 13) {
            continue;
        }
        
        // Skip newline/carriage return for box extraction (they have no visual box)
        if (unicode == 10 || unicode == 13) {
            continue;
        }
        
        QChar ch(unicode);
        
        // Get character bounding box in PDF coordinates
        // FPDFText_GetCharBox returns: left, right, bottom, top (in that order!)
        double left, right, bottom, top;
        if (!FPDFText_GetCharBox(textPage, i, &left, &right, &bottom, &top)) {
            // Some chars don't have boxes (spaces, etc.)
            continue;
        }
        
        // Validate box - skip degenerate boxes
        if (right <= left || top <= bottom) {
            continue;
        }
        
        // Get per-character rotation angle (radians, 0 = horizontal)
        // This is used for GROUPING characters (vertical vs horizontal text)
        // but NOT for coordinate transformation (bounding box is already in page space)
        float charAngle = FPDFText_GetCharAngle(textPage, i);
        if (charAngle < 0) charAngle = 0;  // Invalid = assume 0
        
        // Transform PDF coordinates to rendered image coordinates
        //
        // PDF coordinates: origin at bottom-left of MediaBox, Y increases upward
        // Image coordinates: origin at top-left, Y increases downward
        //
        // FPDFText_GetCharBox returns coordinates in the page's MediaBox coordinate
        // system, BEFORE any rotation is applied. PDFium renders with rotation
        // applied, so we must transform accordingly.
        //
        // Rendered image dimensions after rotation:
        //   rotation 0°/180°: rendered = (pageWidth, pageHeight) in pixels
        //   rotation 90°/270°: rendered = (pageHeight, pageWidth) in pixels [swapped]
        //
        // Coordinate transformation derivation for each rotation:
        //
        // Case 0 (0°): No rotation
        //   display_x = pdf_x, display_y = pdf_y
        //   image: x = pdf_x, y = pageHeight - pdf_y (flip Y)
        //   bbox: image_left = left, image_top = pageHeight - top
        //
        // Case 1 (90° CW): Page rotated 90° clockwise
        //   display_x = pdf_y, display_y = pageWidth - pdf_x
        //   After rotation: displayed size is (pageHeight, pageWidth)
        //   image: x = pdf_y, y = pageWidth - (pageWidth - pdf_x) = pdf_x
        //   bbox: image_left = bottom, image_top = left
        //
        // Case 2 (180°): Page rotated 180°
        //   display_x = pageWidth - pdf_x, display_y = pageHeight - pdf_y
        //   image: x = pageWidth - pdf_x, y = pageHeight - (pageHeight - pdf_y) = pdf_y
        //   Wait, that's wrong. Let me redo:
        //   After 180° rotation, point (x,y) appears at (pageWidth-x, pageHeight-y) in display
        //   For image coords: x = pageWidth - pdf_x, y = pageHeight - display_y
        //     = pageHeight - (pageHeight - pdf_y) = pdf_y... that's still wrong.
        //   Actually: image_y = rendered_height - display_top 
        //     = pageHeight - (pageHeight - pdf_bottom) = pdf_bottom... 
        //   No, the bbox top-left is at (pageWidth - right, bottom) in image coords.
        //   Let's verify: after 180°, the bbox's new corners are:
        //     (left, bottom) → (W-left, H-bottom)
        //     (right, top) → (W-right, H-top)
        //   In display coords: new_left = W-right, new_bottom = H-top, new_top = H-bottom
        //   In image coords: image_top = H - new_top = H - (H-bottom) = bottom
        //   So image_top_y = bottom... but wait, that puts high-y PDF chars at low-y image.
        //   After 180° rotation, chars that were at the top of the PDF appear at the
        //   bottom of the rendered image, which means high pdf_y → high image_y.
        //   So image_y for bbox top = bottom (the new visual top after rotation)
        //   Actually I think the formula y = bottom is WRONG. Let me reconsider:
        //   For 180° rotation of a box originally at (100, 100, 150, 200):
        //     - Original top-left (in PDF coords): (100, 200)
        //     - After 180° rotation: (W-100, H-200)
        //     - In image coords: x = W-100, y = H - (H-200) = 200... 
        //   Hmm, let me just trust the math: after 180° rotation:
        //     new_top_left = (W - right, H - top) in rotated display (bottom-left origin)
        //     in image (top-left origin): x = W - right, y = H - new_top = H - (H - bottom) = bottom
        //   So the current formula y_px = bottom is actually correct for case 2... BUT
        //   that contradicts what we observed. Let me check case 1 instead since that's
        //   what MILLER PDF uses.
        //
        // Case 3 (270° CW = 90° CCW): 
        //   display_x = pageHeight - pdf_y, display_y = pdf_x
        //   image: x = pageHeight - pdf_y, y = pageWidth - pdf_x... 
        //   bbox: image_left = pageHeight - top, image_top = pageWidth - right
        //
        // VERIFIED CASE 1 DERIVATION:
        //   For 90° CW rotation of MediaBox (0,0,W,H) where W > H (landscape → portrait):
        //   - rendered dimensions: (H, W) in pts → (H*scale, W*scale) in px
        //   - A point at (pdf_x, pdf_y) appears at display coords (pdf_y, W - pdf_x)
        //   - In image coords (Y flipped from bottom to top):
        //       image_x = pdf_y
        //       image_y = W - (W - pdf_x) = pdf_x  [rendered height = W, display_top = W - pdf_x]
        //   - For a bbox (left, bottom, right, top):
        //       image_left = bottom, image_right = top
        //       image_top = left, image_bottom = right
        //       So: x_px = bottom, y_px = left, w = top-bottom, h = right-left
        
        double x_px, y_px, w_px, h_px;
        
        // COORDINATE TRANSFORMATION NOTES:
        // ================================
        // After extensive debugging with the MILLER PDF (rotation=1), we discovered:
        //
        // FPDFText_GetCharBox returns coordinates in the UNROTATED MediaBox system.
        // For a 90° CW rotated page (rotation=1):
        //   - MediaBox is landscape (e.g., 2592 x 1728 pts)
        //   - Rendered image is portrait (1728 x 2592 pts → 3600 x 5400 px)
        //   - Character "left/right" (X in MediaBox) maps to visual Y
        //   - Character "bottom/top" (Y in MediaBox) maps to visual X
        //
        // Verified formula for case 1:
        //   x_px = bottom * scale  (Y in MediaBox → X in image)
        //   y_px = left * scale    (X in MediaBox → Y in image, no flip needed)
        //
        // NOTE: Some PDF content may extend beyond the MediaBox boundaries.
        // This is valid (bleed, cropped content) and will produce coords > page size.
        
        // Coordinate transformation to match FPDF_RenderPageBitmap with rotationFlags
        // IMPORTANT: Use the SAME transformation as findText() for consistency
        // When rotationFlags is passed to FPDF_RenderPageBitmap, PDFium rotates the content.
        // We need to transform PDF coordinates to match the rotated rendered image.
        switch (rotation) {
            case 1:  // 90° CW page rotation
                // Match findText() transformation for consistency
                // After 90° CW: PDF (left,top,right,bottom) → image coordinates
                x_px = (pageHeightPts - top) * scale;
                y_px = left * scale;
                w_px = (top - bottom) * scale;
                h_px = (right - left) * scale;
                break;
                
            case 2:  // 180° page rotation
                // Match findText() transformation
                x_px = (pageWidthPts - right) * scale;
                y_px = bottom * scale;
                w_px = (right - left) * scale;
                h_px = (top - bottom) * scale;
                break;
                
            case 3:  // 270° CW (= 90° CCW) page rotation
                // Match findText() transformation
                x_px = bottom * scale;
                y_px = (pageWidthPts - right) * scale;
                w_px = (top - bottom) * scale;
                h_px = (right - left) * scale;
                break;
                
            default:  // 0° - no page rotation
                // Standard transformation: just flip Y
                x_px = left * scale;
                y_px = (pageHeightPts - top) * scale;
                w_px = (right - left) * scale;
                h_px = (top - bottom) * scale;
                break;
        }
        
        QRectF bboxPx(x_px, y_px, w_px, h_px);
        
        // Skip invalid boxes
        if (bboxPx.width() < 0.5 || bboxPx.height() < 0.5) {
            continue;
        }
        
        // Normalize the character
        QChar normalized = normalizeChar(ch);
        
        outChars.append(CharBox(ch, normalized, bboxPx, charAngle));
    }
    
    FPDFText_ClosePage(textPage);
    FPDF_ClosePage(page);
    
    qDebug() << "[PDFIUM] Extracted" << outChars.size() << "character boxes from page" << pageIndex;
    
    // Log some punctuation stats for debugging
    int primeCount = 0, quoteCount = 0, dashCount = 0;
    for (const CharBox& cb : outChars) {
        if (cb.normalized == '\'') primeCount++;
        else if (cb.normalized == '"') quoteCount++;
        else if (cb.normalized == '-') dashCount++;
    }
    if (primeCount > 0 || quoteCount > 0 || dashCount > 0) {
        qDebug() << "[PDFIUM] Punctuation found: primes=" << primeCount 
                 << "quotes=" << quoteCount << "dashes=" << dashCount;
    }
    
    return !outChars.isEmpty();
    
#else
    Q_UNUSED(pdfPath)
    Q_UNUSED(pageIndex)
    Q_UNUSED(renderDpi)
    m_lastError = "PDFium not available";
    return false;
#endif
}

// =========================================================================
// Helper functions for segmentation
// =========================================================================

namespace {

/**
 * @brief Calculate median of a vector of doubles.
 */
double calculateMedian(QVector<double>& values) {
    if (values.isEmpty()) return 0.0;
    std::sort(values.begin(), values.end());
    int n = values.size();
    if (n % 2 == 0) {
        return (values[n/2 - 1] + values[n/2]) / 2.0;
    }
    return values[n/2];
}

/**
 * @brief Get angle bucket for grouping (0=horiz, 1=vert90, 2=180, 3=vert270).
 */
int getAngleBucket(float angle) {
    // Normalize angle to [0, 2π)
    while (angle < 0) angle += 2 * M_PI;
    while (angle >= 2 * M_PI) angle -= 2 * M_PI;
    
    // Bucket by quadrant (with ±22.5° tolerance)
    if (angle < M_PI/4 || angle >= 7*M_PI/4) return 0;       // ~0° (horizontal)
    if (angle >= M_PI/4 && angle < 3*M_PI/4) return 1;       // ~90° (vertical up)
    if (angle >= 3*M_PI/4 && angle < 5*M_PI/4) return 2;     // ~180° (inverted)
    return 3;                                                 // ~270° (vertical down)
}

/**
 * @brief Calculate perpendicular offset from a character to a baseline.
 * 
 * For horizontal text, this is the Y offset.
 * For vertical text, this is the X offset.
 */
double perpendicularOffset(const CharBox& cb, double baselineY, bool isVertical) {
    if (isVertical) {
        // For vertical text, perpendicular is X direction
        return std::abs(cb.bboxPx.center().x() - baselineY);  // baselineY is actually X here
    }
    return std::abs(cb.bboxPx.center().y() - baselineY);
}

/**
 * @brief Check if angle difference exceeds threshold.
 */
bool isAngleMismatch(float angle1, float angle2, float threshold) {
    float diff = std::abs(angle1 - angle2);
    // Handle wrap-around at 2π
    if (diff > M_PI) diff = 2 * M_PI - diff;
    return diff > threshold;
}

} // anonymous namespace

bool PdfiumTextExtractor::buildTextRuns(
    const QVector<CharBox>& chars,
    QVector<TextRun>& outRuns,
    double lineThresholdPx,
    double gapThresholdPx)
{
    // Convert legacy parameters to new struct
    TokenSegmentationParams params;
    params.lineThresholdPx = lineThresholdPx;
    params.gapThresholdPx = gapThresholdPx;
    return buildTextRuns(chars, outRuns, params);
}

bool PdfiumTextExtractor::buildTextRuns(
    const QVector<CharBox>& chars,
    QVector<TextRun>& outRuns,
    const TokenSegmentationParams& params)
{
    outRuns.clear();
    
    if (chars.isEmpty()) {
        return true;  // Empty input is valid, just no output
    }
    
    // Use passed params directly - they take full precedence.
    // WHY: Test code and callers who pass explicit params expect those params to be used,
    // not merged with global state. Global params only apply when using the default constructor.
    TokenSegmentationParams effectiveParams = params;
    
    // =========================================================================
    // Step 1: Group characters into lines by baseline Y AND rotation angle bucket
    // Characters with different rotation buckets should NEVER be in the same line
    // =========================================================================
    
    struct CharWithLine {
        const CharBox* box;
        double centerY;
        double centerX;
        float angle;
        int angleBucket;
        int lineIndex;
    };
    
    QVector<CharWithLine> charInfos;
    charInfos.reserve(chars.size());
    
    for (const CharBox& cb : chars) {
        CharWithLine info;
        info.box = &cb;
        info.centerY = cb.bboxPx.center().y();
        info.centerX = cb.bboxPx.center().x();
        info.angle = cb.angle;
        info.angleBucket = getAngleBucket(cb.angle);
        info.lineIndex = -1;
        charInfos.append(info);
    }
    
    // Sort by angle bucket first, then by Y (or X for vertical text)
    std::sort(charInfos.begin(), charInfos.end(), 
        [](const CharWithLine& a, const CharWithLine& b) {
            if (a.angleBucket != b.angleBucket) return a.angleBucket < b.angleBucket;
            // For vertical text buckets (1, 3), sort by X instead of Y
            if (a.angleBucket == 1 || a.angleBucket == 3) {
                return a.centerX < b.centerX;
            }
            return a.centerY < b.centerY;
        });
    
    // Line info: baseline position and angle bucket
    struct LineInfo {
        double baselinePos;  // Y for horizontal, X for vertical
        int angleBucket;
        float avgAngle;
        bool isVertical;
    };
    QVector<LineInfo> lineInfos;
    
    for (CharWithLine& info : charInfos) {
        bool isVertical = (info.angleBucket == 1 || info.angleBucket == 3);
        double pos = isVertical ? info.centerX : info.centerY;
        
        // Find existing line within threshold (angle bucket MUST match exactly)
        int matchedLine = -1;
        double minDist = effectiveParams.lineThresholdPx + 1;
        
        for (int i = 0; i < lineInfos.size(); ++i) {
            // CRITICAL: Angle bucket must match exactly - no cross-rotation merging
            if (lineInfos[i].angleBucket != info.angleBucket) continue;
            
            double posDist = std::abs(pos - lineInfos[i].baselinePos);
            
            if (posDist < effectiveParams.lineThresholdPx && posDist < minDist) {
                minDist = posDist;
                matchedLine = i;
            }
        }
        
        if (matchedLine >= 0) {
            info.lineIndex = matchedLine;
            // Update running average of angle
            lineInfos[matchedLine].avgAngle = 
                (lineInfos[matchedLine].avgAngle + info.angle) / 2.0f;
        } else {
            // Create new line
            info.lineIndex = lineInfos.size();
            lineInfos.append({pos, info.angleBucket, info.angle, isVertical});
        }
    }
    
    qDebug() << "[PDFIUM] Detected" << lineInfos.size() << "text lines (angle-bucket aware)";
    
    // =========================================================================
    // Step 2: For each line, apply sophisticated segmentation
    // =========================================================================
    
    for (int lineIdx = 0; lineIdx < lineInfos.size(); ++lineIdx) {
        const LineInfo& lineInfo = lineInfos[lineIdx];
        
        // Collect chars for this line
        QVector<const CharBox*> lineChars;
        for (const CharWithLine& info : charInfos) {
            if (info.lineIndex == lineIdx) {
                lineChars.append(info.box);
            }
        }
        
        if (lineChars.isEmpty()) continue;
        
        // Sort by reading direction
        if (lineInfo.isVertical) {
            std::sort(lineChars.begin(), lineChars.end(),
                [](const CharBox* a, const CharBox* b) {
                    return a->bboxPx.top() < b->bboxPx.top();
                });
        } else {
            std::sort(lineChars.begin(), lineChars.end(),
                [](const CharBox* a, const CharBox* b) {
                    return a->bboxPx.left() < b->bboxPx.left();
                });
        }
        
        // Calculate median character dimensions for this line
        QVector<double> widths, heights;
        for (const CharBox* cb : lineChars) {
            widths.append(cb->bboxPx.width());
            heights.append(cb->bboxPx.height());
        }
        double medianW = calculateMedian(widths);
        double medianH = calculateMedian(heights);
        
        // Effective thresholds based on median char size
        double gapThreshold = qMax(effectiveParams.gapThresholdPx, 
                                   effectiveParams.gapMultiplier * medianW);
        double jitterThreshold = effectiveParams.jitterMultiplier * medianH;
        
        // =========================================================================
        // Build runs with segmentation rules
        // =========================================================================
        
        TextRun currentRun;
        currentRun.baselineY = lineInfo.baselinePos;
        currentRun.medianCharWidth = medianW;
        currentRun.medianCharHeight = medianH;
        currentRun.splitReason = SplitReason::LineBreak;  // First token in line
        
        double runBaselinePos = lineInfo.baselinePos;  // Track per-run baseline
        
        for (int charIdx = 0; charIdx < lineChars.size(); ++charIdx) {
            const CharBox* cb = lineChars[charIdx];
            SplitReason splitReason = SplitReason::None;
            
            if (!currentRun.chars.isEmpty()) {
                const CharBox& prevChar = currentRun.chars.last();
                
                // Rule 1: Angle mismatch check
                if (isAngleMismatch(cb->angle, prevChar.angle, effectiveParams.angleSplitRad)) {
                    splitReason = SplitReason::AngleMismatch;
                }
                
                // Rule 2: Excessive spatial gap
                if (splitReason == SplitReason::None) {
                    double gap;
                    if (lineInfo.isVertical) {
                        gap = cb->bboxPx.top() - prevChar.bboxPx.bottom();
                    } else {
                        gap = cb->bboxPx.left() - prevChar.bboxPx.right();
                    }
                    
                    if (gap > gapThreshold) {
                        splitReason = SplitReason::LargeGap;
                    }
                }
                
                // Rule 3: Perpendicular jitter (baseline drift)
                if (splitReason == SplitReason::None) {
                    double jitter = perpendicularOffset(*cb, runBaselinePos, lineInfo.isVertical);
                    if (jitter > jitterThreshold) {
                        splitReason = SplitReason::JitterJump;
                    }
                }
                
                // Rule 4: Area expansion guard (title-block merge prevention)
                // WHY: Detect when merging would cause abnormal expansion, such as
                // merging across text from different areas of the page.
                // Check perpendicular expansion: for horizontal text check height,
                // for vertical text check width. Growth along reading direction is expected.
                if (splitReason == SplitReason::None) {
                    QRectF expandedBbox = currentRun.bboxPx.united(cb->bboxPx);
                    double currentPerpDim = lineInfo.isVertical ? currentRun.bboxPx.width() : currentRun.bboxPx.height();
                    double expandedPerpDim = lineInfo.isVertical ? expandedBbox.width() : expandedBbox.height();
                    
                    // Only check if run already has meaningful perpendicular dimension
                    if (currentPerpDim > 1.0) {
                        double perpIncrease = (expandedPerpDim - currentPerpDim) / currentPerpDim;
                        if (perpIncrease > effectiveParams.areaExpansionMax) {
                            splitReason = SplitReason::AreaExpansion;
                        }
                    }
                }
            }
            
            // Start new run if split triggered
            if (splitReason != SplitReason::None && !currentRun.chars.isEmpty()) {
                // Finalize current run
                currentRun.charCount = currentRun.chars.size();
                float sumAngle = 0;
                for (const CharBox& c : currentRun.chars) {
                    sumAngle += c.angle;
                }
                currentRun.angle = sumAngle / currentRun.chars.size();
                
                outRuns.append(currentRun);
                
                // Start new run
                currentRun = TextRun();
                currentRun.baselineY = lineInfo.baselinePos;
                currentRun.medianCharWidth = medianW;
                currentRun.medianCharHeight = medianH;
                currentRun.splitReason = splitReason;
                
                // Reset baseline for new run
                runBaselinePos = lineInfo.isVertical ? cb->bboxPx.center().x() : cb->bboxPx.center().y();
            }
            
            // Add character to current run
            currentRun.chars.append(*cb);
            currentRun.rawText += cb->ch;
            currentRun.text += cb->normalized;
            
            // Update bounding box
            if (currentRun.bboxPx.isNull()) {
                currentRun.bboxPx = cb->bboxPx;
            } else {
                currentRun.bboxPx = currentRun.bboxPx.united(cb->bboxPx);
            }
            
            // Update running baseline (weighted average)
            double charPos = lineInfo.isVertical ? cb->bboxPx.center().x() : cb->bboxPx.center().y();
            runBaselinePos = (runBaselinePos * (currentRun.chars.size() - 1) + charPos) / currentRun.chars.size();
        }
        
        // Finalize last run
        if (!currentRun.chars.isEmpty()) {
            currentRun.charCount = currentRun.chars.size();
            float sumAngle = 0;
            for (const CharBox& c : currentRun.chars) {
                sumAngle += c.angle;
            }
            currentRun.angle = sumAngle / currentRun.chars.size();
            
            outRuns.append(currentRun);
        }
    }
    
    // =========================================================================
    // Stats and debug logging
    // =========================================================================
    
    int angleSplits = 0, gapSplits = 0, jitterSplits = 0, areaSplits = 0;
    for (const TextRun& run : outRuns) {
        switch (run.splitReason) {
            case SplitReason::AngleMismatch: angleSplits++; break;
            case SplitReason::LargeGap: gapSplits++; break;
            case SplitReason::JitterJump: jitterSplits++; break;
            case SplitReason::AreaExpansion: areaSplits++; break;
            default: break;
        }
    }
    
    qDebug() << "[PDFIUM] Built" << outRuns.size() << "text runs"
             << "(splits: angle=" << angleSplits << "gap=" << gapSplits 
             << "jitter=" << jitterSplits << "area=" << areaSplits << ")";
    
    // Log potential dimension runs for debugging
    int dimCandidates = 0;
    for (const TextRun& run : outRuns) {
        if (run.text.contains('\'') || run.text.contains('"') || run.text.contains('-')) {
            if (run.text.length() <= 20) {
                dimCandidates++;
                if (dimCandidates <= 5) {  // Log first 5
                    qDebug() << "[PDFIUM] Dim candidate:" << run.text 
                             << "chars=" << run.charCount << "at" << run.bboxPx;
                }
            }
        }
    }
    if (dimCandidates > 5) {
        qDebug() << "[PDFIUM] ..." << (dimCandidates - 5) << "more dimension candidates";
    }
    
    return true;
}

bool PdfiumTextExtractor::extractTextRuns(
    const QString& pdfPath,
    int pageIndex,
    int renderDpi,
    QVector<TextRun>& outRuns)
{
    QVector<CharBox> chars;
    
    if (!extractCharBoxes(pdfPath, pageIndex, renderDpi, chars)) {
        return false;
    }
    
    // Use global segmentation params (can be tuned via CLI or setGlobalSegmentationParams)
    // Thread-safe access via accessor function
    return buildTextRuns(chars, outRuns, globalSegmentationParams());
}

int PdfiumTextExtractor::getPageCount(const QString& pdfPath)
{
#ifdef HAS_PDFIUM
    QMutexLocker lock(&s_pdfiumMutex);
    if (!openDocument(pdfPath)) {
        return -1;
    }
    
    int count = FPDF_GetPageCount(static_cast<FPDF_DOCUMENT>(m_currentDoc));
    return count;
#else
    Q_UNUSED(pdfPath)
    m_lastError = "PDFium not available";
    return -1;
#endif
}

QVector<QRectF> PdfiumTextExtractor::findText(const QString& pdfPath, int pageIndex,
                                              const QString& query, int renderDpi)
{
    QVector<QRectF> results;
    
#ifdef HAS_PDFIUM
    QMutexLocker lock(&s_pdfiumMutex);
    if (query.isEmpty()) {
        return results;
    }
    
    if (!openDocument(pdfPath)) {
        return results;
    }
    
    FPDF_DOCUMENT doc = static_cast<FPDF_DOCUMENT>(m_currentDoc);
    
    if (pageIndex < 0 || pageIndex >= FPDF_GetPageCount(doc)) {
        m_lastError = QString("Invalid page index: %1").arg(pageIndex);
        return results;
    }
    
    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) {
        m_lastError = QString("Failed to load page %1").arg(pageIndex);
        return results;
    }
    
    // Get page info for coordinate transformation
    double widthPts = FPDF_GetPageWidth(page);
    double heightPts = FPDF_GetPageHeight(page);
    double scale = static_cast<double>(renderDpi) / 72.0;
    
    // IMPORTANT: We render with rotation=0 (raw MediaBox), so coordinates should match.
    // Don't apply PDF metadata rotation here - any rotation is handled by PdfBackend.
    int rotation = 0;  // Always use 0 - we render without rotation
    
    // Since we render without rotation, dimensions are raw MediaBox dimensions
    double renderedWidth = widthPts * scale;
    double renderedHeight = heightPts * scale;
    
    // Load text page for searching
    FPDF_TEXTPAGE textPage = FPDFText_LoadPage(page);
    if (!textPage) {
        m_lastError = "Failed to load text page";
        FPDF_ClosePage(page);
        return results;
    }
    
    // Convert query to UTF-16 for PDFium (FPDF_WIDESTRING is unsigned short*)
    // PDFium expects null-terminated UTF-16LE string
    QVector<ushort> utf16Query;
    utf16Query.reserve(query.length() + 1);
    for (int i = 0; i < query.length(); ++i) {
        utf16Query.append(query.at(i).unicode());
    }
    utf16Query.append(0);  // Null terminator
    
    // Start search (case insensitive, no whole word matching)
    FPDF_SCHHANDLE search = FPDFText_FindStart(textPage, 
        reinterpret_cast<FPDF_WIDESTRING>(utf16Query.constData()), 0, 0);
    if (!search) {
        FPDFText_ClosePage(textPage);
        FPDF_ClosePage(page);
        return results;
    }
    
    // Find all matches
    while (FPDFText_FindNext(search)) {
        int charIndex = FPDFText_GetSchResultIndex(search);
        int charCount = FPDFText_GetSchCount(search);
        
        if (charIndex < 0 || charCount <= 0) {
            continue;
        }
        
        // Get bounding box for the match by combining char boxes
        double minLeft = 1e9, minTop = 1e9;
        double maxRight = -1e9, maxBottom = -1e9;
        bool hasValidBox = false;
        
        for (int i = 0; i < charCount; ++i) {
            double left, top, right, bottom;
            if (FPDFText_GetCharBox(textPage, charIndex + i, &left, &right, &bottom, &top)) {
                // PDF coordinates: origin at bottom-left, Y increases upward
                // We need to convert to image coordinates: origin at top-left, Y increases downward
                
                // Apply rotation transformation
                double x1_px, y1_px, x2_px, y2_px;
                
                switch (rotation) {
                    case 0: // No rotation
                        x1_px = left * scale;
                        x2_px = right * scale;
                        y1_px = (heightPts - top) * scale;
                        y2_px = (heightPts - bottom) * scale;
                        break;
                    case 1: // 90° clockwise
                        x1_px = (heightPts - top) * scale;
                        x2_px = (heightPts - bottom) * scale;
                        y1_px = left * scale;
                        y2_px = right * scale;
                        break;
                    case 2: // 180°
                        x1_px = (widthPts - right) * scale;
                        x2_px = (widthPts - left) * scale;
                        y1_px = bottom * scale;
                        y2_px = top * scale;
                        break;
                    case 3: // 270° (90° counter-clockwise)
                        x1_px = bottom * scale;
                        x2_px = top * scale;
                        y1_px = (widthPts - right) * scale;
                        y2_px = (widthPts - left) * scale;
                        break;
                    default:
                        x1_px = left * scale;
                        x2_px = right * scale;
                        y1_px = (heightPts - top) * scale;
                        y2_px = (heightPts - bottom) * scale;
                        break;
                }
                
                // Ensure coordinates are ordered correctly
                if (x1_px > x2_px) std::swap(x1_px, x2_px);
                if (y1_px > y2_px) std::swap(y1_px, y2_px);
                
                minLeft = std::min(minLeft, x1_px);
                minTop = std::min(minTop, y1_px);
                maxRight = std::max(maxRight, x2_px);
                maxBottom = std::max(maxBottom, y2_px);
                hasValidBox = true;
            }
        }
        
        if (hasValidBox && maxRight > minLeft && maxBottom > minTop) {
            QRectF rect(minLeft, minTop, maxRight - minLeft, maxBottom - minTop);
            
            // Validate rect is within page bounds
            if (rect.left() >= 0 && rect.top() >= 0 &&
                rect.right() <= renderedWidth + 10 && rect.bottom() <= renderedHeight + 10) {
                results.append(rect);
            }
        }
    }
    
    // Cleanup
    FPDFText_FindClose(search);
    FPDFText_ClosePage(textPage);
    FPDF_ClosePage(page);
    
    qDebug() << "[PDFIUM SEARCH] Found" << results.size() << "matches for" << query 
             << "on page" << pageIndex;
    
#else
    Q_UNUSED(pdfPath)
    Q_UNUSED(pageIndex)
    Q_UNUSED(query)
    Q_UNUSED(renderDpi)
    m_lastError = "PDFium not available";
#endif
    
    return results;
}

