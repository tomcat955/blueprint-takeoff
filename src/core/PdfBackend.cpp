#include "PdfBackend.h"
#include <QDebug>
#include <QFileInfo>
#include <QMutexLocker>
#include <QJsonDocument>
#include <QTransform>

PdfBackend& PdfBackend::instance()
{
    static PdfBackend instance;
    return instance;
}

PdfBackend::PdfBackend()
{
    qDebug() << "[PDF_BACKEND] Initialized (PDFium-only backend)";
}

PdfBackend::~PdfBackend()
{
    close();
}

bool PdfBackend::isAvailable()
{
    return PdfiumTextExtractor::isAvailable();
}

bool PdfBackend::openPdf(const QString& path)
{
    QMutexLocker locker(&m_mutex);
    
    // Check if already open
    if (m_currentPath == path && m_pageCount > 0) {
        return true;
    }
    
    // Close existing document (without re-acquiring lock)
    if (!m_currentPath.isEmpty()) {
        qDebug() << "[PDF_BACKEND] Closed" << m_currentPath;
        m_extractor.closeDocument();
        m_currentPath.clear();
        m_pageCount = 0;
    }
    
    // Validate file exists
    if (!QFileInfo::exists(path)) {
        m_lastError = QString("File not found: %1").arg(path);
        qWarning() << "[PDF_BACKEND]" << m_lastError;
        return false;
    }
    
    // Get page count to validate the PDF is readable
    int count = m_extractor.getPageCount(path);
    if (count <= 0) {
        m_lastError = QString("Failed to open PDF or empty document: %1").arg(path);
        qWarning() << "[PDF_BACKEND]" << m_lastError;
        return false;
    }
    
    m_currentPath = path;
    m_pageCount = count;
    m_lastError.clear();
    
    qDebug() << "[PDF_BACKEND] Opened" << path << "with" << count << "pages";
    return true;
}

void PdfBackend::close()
{
    QMutexLocker locker(&m_mutex);
    
    if (!m_currentPath.isEmpty()) {
        qDebug() << "[PDF_BACKEND] Closed" << m_currentPath;
        // Actually close the PDFium document to free resources
        // This prevents crashes when opening new PDFs while old ones are still open
        m_extractor.closeDocument();
    }
    m_currentPath.clear();
    m_pageCount = 0;
    m_orientationCache.clear();  // Clear orientation cache when closing PDF
}

bool PdfBackend::isOpen() const
{
    QMutexLocker locker(&m_mutex);
    return !m_currentPath.isEmpty() && m_pageCount > 0;
}

int PdfBackend::pageCount() const
{
    QMutexLocker locker(&m_mutex);
    return m_pageCount;
}

QSizeF PdfBackend::pageSizePx(int pageIndex, int dpi) const
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty() || m_pageCount <= 0 || pageIndex < 0 || pageIndex >= m_pageCount) {
        return QSizeF();
    }
    
    double width = 0, height = 0;
    // Need non-const extractor for this call
    PdfiumTextExtractor& extractor = const_cast<PdfiumTextExtractor&>(m_extractor);
    if (!extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height)) {
        return QSizeF();
    }
    
    QSizeF originalSize(width, height);
    
    // Apply orientation detection if enabled
    if (m_orientationEnabled) {
        int cacheKey = pageIndex * 10000 + dpi;
        
        if (m_orientationCache.contains(cacheKey)) {
            return m_orientationCache[cacheKey].finalPageSizePx;
        }
        
        // Need to detect orientation (may be expensive, but result is cached)
        locker.unlock();
        PdfBackend& self = const_cast<PdfBackend&>(*this);
        PageOrientationResult orient = self.m_orientationNormalizer.detect(
            m_currentPath, pageIndex, dpi);
        locker.relock();
        self.m_orientationCache[cacheKey] = orient;
        
        return orient.finalPageSizePx;
    }
    
    return originalSize;
}

int PdfBackend::pageRotation(int pageIndex) const
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty() || m_pageCount <= 0 || pageIndex < 0 || pageIndex >= m_pageCount) {
        return -1;
    }
    
    PdfiumTextExtractor& extractor = const_cast<PdfiumTextExtractor&>(m_extractor);
    return extractor.getPageRotation(m_currentPath, pageIndex);
}

int PdfBackend::getPdfRotationDeg(int pageIndex) const
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty() || m_pageCount <= 0 || pageIndex < 0 || pageIndex >= m_pageCount) {
        return -1;
    }
    
    PdfiumTextExtractor& extractor = const_cast<PdfiumTextExtractor&>(m_extractor);
    return extractor.getPdfRotationDeg(m_currentPath, pageIndex);
}

QImage PdfBackend::renderPage(int pageIndex, int dpi)
{
    QMutexLocker locker(&m_mutex);
    QImage result;
    
    if (m_currentPath.isEmpty() || m_pageCount <= 0) {
        m_lastError = "No PDF is open";
        return result;
    }
    
    if (pageIndex < 0 || pageIndex >= m_pageCount) {
        m_lastError = QString("Invalid page index: %1 (document has %2 pages)")
            .arg(pageIndex).arg(m_pageCount);
        return result;
    }
    
    if (!m_extractor.renderPageToImage(m_currentPath, pageIndex, dpi, result)) {
        m_lastError = m_extractor.lastError();
        return QImage();
    }
    
    // Apply orientation normalization
    // When orientation detection is disabled, PDFium already applied rotation during rendering
    // When enabled, we can still apply heuristic-based corrections
    if (m_orientationEnabled) {
        // Get orientation result (may be cached)
        int cacheKey = pageIndex * 10000 + dpi;
        PageOrientationResult orient;
        
        if (m_orientationCache.contains(cacheKey)) {
            orient = m_orientationCache[cacheKey];
        } else {
            // Need to release lock temporarily to call detect()
            // which may need to render for projection analysis
            locker.unlock();
            orient = m_orientationNormalizer.detect(m_currentPath, pageIndex, dpi);
            locker.relock();
            m_orientationCache[cacheKey] = orient;
        }
        
        qDebug() << "[PDF_BACKEND] Orientation for page" << pageIndex 
                 << "metadataRotation=" << orient.metadataRotation
                 << "finalRotation=" << orient.finalRotation
                 << "method=" << orient.method
                 << "confidence=" << orient.confidence;
        
        // Only apply rotation when the heuristic *disagrees* with PDF metadata
        // (genuine correction) or when there's a manual override. When the
        // method is plain "metadata" — i.e. heuristic just agreed — the
        // agreement is often pollution: PDFium returns text-run angles
        // already rotated to match metadata, so text-voting trivially agrees
        // even when MediaBox is visually correct as-is. Rendering raw
        // MediaBox in that case matches what the user sees in a normal PDF
        // reader and avoids the "load it, page is sideways" surprise.
        int rotationToApply = 0;
        const bool genuineCorrection = (orient.method == "heuristic_override"
                                     || orient.method == "manual"
                                     || orient.method == "roi_aware"
                                     || orient.method == "hybrid");
        if (genuineCorrection) {
            rotationToApply = PageOrientationNormalizer::normalizeRotation(orient.finalRotation);
        }

        if (rotationToApply != 0) {
            QSize originalSize = result.size();
            QTransform transform;
            transform.rotate(rotationToApply);
            result = result.transformed(transform, Qt::SmoothTransformation);
            QSize rotatedSize = result.size();

            qDebug() << "[PDF_BACKEND] Applied heuristic-correction rotation:" << rotationToApply << "deg"
                     << "(metadata=" << orient.metadataRotation
                     << " final=" << orient.finalRotation
                     << " method=" << orient.method << ")"
                     << "size:" << originalSize << "->" << rotatedSize;
        } else {
            qDebug() << "[PDF_BACKEND] Auto-orientation: rendering raw MediaBox"
                     << "(metadata=" << orient.metadataRotation
                     << " heuristic=" << orient.heuristicRotation
                     << " method=" << orient.method
                     << ") — heuristic agreed with metadata or said 0, trust raw.";
        }
    } else {
        // Orientation detection disabled - apply manual override OR PDF metadata rotation
        int rotationToApply = 0;
        QString rotationSource;
        
        if (m_orientationNormalizer.hasOverride(m_currentPath, pageIndex)) {
            rotationToApply = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
            rotationSource = "manual_override";
        } else {
            // No manual override - use PDF metadata rotation
            int pdfRotation = m_extractor.getPageRotation(m_currentPath, pageIndex);
            rotationToApply = pdfRotation * 90;  // PDFium returns 0,1,2,3 for 0,90,180,270
            rotationSource = "pdf_metadata";
        }
        
        if (rotationToApply != 0) {
            QSize originalSize = result.size();
            QTransform transform;
            transform.rotate(rotationToApply);
            result = result.transformed(transform, Qt::SmoothTransformation);
            QSize rotatedSize = result.size();
            
            qDebug() << "[PDF_BACKEND] Applied rotation:" << rotationToApply << "deg"
                     << "source:" << rotationSource
                     << "size:" << originalSize << "->" << rotatedSize;
        } else {
            qDebug() << "[PDF_BACKEND] No rotation needed (metadata=0, no override)";
        }
    }
    
    return result;
}

QVector<TextRun> PdfBackend::extractTextRuns(int pageIndex, int dpi)
{
    QMutexLocker locker(&m_mutex);
    QVector<TextRun> runs;
    
    if (m_currentPath.isEmpty() || m_pageCount <= 0) {
        m_lastError = "No PDF is open";
        return runs;
    }
    
    if (pageIndex < 0 || pageIndex >= m_pageCount) {
        m_lastError = QString("Invalid page index: %1").arg(pageIndex);
        return runs;
    }
    
    if (!m_extractor.extractTextRuns(m_currentPath, pageIndex, dpi, runs)) {
        m_lastError = m_extractor.lastError();
        return runs;
    }
    
    // Apply orientation transformation
    int rotationToApply = 0;
    
    if (m_orientationEnabled) {
        // Use heuristic-based rotation
        int cacheKey = pageIndex * 10000 + dpi;
        PageOrientationResult orient;
        
        if (m_orientationCache.contains(cacheKey)) {
            orient = m_orientationCache[cacheKey];
        } else {
            locker.unlock();
            orient = m_orientationNormalizer.detect(m_currentPath, pageIndex, dpi);
            locker.relock();
            m_orientationCache[cacheKey] = orient;
        }
        
        rotationToApply = orient.detectedRotation;
    } else {
        // Use manual override OR PDF metadata rotation
        if (m_orientationNormalizer.hasOverride(m_currentPath, pageIndex)) {
            rotationToApply = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
        } else {
            rotationToApply = m_extractor.getPageRotation(m_currentPath, pageIndex) * 90;
        }
    }
    
    if (rotationToApply != 0 && !runs.isEmpty()) {
        // Get raw page size (un-rotated dimensions)
        double width = 0, height = 0;
        m_extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height);
        int pdfRotation = m_extractor.getPageRotation(m_currentPath, pageIndex);
        QSizeF originalSize;
        if (pdfRotation == 1 || pdfRotation == 3) {
            originalSize = QSizeF(height, width);  // Swap back
        } else {
            originalSize = QSizeF(width, height);
        }
        
        qDebug() << "[PDF_BACKEND] Applying rotation" << rotationToApply 
                 << "to" << runs.size() << "text runs, rawSize:" << originalSize;
        
        // Transform all bboxes
        for (TextRun& run : runs) {
            run.bboxPx = PageOrientationNormalizer::rotateRect(
                run.bboxPx, originalSize, rotationToApply);
            
            // Also transform char boxes
            for (CharBox& ch : run.chars) {
                ch.bboxPx = PageOrientationNormalizer::rotateRect(
                    ch.bboxPx, originalSize, rotationToApply);
            }
        }
    }
    
    return runs;
}

QVector<QRectF> PdfBackend::findText(int pageIndex, const QString& query, int dpi)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty() || m_pageCount <= 0) {
        m_lastError = "No PDF is open";
        return QVector<QRectF>();
    }
    
    if (pageIndex < 0 || pageIndex >= m_pageCount) {
        m_lastError = QString("Invalid page index: %1").arg(pageIndex);
        return QVector<QRectF>();
    }
    
    QVector<QRectF> results = m_extractor.findText(m_currentPath, pageIndex, query, dpi);
    
    // Apply orientation transformation
    if (m_orientationEnabled && !results.isEmpty()) {
        // When orientation detection is enabled, use heuristic-based rotation
        int cacheKey = pageIndex * 10000 + dpi;
        PageOrientationResult orient;
        
        if (m_orientationCache.contains(cacheKey)) {
            orient = m_orientationCache[cacheKey];
        } else {
            locker.unlock();
            orient = m_orientationNormalizer.detect(m_currentPath, pageIndex, dpi);
            locker.relock();
            m_orientationCache[cacheKey] = orient;
        }
        
        if (orient.detectedRotation != 0) {
            double width = 0, height = 0;
            m_extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height);
            QSizeF originalSize(width, height);
            
            for (QRectF& rect : results) {
                rect = PageOrientationNormalizer::rotateRect(
                    rect, originalSize, orient.detectedRotation);
            }
        }
    } else if (!m_orientationEnabled && !results.isEmpty()) {
        // When orientation detection is disabled, use manual override OR PDF metadata rotation
        int rotationToApply = 0;
        
        if (m_orientationNormalizer.hasOverride(m_currentPath, pageIndex)) {
            rotationToApply = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
        } else {
            // Use PDF metadata rotation
            rotationToApply = m_extractor.getPageRotation(m_currentPath, pageIndex) * 90;
        }
        
        if (rotationToApply != 0) {
            double width = 0, height = 0;
            m_extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height);
            // Un-rotate to get raw dimensions
            int pdfRotation = m_extractor.getPageRotation(m_currentPath, pageIndex);
            QSizeF originalSize;
            if (pdfRotation == 1 || pdfRotation == 3) {
                originalSize = QSizeF(height, width);  // Swap back
            } else {
                originalSize = QSizeF(width, height);
            }
            
            qDebug() << "[PDF_BACKEND] Applying rotation" << rotationToApply 
                     << "to" << results.size() << "text rects, rawSize:" << originalSize;
            
            for (QRectF& rect : results) {
                rect = PageOrientationNormalizer::rotateRect(
                    rect, originalSize, rotationToApply);
            }
        }
    }
    
    return results;
}

QVector<CharBox> PdfBackend::extractCharBoxes(int pageIndex, int dpi)
{
    QMutexLocker locker(&m_mutex);
    QVector<CharBox> chars;
    
    if (m_currentPath.isEmpty() || m_pageCount <= 0) {
        m_lastError = "No PDF is open";
        return chars;
    }
    
    if (pageIndex < 0 || pageIndex >= m_pageCount) {
        m_lastError = QString("Invalid page index: %1").arg(pageIndex);
        return chars;
    }
    
    if (!m_extractor.extractCharBoxes(m_currentPath, pageIndex, dpi, chars)) {
        m_lastError = m_extractor.lastError();
        return chars;
    }
    
    // Apply orientation transformation
    int rotationToApply = 0;
    
    if (m_orientationEnabled) {
        // Use heuristic-based rotation
        int cacheKey = pageIndex * 10000 + dpi;
        PageOrientationResult orient;
        
        if (m_orientationCache.contains(cacheKey)) {
            orient = m_orientationCache[cacheKey];
        } else {
            locker.unlock();
            orient = m_orientationNormalizer.detect(m_currentPath, pageIndex, dpi);
            locker.relock();
            m_orientationCache[cacheKey] = orient;
        }
        
        rotationToApply = orient.detectedRotation;
    } else {
        // Use manual override OR PDF metadata rotation
        if (m_orientationNormalizer.hasOverride(m_currentPath, pageIndex)) {
            rotationToApply = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
        } else {
            rotationToApply = m_extractor.getPageRotation(m_currentPath, pageIndex) * 90;
        }
    }
    
    if (rotationToApply != 0 && !chars.isEmpty()) {
        double width = 0, height = 0;
        m_extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height);
        int pdfRotation = m_extractor.getPageRotation(m_currentPath, pageIndex);
        QSizeF originalSize;
        if (pdfRotation == 1 || pdfRotation == 3) {
            originalSize = QSizeF(height, width);  // Swap back
        } else {
            originalSize = QSizeF(width, height);
        }
        
        for (CharBox& ch : chars) {
            ch.bboxPx = PageOrientationNormalizer::rotateRect(
                ch.bboxPx, originalSize, rotationToApply);
        }
    }
    
    return chars;
}

QString PdfBackend::extractFullText(int pageIndex, int dpi)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty() || m_pageCount <= 0) {
        m_lastError = "No PDF is open";
        return QString();
    }
    
    if (pageIndex < 0 || pageIndex >= m_pageCount) {
        m_lastError = QString("Invalid page index: %1").arg(pageIndex);
        return QString();
    }
    
    // Extract text runs and concatenate into full text
    QVector<TextRun> runs;
    if (!m_extractor.extractTextRuns(m_currentPath, pageIndex, dpi, runs)) {
        m_lastError = m_extractor.lastError();
        return QString();
    }
    
    // Concatenate all text runs with spaces
    QString fullText;
    for (const TextRun& run : runs) {
        if (!fullText.isEmpty()) {
            fullText += ' ';
        }
        fullText += run.text;
    }
    
    return fullText;
}

// ============================================================================
// Orientation Normalization
// ============================================================================

PageOrientationResult PdfBackend::getPageOrientation(int pageIndex, int dpi)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) {
        return PageOrientationResult();
    }
    
    // Check cache first
    int cacheKey = pageIndex * 10000 + dpi;  // Combine pageIndex and dpi
    if (m_orientationCache.contains(cacheKey)) {
        return m_orientationCache[cacheKey];
    }
    
    // Detect orientation
    PageOrientationResult result;
    if (m_orientationEnabled) {
        result = m_orientationNormalizer.detect(m_currentPath, pageIndex, dpi, m_orientationNormalizer.policy());
    } else {
        // Only use PDFium metadata rotation
        int metadataRot = m_extractor.getPdfRotationDeg(m_currentPath, pageIndex);
        if (metadataRot < 0) metadataRot = 0;
        result.pageIndex = pageIndex;
        result.metadataRotation = metadataRot;
        result.heuristicRotation = 0;
        result.heuristicConfidence = 0.0;
        result.finalRotation = PageOrientationNormalizer::normalizeRotation(metadataRot);
        result.confidence = 1.0;
        result.method = "metadata_only";
        result.metadataOverridden = false;
        
        // Legacy fields
        result.pdfiumRotation = metadataRot;
        result.detectedRotation = 0;
        
        double width = 0, height = 0;
        m_extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height);
        result.finalPageSizePx = PageOrientationNormalizer::getRotatedPageSize(
            QSizeF(width, height), result.finalRotation);
    }
    
    // Cache the result
    m_orientationCache[cacheKey] = result;
    
    return result;
}

void PdfBackend::setOrientationOverride(int pageIndex, int rotation)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty()) return;
    
    m_orientationNormalizer.setOverride(m_currentPath, pageIndex, rotation);
    
    // Clear cache for this page (all DPIs)
    QList<int> keysToRemove;
    for (auto it = m_orientationCache.begin(); it != m_orientationCache.end(); ++it) {
        if (it.key() / 10000 == pageIndex) {
            keysToRemove.append(it.key());
        }
    }
    for (int key : keysToRemove) {
        m_orientationCache.remove(key);
    }
}

void PdfBackend::clearOrientationOverride(int pageIndex)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty()) return;
    
    m_orientationNormalizer.clearOverride(m_currentPath, pageIndex);
    
    // Clear cache for this page
    QList<int> keysToRemove;
    for (auto it = m_orientationCache.begin(); it != m_orientationCache.end(); ++it) {
        if (it.key() / 10000 == pageIndex) {
            keysToRemove.append(it.key());
        }
    }
    for (int key : keysToRemove) {
        m_orientationCache.remove(key);
    }
}

bool PdfBackend::hasOrientationOverride(int pageIndex) const
{
    if (m_currentPath.isEmpty()) return false;
    return m_orientationNormalizer.hasOverride(m_currentPath, pageIndex);
}

int PdfBackend::getOrientationOverride(int pageIndex) const
{
    if (m_currentPath.isEmpty()) return 0;
    if (!m_orientationNormalizer.hasOverride(m_currentPath, pageIndex)) return 0;
    return m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
}

bool PdfBackend::getRawPageSize(int pageIndex, int dpi, double& outWidth, double& outHeight) const
{
    if (m_currentPath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) {
        return false;
    }
    
    // Get raw MediaBox dimensions (no rotation applied)
    PdfiumTextExtractor& extractor = const_cast<PdfiumTextExtractor&>(m_extractor);
    double width = 0, height = 0;
    
    // The extractor's getPageSize may apply rotation - we need raw dimensions
    // Use a direct PDFium call through extractor's infrastructure
    if (!extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height)) {
        return false;
    }
    
    // getPageSize returns rotated dimensions if PDF has rotation metadata
    // We need to un-rotate them to get raw MediaBox size
    int pdfRotation = extractor.getPageRotation(m_currentPath, pageIndex);
    if (pdfRotation == 1 || pdfRotation == 3) {
        // Swap back to get raw dimensions
        outWidth = height;
        outHeight = width;
    } else {
        outWidth = width;
        outHeight = height;
    }
    
    return true;
}

int PdfBackend::getPageMetadataRotation(int pageIndex) const
{
    if (m_currentPath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) {
        return 0;
    }
    
    PdfiumTextExtractor& extractor = const_cast<PdfiumTextExtractor&>(m_extractor);
    int pdfRotation = extractor.getPageRotation(m_currentPath, pageIndex);
    
    // PDFium returns 0,1,2,3 for 0°,90°,180°,270°
    return pdfRotation * 90;
}

int PdfBackend::getEffectiveRotation(int pageIndex) const
{
    if (m_currentPath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) {
        qDebug() << "[PDF_BACKEND] getEffectiveRotation: invalid state, returning 0";
        return 0;
    }
    
    // When orientation detection is disabled, check manual override first
    if (!m_orientationEnabled) {
        if (m_orientationNormalizer.hasOverride(m_currentPath, pageIndex)) {
            int rotation = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
            qDebug() << "[PDF_BACKEND] getEffectiveRotation: manual override =" << rotation;
            return rotation;
        }
        // No manual override - use PDF metadata
        int metadataRotation = getPageMetadataRotation(pageIndex);
        qDebug() << "[PDF_BACKEND] getEffectiveRotation: PDF metadata =" << metadataRotation;
        return metadataRotation;
    }
    
    // When orientation detection is enabled, use heuristic result
    // (not implemented here - would need access to orientation cache)
    qDebug() << "[PDF_BACKEND] getEffectiveRotation: orientation detection enabled, returning 0";
    return 0;
}

void PdfBackend::rotatePageClockwise(int pageIndex)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) return;
    
    // Get current rotation override (or 0 if none)
    int currentRotation = 0;
    if (m_orientationNormalizer.hasOverride(m_currentPath, pageIndex)) {
        currentRotation = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
    }
    
    // Add 90° clockwise
    int newRotation = PageOrientationNormalizer::normalizeRotation(currentRotation + 90);
    
    qDebug() << "[PDF_BACKEND] rotatePageClockwise: currentRotation=" << currentRotation
             << "newRotation=" << newRotation;
    
    m_orientationNormalizer.setOverride(m_currentPath, pageIndex, newRotation);
    
    // Clear cache
    clearOrientationCache();
    
    // Verify override was set
    int verifyOverride = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
    qDebug() << "[PDF_BACKEND] Override set, verify=" << verifyOverride;
}

void PdfBackend::rotatePageCounterClockwise(int pageIndex)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) return;
    
    // Get current rotation override (or 0 if none)
    int currentRotation = 0;
    if (m_orientationNormalizer.hasOverride(m_currentPath, pageIndex)) {
        currentRotation = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
    }
    
    // Subtract 90° (counter-clockwise)
    int newRotation = PageOrientationNormalizer::normalizeRotation(currentRotation - 90);
    
    qDebug() << "[PDF_BACKEND] rotatePageCounterClockwise: currentRotation=" << currentRotation
             << "newRotation=" << newRotation;
    
    m_orientationNormalizer.setOverride(m_currentPath, pageIndex, newRotation);
    
    // Clear cache
    clearOrientationCache();
    
    // Verify override was set
    int verifyOverride = m_orientationNormalizer.getOverride(m_currentPath, pageIndex);
    qDebug() << "[PDF_BACKEND] Override set, verify=" << verifyOverride;
}

void PdfBackend::loadOrientationOverrides(const QString& filePath)
{
    QMutexLocker locker(&m_mutex);
    m_orientationNormalizer.loadOverrides(filePath);
    m_orientationCache.clear();
}

void PdfBackend::saveOrientationOverrides(const QString& filePath)
{
    QMutexLocker locker(&m_mutex);
    m_orientationNormalizer.saveOverrides(filePath);
}

QJsonObject PdfBackend::generateOrientationReport(int dpi)
{
    QMutexLocker locker(&m_mutex);
    
    if (m_currentPath.isEmpty()) {
        return QJsonObject();
    }
    
    return m_orientationNormalizer.generateReport(m_currentPath, dpi);
}

void PdfBackend::clearOrientationCache()
{
    // Note: m_mutex should already be locked when called internally
    m_orientationCache.clear();
}

// Internal helpers for coordinate transformation
QRectF PdfBackend::transformToFinalOrientation(const QRectF& rect, int pageIndex, int dpi) const
{
    if (!m_orientationEnabled) {
        return rect;
    }
    
    // Get cached orientation (const_cast is safe here since we're just reading)
    PdfBackend& self = const_cast<PdfBackend&>(*this);
    PageOrientationResult orient = self.getPageOrientation(pageIndex, dpi);
    
    if (orient.detectedRotation == 0) {
        return rect;  // No additional rotation needed
    }
    
    // Get original page size (before detected rotation)
    double width = 0, height = 0;
    PdfiumTextExtractor& extractor = const_cast<PdfiumTextExtractor&>(m_extractor);
    extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height);
    QSizeF originalSize(width, height);
    
    // Apply detected rotation to coordinates
    return PageOrientationNormalizer::rotateRect(rect, originalSize, orient.detectedRotation);
}

QPointF PdfBackend::transformToFinalOrientation(const QPointF& point, int pageIndex, int dpi) const
{
    if (!m_orientationEnabled) {
        return point;
    }
    
    PdfBackend& self = const_cast<PdfBackend&>(*this);
    PageOrientationResult orient = self.getPageOrientation(pageIndex, dpi);
    
    if (orient.detectedRotation == 0) {
        return point;
    }
    
    double width = 0, height = 0;
    PdfiumTextExtractor& extractor = const_cast<PdfiumTextExtractor&>(m_extractor);
    extractor.getPageSize(m_currentPath, pageIndex, dpi, width, height);
    QSizeF originalSize(width, height);
    
    return PageOrientationNormalizer::rotatePoint(point, originalSize, orient.detectedRotation);
}

