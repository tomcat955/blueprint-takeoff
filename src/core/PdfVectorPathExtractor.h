#ifndef PDFVECTORPATHEXTRACTOR_H
#define PDFVECTORPATHEXTRACTOR_H

#include "PdfLineDetector.h"  // For DetectedLine struct
#include <QString>
#include <QVector>

/**
 * @brief Extracts vector line segments directly from a PDF page via PDFium.
 *
 * Steel drawings are vector PDFs. The raster PdfLineDetector only catches
 * H/V lines via dark-pixel row/column scans, missing diagonals, short
 * callouts, and dimension leaders. This extractor walks every path object
 * (FPDFPage_CountObjects / FPDFPage_GetObject) and decomposes each path
 * into its constituent LINETO segments using FPDFPath_CountSegments /
 * FPDFPath_GetPathSegment / FPDFPathSegment_GetPoint.
 *
 * Output coordinates match what PdfBackend::renderPage produces at the
 * requested DPI — i.e. raw MediaBox at (renderDpi/72) scale, Y flipped
 * from PDF bottom-left origin to image top-left origin. PdfBackend
 * currently renders raw MediaBox WITHOUT applying any rotation (it
 * defers rotation to a later post-step), so this extractor also emits
 * raw MediaBox coordinates with no rotation applied. The page-object
 * CTM (FPDFPageObj_GetMatrix) IS applied so that path segments inside
 * Form XObjects / image-space transforms land in the right place.
 *
 * Bezier (curve) segments are skipped — we only emit straight line
 * segments. Degenerate segments (< 2 PDF points long) are dropped.
 */
class PdfVectorPathExtractor
{
public:
    PdfVectorPathExtractor();
    ~PdfVectorPathExtractor();

    /**
     * @brief Extract all line segments from a page.
     * @param pdfPath Path to the PDF file.
     * @param pageIndex Zero-based page index.
     * @param renderDpi DPI used by PdfBackend::renderPage (typically 150).
     * @return Vector of DetectedLine in image-pixel coordinates, or empty
     *         if PDFium is unavailable, the page has no vector content,
     *         or extraction failed. Caller can fall back to the raster
     *         detector when empty.
     */
    QVector<DetectedLine> extract(const QString& pdfPath,
                                  int pageIndex,
                                  int renderDpi);

    /**
     * @brief Minimum segment length in PDF points (default 2.0).
     */
    void setMinSegmentLengthPts(double pts) { m_minSegmentLengthPts = pts; }

    /**
     * @brief Hard cap on number of returned segments (default 100000).
     *
     * Some heavily-detailed drawings can emit hundreds of thousands of
     * tiny segments which would swamp the snap engine. When the cap is
     * exceeded, longest segments win.
     */
    void setMaxSegments(int n) { m_maxSegments = n; }

    QString lastError() const { return m_lastError; }

private:
    double m_minSegmentLengthPts;
    int    m_maxSegments;
    QString m_lastError;
};

#endif  // PDFVECTORPATHEXTRACTOR_H
