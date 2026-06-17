#include "SnapEngine.h"
#include <cmath>
#include <algorithm>

SnapResult SnapEngine::findSnap(QPointF cursorPagePx, double tolPagePx,
                                const QVector<Measurement>& measurements,
                                int excludeId) const
{
    return findSnap(cursorPagePx, tolPagePx, measurements, {}, nullptr, excludeId);
}

SnapResult SnapEngine::findSnap(QPointF cursorPagePx, double tolPagePx,
                                const QVector<Measurement>& measurements,
                                const QVector<DetectedLine>& pdfLines,
                                int excludeId) const
{
    return findSnap(cursorPagePx, tolPagePx, measurements, pdfLines, nullptr, excludeId);
}

SnapResult SnapEngine::findSnap(QPointF cursorPagePx, double tolPagePx,
                                const QVector<Measurement>& measurements,
                                const QVector<DetectedLine>& pdfLines,
                                const QPointF* anchorOrNull,
                                int excludeId) const
{
    // Per-type tolerance multipliers. Endpoint and Intersection are
    // "geometrically exact" features and should only snap when the cursor
    // is closer; on-segment / perpendicular use the full tolerance because
    // those are continuous along the line.
    const double tolEndpoint     = tolPagePx * 0.75;
    const double tolIntersection = tolPagePx * 0.85;
    const double tolMidpoint     = tolPagePx * 0.85;
    const double tolPerpendicular = tolPagePx * 1.00;
    const double tolOnSegment    = tolPagePx * 1.00;

    QVector<SnapCandidate> candidates;

    // Geometric features (highest priority)
    collectEndpoints(cursorPagePx, tolEndpoint, measurements, excludeId, candidates);
    collectIntersections(cursorPagePx, tolIntersection,
                         measurements, pdfLines, excludeId, candidates);
    collectMidpoints(cursorPagePx, tolMidpoint, measurements, excludeId, candidates);

    if (anchorOrNull) {
        collectPerpendiculars(cursorPagePx, tolPerpendicular, *anchorOrNull,
                              measurements, pdfLines, excludeId, candidates);
    }

    collectOnSegment(cursorPagePx, tolOnSegment, measurements, excludeId, candidates);

    // PDF line candidates (endpoints / midpoints / on-line) — uses base tolerance
    // because PDF lines are auto-detected and slightly noisier than user lines.
    collectPdfLineSnaps(cursorPagePx, tolPagePx, pdfLines, candidates);

    if (candidates.isEmpty()) {
        return SnapResult();
    }

    // Sort by priority (lower enum = higher), then closer distance.
    std::sort(candidates.begin(), candidates.end(),
        [](const SnapCandidate& a, const SnapCandidate& b) {
            if (a.type != b.type) {
                return static_cast<int>(a.type) < static_cast<int>(b.type);
            }
            return a.distance < b.distance;
        });

    const SnapCandidate& best = candidates.first();

    SnapResult result;
    result.snapped = true;
    result.point = best.point;
    result.type = best.type;
    result.measurementId = best.measurementId;
    result.segmentIndex = best.segmentIndex;
    result.distance = best.distance;
    result.segmentA = best.segmentA;
    result.segmentB = best.segmentB;

    return result;
}

QString SnapEngine::snapTypeString(SnapType type)
{
    switch (type) {
        case SnapType::Endpoint:      return "Endpoint";
        case SnapType::PdfEndpoint:   return "PDF Endpoint";
        case SnapType::Intersection:  return "Intersection";
        case SnapType::Midpoint:      return "Midpoint";
        case SnapType::PdfMidpoint:   return "PDF Midpoint";
        case SnapType::Perpendicular: return "Perpendicular";
        case SnapType::OnSegment:     return "On-Segment";
        case SnapType::PdfOnLine:     return "PDF Line";
        default:                      return "None";
    }
}

QString SnapEngine::snapTypeLabel(SnapType type)
{
    // Short labels shown in the on-canvas snap indicator.
    switch (type) {
        case SnapType::Endpoint:      return "E";
        case SnapType::PdfEndpoint:   return "E";
        case SnapType::Intersection:  return "X";
        case SnapType::Midpoint:      return "M";
        case SnapType::PdfMidpoint:   return "M";
        case SnapType::Perpendicular: return QString::fromUtf8("\xe2\x8a\xa5"); // ⊥
        case SnapType::OnSegment:     return "S";
        case SnapType::PdfOnLine:     return "S";
        default:                      return "";
    }
}

void SnapEngine::collectEndpoints(QPointF cursor, double tol,
                                  const QVector<Measurement>& measurements,
                                  int excludeId,
                                  QVector<SnapCandidate>& candidates) const
{
    for (const Measurement& m : measurements) {
        if (m.id() == excludeId) continue;
        
        const QVector<QPointF>& points = m.points();
        for (int i = 0; i < points.size(); ++i) {
            double dist = distance(cursor, points[i]);
            if (dist <= tol) {
                SnapCandidate c;
                c.point = points[i];
                c.type = SnapType::Endpoint;
                c.measurementId = m.id();
                c.segmentIndex = i;
                c.distance = dist;
                
                // For endpoints, set segment to adjacent segment if available
                if (points.size() >= 2) {
                    if (i == 0) {
                        c.segmentA = points[0];
                        c.segmentB = points[1];
                    } else {
                        c.segmentA = points[i - 1];
                        c.segmentB = points[i];
                    }
                }
                
                candidates.append(c);
            }
        }
    }
}

void SnapEngine::collectMidpoints(QPointF cursor, double tol,
                                  const QVector<Measurement>& measurements,
                                  int excludeId,
                                  QVector<SnapCandidate>& candidates) const
{
    for (const Measurement& m : measurements) {
        if (m.id() == excludeId) continue;
        
        const QVector<QPointF>& points = m.points();
        
        // For each segment, compute midpoint
        for (int i = 0; i < points.size() - 1; ++i) {
            QPointF a = points[i];
            QPointF b = points[i + 1];
            QPointF mid((a.x() + b.x()) / 2.0, (a.y() + b.y()) / 2.0);
            
            double dist = distance(cursor, mid);
            if (dist <= tol) {
                SnapCandidate c;
                c.point = mid;
                c.type = SnapType::Midpoint;
                c.measurementId = m.id();
                c.segmentIndex = i;
                c.distance = dist;
                c.segmentA = a;
                c.segmentB = b;
                
                candidates.append(c);
            }
        }
    }
}

void SnapEngine::collectOnSegment(QPointF cursor, double tol,
                                  const QVector<Measurement>& measurements,
                                  int excludeId,
                                  QVector<SnapCandidate>& candidates) const
{
    for (const Measurement& m : measurements) {
        if (m.id() == excludeId) continue;
        
        const QVector<QPointF>& points = m.points();
        
        // For each segment, find nearest point on segment
        for (int i = 0; i < points.size() - 1; ++i) {
            QPointF a = points[i];
            QPointF b = points[i + 1];
            QPointF proj = projectPointOnSegment(cursor, a, b);
            
            double dist = distance(cursor, proj);
            if (dist <= tol) {
                // Don't add if too close to endpoint or midpoint (those take priority)
                double distToA = distance(proj, a);
                double distToB = distance(proj, b);
                QPointF mid((a.x() + b.x()) / 2.0, (a.y() + b.y()) / 2.0);
                double distToMid = distance(proj, mid);
                
                // Skip if projection is essentially at endpoint or midpoint
                double minSnapDist = tol * 0.3; // 30% of tolerance
                if (distToA < minSnapDist || distToB < minSnapDist || distToMid < minSnapDist) {
                    continue;
                }
                
                SnapCandidate c;
                c.point = proj;
                c.type = SnapType::OnSegment;
                c.measurementId = m.id();
                c.segmentIndex = i;
                c.distance = dist;
                c.segmentA = a;
                c.segmentB = b;
                
                candidates.append(c);
            }
        }
    }
}

QPointF SnapEngine::projectPointOnSegment(QPointF p, QPointF a, QPointF b) const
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
        // Degenerate segment (A == B)
        return a;
    }
    
    // Parameter t: projection of AP onto AB, normalized
    double t = (apx * abx + apy * aby) / abLen2;
    
    // Clamp t to [0, 1] to stay on segment
    t = qBound(0.0, t, 1.0);
    
    // Compute projected point
    return QPointF(a.x() + t * abx, a.y() + t * aby);
}

double SnapEngine::distance(QPointF a, QPointF b) const
{
    double dx = b.x() - a.x();
    double dy = b.y() - a.y();
    return std::sqrt(dx * dx + dy * dy);
}

bool SnapEngine::segmentIntersection(QPointF a1, QPointF a2,
                                     QPointF b1, QPointF b2,
                                     QPointF& outPoint) const
{
    // Standard 2D segment-segment intersection. Solves the parametric system
    //   P = a1 + s*(a2-a1) = b1 + t*(b2-b1)
    // and returns true only when 0 <= s,t <= 1 (true crossing inside both
    // segments). Parallel or coincident segments return false — they are not
    // a useful "intersection point" for snap.
    const double rx = a2.x() - a1.x();
    const double ry = a2.y() - a1.y();
    const double sx = b2.x() - b1.x();
    const double sy = b2.y() - b1.y();

    const double denom = rx * sy - ry * sx;
    if (std::abs(denom) < 1e-9) return false;  // parallel / collinear

    const double dx = b1.x() - a1.x();
    const double dy = b1.y() - a1.y();

    const double s = (dx * sy - dy * sx) / denom;
    const double t = (dx * ry - dy * rx) / denom;

    // Tiny epsilon so endpoints-on-segments still count as intersections.
    const double EPS = 1e-6;
    if (s < -EPS || s > 1.0 + EPS) return false;
    if (t < -EPS || t > 1.0 + EPS) return false;

    outPoint = QPointF(a1.x() + s * rx, a1.y() + s * ry);
    return true;
}

void SnapEngine::collectIntersections(QPointF cursor, double tol,
                                      const QVector<Measurement>& measurements,
                                      const QVector<DetectedLine>& pdfLines,
                                      int excludeId,
                                      QVector<SnapCandidate>& candidates) const
{
    // Build a flat list of all candidate segments (PDF + measurements).
    // Each entry: (a, b, measurementId, segmentIndex). For PDF lines the
    // measurementId is -1 and segmentIndex is the PDF line index.
    struct Seg {
        QPointF a, b;
        int measId;
        int segIdx;
    };
    QVector<Seg> segs;
    segs.reserve(pdfLines.size() + measurements.size() * 2);

    // PDF lines
    for (int i = 0; i < pdfLines.size(); ++i) {
        segs.append({pdfLines[i].start, pdfLines[i].end, -1, i});
    }
    // Measurement segments
    for (const Measurement& m : measurements) {
        if (m.id() == excludeId) continue;
        const QVector<QPointF>& pts = m.points();
        for (int i = 0; i + 1 < pts.size(); ++i) {
            segs.append({pts[i], pts[i + 1], m.id(), i});
        }
    }

    // Quick reject: only consider segments whose bounding box is within
    // tolerance of the cursor. Otherwise N^2 over hundreds of PDF lines
    // gets expensive on a real plan sheet.
    auto bboxNear = [&](const Seg& s) {
        const double minX = std::min(s.a.x(), s.b.x()) - tol;
        const double maxX = std::max(s.a.x(), s.b.x()) + tol;
        const double minY = std::min(s.a.y(), s.b.y()) - tol;
        const double maxY = std::max(s.a.y(), s.b.y()) + tol;
        return cursor.x() >= minX && cursor.x() <= maxX
            && cursor.y() >= minY && cursor.y() <= maxY;
    };

    QVector<int> near;
    near.reserve(segs.size());
    for (int i = 0; i < segs.size(); ++i) {
        if (bboxNear(segs[i])) near.append(i);
    }

    // Pairwise intersection among nearby segments.
    QPointF ip;
    for (int i = 0; i < near.size(); ++i) {
        const Seg& s1 = segs[near[i]];
        for (int j = i + 1; j < near.size(); ++j) {
            const Seg& s2 = segs[near[j]];
            // Skip self-segments of the same measurement (already adjacent =
            // shared endpoint, not a real intersection).
            if (s1.measId != -1 && s1.measId == s2.measId) continue;
            if (!segmentIntersection(s1.a, s1.b, s2.a, s2.b, ip)) continue;
            const double d = distance(cursor, ip);
            if (d > tol) continue;

            SnapCandidate c;
            c.point = ip;
            c.type = SnapType::Intersection;
            c.measurementId = (s1.measId != -1) ? s1.measId : s2.measId;
            c.segmentIndex = s1.segIdx;
            c.distance = d;
            c.segmentA = s1.a;
            c.segmentB = s1.b;
            candidates.append(c);
        }
    }
}

void SnapEngine::collectPerpendiculars(QPointF cursor, double tol,
                                       QPointF anchor,
                                       const QVector<Measurement>& measurements,
                                       const QVector<DetectedLine>& pdfLines,
                                       int excludeId,
                                       QVector<SnapCandidate>& candidates) const
{
    // Perpendicular foot from `anchor` onto each segment. The candidate fires
    // only when the cursor is close to that foot — i.e. the user is steering
    // toward "drop a perpendicular here."
    auto considerSeg = [&](QPointF a, QPointF b, int measId, int segIdx) {
        // Foot of perpendicular from anchor onto the line through (a, b).
        const double abx = b.x() - a.x();
        const double aby = b.y() - a.y();
        const double abLen2 = abx * abx + aby * aby;
        if (abLen2 < 1e-10) return;
        const double t = ((anchor.x() - a.x()) * abx + (anchor.y() - a.y()) * aby) / abLen2;
        // Require the foot to land inside the actual segment so we don't
        // claim a perpendicular off the end of a beam.
        if (t < 0.0 || t > 1.0) return;
        const QPointF foot(a.x() + t * abx, a.y() + t * aby);
        const double d = distance(cursor, foot);
        if (d > tol) return;

        SnapCandidate c;
        c.point = foot;
        c.type = SnapType::Perpendicular;
        c.measurementId = measId;
        c.segmentIndex = segIdx;
        c.distance = d;
        c.segmentA = a;
        c.segmentB = b;
        candidates.append(c);
    };

    for (int i = 0; i < pdfLines.size(); ++i) {
        considerSeg(pdfLines[i].start, pdfLines[i].end, -1, i);
    }
    for (const Measurement& m : measurements) {
        if (m.id() == excludeId) continue;
        const QVector<QPointF>& pts = m.points();
        for (int i = 0; i + 1 < pts.size(); ++i) {
            considerSeg(pts[i], pts[i + 1], m.id(), i);
        }
    }
}

void SnapEngine::collectPdfLineSnaps(QPointF cursor, double tol,
                                     const QVector<DetectedLine>& pdfLines,
                                     QVector<SnapCandidate>& candidates) const
{
    for (const DetectedLine& line : pdfLines) {
        QPointF a = line.start;
        QPointF b = line.end;
        
        // 1. Endpoint snaps
        double distToStart = distance(cursor, a);
        if (distToStart <= tol) {
            SnapCandidate c;
            c.point = a;
            c.type = SnapType::PdfEndpoint;
            c.measurementId = -1;  // PDF lines don't have measurement IDs
            c.segmentIndex = 0;
            c.distance = distToStart;
            c.segmentA = a;
            c.segmentB = b;
            candidates.append(c);
        }
        
        double distToEnd = distance(cursor, b);
        if (distToEnd <= tol) {
            SnapCandidate c;
            c.point = b;
            c.type = SnapType::PdfEndpoint;
            c.measurementId = -1;
            c.segmentIndex = 0;
            c.distance = distToEnd;
            c.segmentA = a;
            c.segmentB = b;
            candidates.append(c);
        }
        
        // 2. Midpoint snap
        QPointF mid((a.x() + b.x()) / 2.0, (a.y() + b.y()) / 2.0);
        double distToMid = distance(cursor, mid);
        if (distToMid <= tol) {
            SnapCandidate c;
            c.point = mid;
            c.type = SnapType::PdfMidpoint;
            c.measurementId = -1;
            c.segmentIndex = 0;
            c.distance = distToMid;
            c.segmentA = a;
            c.segmentB = b;
            candidates.append(c);
        }
        
        // 3. On-line snap
        QPointF proj = projectPointOnSegment(cursor, a, b);
        double distToProj = distance(cursor, proj);
        if (distToProj <= tol) {
            // Skip if too close to endpoint or midpoint
            double distProjToA = distance(proj, a);
            double distProjToB = distance(proj, b);
            double distProjToMid = distance(proj, mid);
            double minSnapDist = tol * 0.3;
            
            if (distProjToA >= minSnapDist && distProjToB >= minSnapDist && distProjToMid >= minSnapDist) {
                SnapCandidate c;
                c.point = proj;
                c.type = SnapType::PdfOnLine;
                c.measurementId = -1;
                c.segmentIndex = 0;
                c.distance = distToProj;
                c.segmentA = a;
                c.segmentB = b;
                candidates.append(c);
            }
        }
    }
}

