#ifndef SNAPENGINE_H
#define SNAPENGINE_H

#include <QPointF>
#include <QVector>
#include "../models/Measurement.h"
#include "PdfLineDetector.h"

/**
 * @brief Type of snap that occurred.
 *
 * Order matters — `findSnap` sorts candidates by enum value (lower wins),
 * so this list defines the snap priority from highest to lowest.
 */
enum class SnapType {
    None,           // No snap
    Endpoint,       // Snapped to a vertex/endpoint (measurement)
    PdfEndpoint,    // Snapped to PDF line endpoint
    Intersection,   // Snapped to intersection of two segments (geometric x-point)
    Midpoint,       // Snapped to midpoint of a measurement segment
    PdfMidpoint,    // Snapped to midpoint of a PDF line
    Perpendicular,  // Snapped to perpendicular foot from anchor onto a segment
    OnSegment,      // Snapped to nearest point on a measurement segment
    PdfOnLine       // Snapped to nearest point on a PDF line
};

/**
 * @brief Result of a snap operation.
 */
struct SnapResult {
    bool snapped = false;           // Whether a snap occurred
    QPointF point;                  // The snapped point in page pixels
    SnapType type = SnapType::None; // Type of snap
    int measurementId = -1;         // ID of measurement snapped to
    int segmentIndex = -1;          // Index of segment (for polylines)
    double distance = 0.0;          // Distance from cursor to snap point
    
    // Segment endpoints (useful for dimension suggestion)
    QPointF segmentA;
    QPointF segmentB;
};

/**
 * @brief Engine for snapping cursor to existing measurement geometry.
 * 
 * Supports three snap types with priority:
 * 1. Endpoint snap (highest) - vertices of measurements
 * 2. Midpoint snap - center of each segment
 * 3. On-segment snap (lowest) - perpendicular projection onto segments
 */
class SnapEngine
{
public:
    SnapEngine() = default;
    
    /**
     * @brief Find the best snap point near the cursor (measurements only).
     * @param cursorPagePx Cursor position in page pixel coordinates
     * @param tolPagePx Snap tolerance in page pixels
     * @param measurements All measurements on the current page
     * @param excludeId Measurement ID to exclude (e.g., the one being drawn)
     * @return SnapResult with snap information
     */
    SnapResult findSnap(QPointF cursorPagePx, double tolPagePx,
                        const QVector<Measurement>& measurements,
                        int excludeId = -1) const;
    
    /**
     * @brief Find the best snap point near the cursor (measurements + PDF lines).
     * @param cursorPagePx Cursor position in page pixel coordinates
     * @param tolPagePx Snap tolerance in page pixels
     * @param measurements All measurements on the current page
     * @param pdfLines Detected lines from the PDF drawing
     * @param excludeId Measurement ID to exclude (e.g., the one being drawn)
     * @return SnapResult with snap information
     */
    SnapResult findSnap(QPointF cursorPagePx, double tolPagePx,
                        const QVector<Measurement>& measurements,
                        const QVector<DetectedLine>& pdfLines,
                        int excludeId = -1) const;

    /**
     * @brief Full snap with optional drawing anchor and intersection support.
     *
     * @param cursorPagePx Cursor position in page pixel coordinates
     * @param tolPagePx    Base snap tolerance in page pixels
     * @param measurements All measurements on the current page
     * @param pdfLines     Detected PDF lines on the current page
     * @param anchorOrNull When non-null, treated as the in-progress drawing
     *                    anchor (e.g. the first click of a line). Enables
     *                    Perpendicular snap (perpendicular from anchor onto
     *                    each candidate segment).
     * @param excludeId    Measurement ID to exclude (the one being drawn)
     */
    SnapResult findSnap(QPointF cursorPagePx, double tolPagePx,
                        const QVector<Measurement>& measurements,
                        const QVector<DetectedLine>& pdfLines,
                        const QPointF* anchorOrNull,
                        int excludeId = -1) const;
    
    /**
     * @brief Get a display string for the snap type.
     */
    static QString snapTypeString(SnapType type);
    
    /**
     * @brief Get a short label for the snap type (E/M/S).
     */
    static QString snapTypeLabel(SnapType type);

private:
    struct SnapCandidate {
        QPointF point;
        SnapType type;
        int measurementId;
        int segmentIndex;
        double distance;
        QPointF segmentA;
        QPointF segmentB;
    };
    
    /**
     * @brief Collect all endpoint candidates from measurements.
     */
    void collectEndpoints(QPointF cursor, double tol,
                         const QVector<Measurement>& measurements,
                         int excludeId,
                         QVector<SnapCandidate>& candidates) const;
    
    /**
     * @brief Collect all midpoint candidates from measurements.
     */
    void collectMidpoints(QPointF cursor, double tol,
                         const QVector<Measurement>& measurements,
                         int excludeId,
                         QVector<SnapCandidate>& candidates) const;
    
    /**
     * @brief Collect all on-segment candidates from measurements.
     */
    void collectOnSegment(QPointF cursor, double tol,
                         const QVector<Measurement>& measurements,
                         int excludeId,
                         QVector<SnapCandidate>& candidates) const;
    
    /**
     * @brief Collect snap candidates from PDF detected lines.
     */
    void collectPdfLineSnaps(QPointF cursor, double tol,
                            const QVector<DetectedLine>& pdfLines,
                            QVector<SnapCandidate>& candidates) const;

    /**
     * @brief Collect intersection candidates between all segment pairs
     *        (PDF×PDF, PDF×measurement, measurement×measurement).
     */
    void collectIntersections(QPointF cursor, double tol,
                              const QVector<Measurement>& measurements,
                              const QVector<DetectedLine>& pdfLines,
                              int excludeId,
                              QVector<SnapCandidate>& candidates) const;

    /**
     * @brief Collect perpendicular-foot candidates from `anchor` onto each
     *        segment. The cursor's distance to that foot must be within tol.
     */
    void collectPerpendiculars(QPointF cursor, double tol,
                               QPointF anchor,
                               const QVector<Measurement>& measurements,
                               const QVector<DetectedLine>& pdfLines,
                               int excludeId,
                               QVector<SnapCandidate>& candidates) const;

    /**
     * @brief Compute intersection of two segments (a1-a2) and (b1-b2).
     * @param outPoint  Filled with the intersection point if returns true.
     * @return true if segments cross inside both their finite extents.
     */
    bool segmentIntersection(QPointF a1, QPointF a2,
                             QPointF b1, QPointF b2,
                             QPointF& outPoint) const;
    
    /**
     * @brief Project a point onto a line segment.
     * @param p The point to project
     * @param a Start of segment
     * @param b End of segment
     * @return The projected point (clamped to segment)
     */
    QPointF projectPointOnSegment(QPointF p, QPointF a, QPointF b) const;
    
    /**
     * @brief Calculate distance between two points.
     */
    double distance(QPointF a, QPointF b) const;
};

#endif // SNAPENGINE_H

