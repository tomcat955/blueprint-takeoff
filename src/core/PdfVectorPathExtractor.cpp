#include "PdfVectorPathExtractor.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <mutex>

#ifdef HAS_PDFIUM
#include <fpdfview.h>
#include <fpdf_edit.h>
#endif

// ---------------------------------------------------------------------------
// PDFium serialization
// ---------------------------------------------------------------------------
//
// PDFium is not safe for concurrent use across threads. The other PDFium
// users in this codebase (PdfiumTextExtractor, PdfBackend) each guard their
// calls with file-static mutexes, so cross-TU calls remain a theoretical
// race. In practice the line extractor is called from BlueprintView during
// page load (GUI thread) immediately after the page is rendered, while the
// text extractor runs from MainWindow callbacks on the same thread, so
// they don't overlap in normal use. We still take our own recursive mutex
// to make multi-call use safe inside this extractor.
namespace {
QRecursiveMutex& pdfiumMutex()
{
    static QRecursiveMutex m;
    return m;
}

void initPdfiumOnce()
{
#ifdef HAS_PDFIUM
    static std::once_flag flag;
    std::call_once(flag, []() {
        // FPDF_InitLibrary is reference-counted internally; calling it from
        // multiple translation units is safe, but we only want to do it once
        // from our side.
        FPDF_InitLibrary();
        qDebug() << "[PDF_VEC] PDFium library initialized";
    });
#endif
}
}  // namespace

PdfVectorPathExtractor::PdfVectorPathExtractor()
    : m_minSegmentLengthPts(2.0)
    , m_maxSegments(100000)
{
    initPdfiumOnce();
}

PdfVectorPathExtractor::~PdfVectorPathExtractor() = default;

#ifndef HAS_PDFIUM

QVector<DetectedLine> PdfVectorPathExtractor::extract(const QString& pdfPath,
                                                       int pageIndex,
                                                       int renderDpi)
{
    Q_UNUSED(pdfPath);
    Q_UNUSED(pageIndex);
    Q_UNUSED(renderDpi);
    m_lastError = "PDFium not available";
    return {};
}

#else

namespace {

// A 2D affine transform matching the PDF/PDFium convention:
//   x' = a*x + c*y + e
//   y' = b*x + d*y + f
struct AffineXf {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;

    static AffineXf identity() { return AffineXf(); }

    static AffineXf fromPdfium(const FS_MATRIX& m) {
        AffineXf x;
        x.a = m.a; x.b = m.b; x.c = m.c; x.d = m.d; x.e = m.e; x.f = m.f;
        return x;
    }

    // Returns this composed with `child` (child applied first, then this).
    // In PDF, the page object's CTM transforms object-local coords to page
    // coords. When walking a Form XObject, the parent form's CTM further
    // maps the inner object's page-local coords to outer page coords.
    AffineXf composeOver(const AffineXf& child) const {
        AffineXf r;
        r.a = a * child.a + c * child.b;
        r.b = b * child.a + d * child.b;
        r.c = a * child.c + c * child.d;
        r.d = b * child.c + d * child.d;
        r.e = a * child.e + c * child.f + e;
        r.f = b * child.e + d * child.f + f;
        return r;
    }

    void apply(double x, double y, double& outX, double& outY) const {
        outX = a * x + c * y + e;
        outY = b * x + d * y + f;
    }
};

struct SegmentOut {
    double x1, y1, x2, y2;   // PDF user-space points (after CTM)
};

// Recursively walks a single page object. If it's a path, emits LINETO
// segments into `out`. If it's a Form XObject, recurses into its children
// with the composed CTM. Anything else (image/text/shading) is ignored.
//
// `outerXf` is the transform from the path's local space to PDF user-space
// (raw MediaBox).
void walkObject(FPDF_PAGEOBJECT obj, const AffineXf& outerXf,
                QVector<SegmentOut>& out, int depth)
{
    if (!obj) return;
    if (depth > 8) return;  // sanity cap on nesting

    int type = FPDFPageObj_GetType(obj);

    // Get this object's CTM and compose with outer.
    FS_MATRIX raw;
    AffineXf objXf;
    if (FPDFPageObj_GetMatrix(obj, &raw)) {
        objXf = AffineXf::fromPdfium(raw);
    }
    AffineXf totalXf = outerXf.composeOver(objXf);

    if (type == FPDF_PAGEOBJ_PATH) {
        int segCount = FPDFPath_CountSegments(obj);
        if (segCount <= 0) return;

        double cursorX = 0.0, cursorY = 0.0;     // current point in local coords
        double subpathX = 0.0, subpathY = 0.0;   // start of current subpath (for CLOSE)
        bool   havePrev = false;
        bool   haveSubpathStart = false;

        for (int i = 0; i < segCount; ++i) {
            FPDF_PATHSEGMENT seg = FPDFPath_GetPathSegment(obj, i);
            if (!seg) continue;

            float fx = 0, fy = 0;
            if (!FPDFPathSegment_GetPoint(seg, &fx, &fy)) continue;

            int segType = FPDFPathSegment_GetType(seg);
            bool isClose = (FPDFPathSegment_GetClose(seg) != 0);

            double nx = fx;
            double ny = fy;

            if (segType == FPDF_SEGMENT_MOVETO) {
                cursorX = nx; cursorY = ny;
                subpathX = nx; subpathY = ny;
                havePrev = true;
                haveSubpathStart = true;
            } else if (segType == FPDF_SEGMENT_LINETO) {
                if (havePrev) {
                    SegmentOut s;
                    totalXf.apply(cursorX, cursorY, s.x1, s.y1);
                    totalXf.apply(nx,      ny,      s.x2, s.y2);
                    out.append(s);
                }
                cursorX = nx; cursorY = ny;
                havePrev = true;
            } else if (segType == FPDF_SEGMENT_BEZIERTO) {
                // Skip curves — we only want straight segments.
                cursorX = nx; cursorY = ny;
                havePrev = true;
            }

            // A close flag on any segment means: also draw a line back to the
            // start of the current subpath.
            if (isClose && haveSubpathStart && havePrev) {
                if (std::abs(cursorX - subpathX) > 1e-9 ||
                    std::abs(cursorY - subpathY) > 1e-9) {
                    SegmentOut s;
                    totalXf.apply(cursorX, cursorY, s.x1, s.y1);
                    totalXf.apply(subpathX, subpathY, s.x2, s.y2);
                    out.append(s);
                }
                cursorX = subpathX; cursorY = subpathY;
            }
        }
    } else if (type == FPDF_PAGEOBJ_FORM) {
        // Walk the nested objects inside this Form XObject.
        int childCount = FPDFFormObj_CountObjects(obj);
        for (int i = 0; i < childCount; ++i) {
            FPDF_PAGEOBJECT child = FPDFFormObj_GetObject(
                obj, static_cast<unsigned long>(i));
            walkObject(child, totalXf, out, depth + 1);
        }
    }
    // All other types (image, text, shading) intentionally ignored — they
    // don't represent line geometry we'd want to snap to.
}

}  // namespace

QVector<DetectedLine> PdfVectorPathExtractor::extract(const QString& pdfPath,
                                                       int pageIndex,
                                                       int renderDpi)
{
    QVector<DetectedLine> result;
    m_lastError.clear();

    if (pdfPath.isEmpty() || pageIndex < 0 || renderDpi <= 0) {
        m_lastError = "Invalid arguments";
        return result;
    }

    QElapsedTimer timer;
    timer.start();

    QMutexLocker lock(&pdfiumMutex());

    QByteArray pathUtf8 = pdfPath.toUtf8();
    FPDF_DOCUMENT doc = FPDF_LoadDocument(pathUtf8.constData(), nullptr);
    if (!doc) {
        unsigned long err = FPDF_GetLastError();
        m_lastError = QString("FPDF_LoadDocument failed: %1").arg(err);
        qWarning() << "[PDF_VEC]" << m_lastError << pdfPath;
        return result;
    }

    int pageCount = FPDF_GetPageCount(doc);
    if (pageIndex >= pageCount) {
        m_lastError = QString("Page index %1 out of range (count=%2)")
                          .arg(pageIndex).arg(pageCount);
        FPDF_CloseDocument(doc);
        return result;
    }

    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) {
        m_lastError = QString("FPDF_LoadPage failed for page %1").arg(pageIndex);
        FPDF_CloseDocument(doc);
        return result;
    }

    const double pageWidthPts  = FPDF_GetPageWidth(page);
    const double pageHeightPts = FPDF_GetPageHeight(page);
    const int pdfRotation      = FPDFPage_GetRotation(page);  // 0,1,2,3
    const double scale         = static_cast<double>(renderDpi) / 72.0;

    QVector<SegmentOut> rawSegments;
    rawSegments.reserve(8192);

    const int objCount = FPDFPage_CountObjects(page);
    qDebug() << "[PDF_VEC] Page" << pageIndex << "objects=" << objCount
             << "MediaBox(pts)=" << pageWidthPts << "x" << pageHeightPts
             << "rotation=" << pdfRotation;

    for (int i = 0; i < objCount; ++i) {
        FPDF_PAGEOBJECT obj = FPDFPage_GetObject(page, i);
        walkObject(obj, AffineXf::identity(), rawSegments, 0);
    }

    FPDF_ClosePage(page);
    FPDF_CloseDocument(doc);
    lock.unlock();

    qDebug() << "[PDF_VEC] Extracted" << rawSegments.size()
             << "raw segments in" << timer.elapsed() << "ms";

    if (rawSegments.isEmpty()) {
        // No vector content — caller should fall back to raster detector.
        return result;
    }

    // ----------------------------------------------------------------------
    // Convert PDF user-space segments to image pixel coordinates.
    //
    // PdfBackend::renderPage renders the raw MediaBox WITHOUT any rotation
    // (rotation is applied later, only when heuristics override). So our
    // image-pixel coords must also be raw-MediaBox at (renderDpi/72) scale,
    // with Y flipped (PDF: bottom-left origin → image: top-left origin).
    //
    // We honor PDF metadata rotation here as a no-op: PdfBackend does NOT
    // apply it during render, so we shouldn't either. If a downstream
    // consumer later rotates the rendered image, the line coordinates
    // would need a matching transform — but that's symmetric to how text
    // boxes are handled (they're also in raw MediaBox space) and is out
    // of scope for this extractor.
    // ----------------------------------------------------------------------

    const double minLenPts = m_minSegmentLengthPts;
    const double minLenPtsSq = minLenPts * minLenPts;

    QVector<DetectedLine> lines;
    lines.reserve(rawSegments.size());

    int degenerateDropped = 0;

    for (const SegmentOut& s : rawSegments) {
        const double dx = s.x2 - s.x1;
        const double dy = s.y2 - s.y1;
        const double lenSqPts = dx * dx + dy * dy;
        if (lenSqPts < minLenPtsSq) {
            ++degenerateDropped;
            continue;
        }

        // Flip Y: PDF y=0 is bottom of MediaBox, image y=0 is top.
        const double px1 = s.x1 * scale;
        const double py1 = (pageHeightPts - s.y1) * scale;
        const double px2 = s.x2 * scale;
        const double py2 = (pageHeightPts - s.y2) * scale;

        DetectedLine dl;
        dl.start = QPointF(px1, py1);
        dl.end   = QPointF(px2, py2);

        const double pdxPx = px2 - px1;
        const double pdyPx = py2 - py1;
        dl.length = std::sqrt(pdxPx * pdxPx + pdyPx * pdyPx);

        // Classify orientation generously (within ~2° of axis-aligned).
        const double absAngle =
            std::atan2(std::abs(pdyPx), std::abs(pdxPx));  // [0, π/2]
        const double horizThresh = qDegreesToRadians(2.0);
        const double vertThresh  = qDegreesToRadians(88.0);
        dl.isHorizontal = absAngle <= horizThresh;
        dl.isVertical   = absAngle >= vertThresh;

        lines.append(dl);
    }

    // Cap to maxSegments by keeping the longest ones — diagonals and short
    // callout leaders are still preserved relative to noise. The snap engine
    // can handle a few thousand cleanly; large caps are mainly to prevent
    // pathological PDFs from killing perf.
    if (m_maxSegments > 0 && lines.size() > m_maxSegments) {
        std::nth_element(lines.begin(),
                         lines.begin() + m_maxSegments,
                         lines.end(),
                         [](const DetectedLine& a, const DetectedLine& b) {
                             return a.length > b.length;
                         });
        lines.resize(m_maxSegments);
    }

    qDebug() << "[PDF_VEC] Page" << pageIndex
             << "raw=" << rawSegments.size()
             << "dropDegenerate=" << degenerateDropped
             << "kept=" << lines.size()
             << "elapsedMs=" << timer.elapsed();

    // Suppress unused-variable warning when pdfRotation logging is the only
    // use of it.
    Q_UNUSED(pageWidthPts);

    return lines;
}

#endif  // HAS_PDFIUM
