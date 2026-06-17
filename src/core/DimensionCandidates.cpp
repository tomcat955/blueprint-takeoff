#include "DimensionCandidates.h"
#include <algorithm>
#include <cmath>
#include <QMap>
#include <QPair>

namespace {
    constexpr double PI = 3.14159265358979323846;
}

DimensionCandidateGenerator::DimensionCandidateGenerator()
    : m_radius(250.0)
    , m_topK(15)
    , m_excludedTypes{ LineType::BORDER, LineType::HATCH }
    , m_allowDimLines(false)
{
}

QVector<DimensionCandidate> DimensionCandidateGenerator::generateCandidates(
    const QPointF& dimCenter,
    const QRectF& dimBbox,
    double dimAngle,
    const QVector<PathPrimitive>& paths,
    const QVector<QString>& textTokens,
    const QVector<QRectF>& textBboxes,
    const QVector<double>& textAngles,
    const QVector<int>& tokenIdMapping) const
{
    QVector<DimensionCandidate> candidates;
    candidates.reserve(paths.size() + textTokens.size());
    
    const double radiusSq = m_radius * m_radius;
    int listIndex = 0;
    
    // Process path candidates with path-specific features
    // First pass: collect OBJECT candidates
    // Second pass: if no OBJECT candidates, consider DIMENSION_LINE if allowed
    QVector<DimensionCandidate> pathCandidates;
    QVector<DimensionCandidate> dimLineCandidates;
    
    for (int i = 0; i < paths.size(); ++i) {
        const PathPrimitive& path = paths[i];
        
        // Filter by line type
        if (m_excludedTypes.contains(path.lineType)) {
            continue;  // Skip excluded types (BORDER, HATCH by default)
        }
        
        // Separate DIMENSION_LINE for conditional inclusion
        bool isDimLine = (path.lineType == LineType::DIMENSION_LINE);
        if (isDimLine && !m_allowDimLines) {
            // Will only include if no OBJECT candidates found
            QPointF pathCenter = path.center();
            double dx = pathCenter.x() - dimCenter.x();
            double dy = pathCenter.y() - dimCenter.y();
            double distSq = dx * dx + dy * dy;
            double segDist = distanceToSegment(dimCenter, path.start, path.end);
            
            if (distSq <= radiusSq || segDist <= m_radius) {
                DimensionCandidate c = computePathFeatures(
                    path.id, 0, path, dimCenter, dimBbox, dimAngle);
                dimLineCandidates.append(c);
            }
            continue;
        }
        
        // Also skip EXTENSION_LINE by default (it's annotation, not geometry)
        if (path.lineType == LineType::EXTENSION_LINE) {
            continue;
        }
        
        QPointF pathCenter = path.center();
        
        // Quick distance check (use segment center or closest point)
        double dx = pathCenter.x() - dimCenter.x();
        double dy = pathCenter.y() - dimCenter.y();
        double distSq = dx * dx + dy * dy;
        
        // Also check if dim center is close to the segment itself
        double segDist = distanceToSegment(dimCenter, path.start, path.end);
        
        if (distSq <= radiusSq || segDist <= m_radius) {
            DimensionCandidate c = computePathFeatures(
                path.id, listIndex++, path,
                dimCenter, dimBbox, dimAngle);
            pathCandidates.append(c);
        }
    }
    
    // Add path candidates to main list
    candidates.append(pathCandidates);
    
    // If no OBJECT path candidates and dimLines are conditionally allowed, include them
    if (pathCandidates.isEmpty() && !dimLineCandidates.isEmpty()) {
        for (auto& c : dimLineCandidates) {
            c.list_index = listIndex++;
        }
        candidates.append(dimLineCandidates);
    }
    
    // Process text candidates
    int textCount = qMin(textTokens.size(), qMin(textBboxes.size(), textAngles.size()));
    for (int i = 0; i < textCount; ++i) {
        const QRectF& bbox = textBboxes[i];
        QPointF textCenter = bbox.center();
        
        // Quick distance check
        double dx = textCenter.x() - dimCenter.x();
        double dy = textCenter.y() - dimCenter.y();
        double distSq = dx * dx + dy * dy;
        
        if (distSq <= radiusSq) {
            double angle = textAngles[i];
            bool hasOrientation = std::abs(angle) > 0.01;  // Non-zero angle
            
            // Get original token ID from mapping, or use local index if no mapping
            int tokenId = (i < tokenIdMapping.size()) ? tokenIdMapping[i] : i;
            
            DimensionCandidate c = computeFeatures(
                "text", tokenId, listIndex++, textTokens[i], bbox, angle,
                hasOrientation,
                dimCenter, dimBbox, dimAngle);
            candidates.append(c);
        }
    }
    
    // Sort by distance (closest first)
    std::sort(candidates.begin(), candidates.end(),
        [](const DimensionCandidate& a, const DimensionCandidate& b) {
            return a.distance_center < b.distance_center;
        });
    
    // Reassign list_index after sorting
    for (int i = 0; i < candidates.size(); ++i) {
        candidates[i].list_index = i;
    }
    
    // Limit to topK
    if (candidates.size() > m_topK) {
        candidates.resize(m_topK);
    }
    
    return candidates;
}

DimensionCandidate DimensionCandidateGenerator::computeFeatures(
    const QString& type,
    int tokenId,
    int listIndex,
    const QString& text,
    const QRectF& candidateBbox,
    double candidateAngle,
    bool hasOrientation,
    const QPointF& dimCenter,
    const QRectF& dimBbox,
    double dimAngle) const
{
    DimensionCandidate c;
    c.type = type;
    c.token_id = tokenId;
    c.list_index = listIndex;
    c.text = text;
    c.bbox = candidateBbox;
    c.candidate_angle = candidateAngle;
    c.has_orientation = hasOrientation;
    c.ml_score = 0.0;
    
    // Compute center-to-center distance
    QPointF candidateCenter = candidateBbox.center();
    c.dx = candidateCenter.x() - dimCenter.x();
    c.dy = candidateCenter.y() - dimCenter.y();
    c.distance_center = std::sqrt(c.dx * c.dx + c.dy * c.dy);
    
    // Compute bbox overlap
    c.bbox_overlap = calculateOverlap(dimBbox, candidateBbox);
    
    // Compute distance to nearest edge
    c.nearest_edge_dist = distanceToNearestEdge(dimCenter, candidateBbox);
    
    // Compute angle difference if candidate has orientation
    if (hasOrientation) {
        c.angle_diff = normalizeAngleDiff(dimAngle, candidateAngle);
    }
    
    return c;
}

double DimensionCandidateGenerator::distanceToNearestEdge(
    const QPointF& point, const QRectF& rect) const
{
    // If point is inside rect, distance is 0
    if (rect.contains(point)) {
        return 0.0;
    }
    
    // Clamp point to rect bounds
    double clampedX = qBound(rect.left(), point.x(), rect.right());
    double clampedY = qBound(rect.top(), point.y(), rect.bottom());
    
    // Distance from point to clamped point
    double dx = point.x() - clampedX;
    double dy = point.y() - clampedY;
    
    return std::sqrt(dx * dx + dy * dy);
}

double DimensionCandidateGenerator::calculateOverlap(
    const QRectF& a, const QRectF& b) const
{
    QRectF intersection = a.intersected(b);
    
    if (intersection.isEmpty()) {
        return 0.0;
    }
    
    double intersectionArea = intersection.width() * intersection.height();
    double areaA = a.width() * a.height();
    double areaB = b.width() * b.height();
    double minArea = qMin(areaA, areaB);
    
    if (minArea <= 0.0) {
        return 0.0;
    }
    
    return intersectionArea / minArea;
}

double DimensionCandidateGenerator::normalizeAngleDiff(double a1, double a2) const
{
    double diff = a1 - a2;
    
    // Normalize to [-π, π]
    while (diff > PI) diff -= 2.0 * PI;
    while (diff < -PI) diff += 2.0 * PI;
    
    return diff;
}

double DimensionCandidateGenerator::distanceToSegment(
    const QPointF& point, const QPointF& p1, const QPointF& p2) const
{
    // Vector from p1 to p2
    double segX = p2.x() - p1.x();
    double segY = p2.y() - p1.y();
    
    // Vector from p1 to point
    double ptX = point.x() - p1.x();
    double ptY = point.y() - p1.y();
    
    // Segment length squared
    double segLenSq = segX * segX + segY * segY;
    
    if (segLenSq < 1e-10) {
        // Degenerate segment (p1 == p2)
        return std::sqrt(ptX * ptX + ptY * ptY);
    }
    
    // Project point onto line, clamped to segment
    double t = qBound(0.0, (ptX * segX + ptY * segY) / segLenSq, 1.0);
    
    // Closest point on segment
    double closestX = p1.x() + t * segX;
    double closestY = p1.y() + t * segY;
    
    // Distance to closest point
    double dx = point.x() - closestX;
    double dy = point.y() - closestY;
    
    return std::sqrt(dx * dx + dy * dy);
}

double DimensionCandidateGenerator::distanceToNearestEndpoint(
    const QPointF& point, const QPointF& p1, const QPointF& p2) const
{
    double d1 = std::sqrt((point.x() - p1.x()) * (point.x() - p1.x()) +
                          (point.y() - p1.y()) * (point.y() - p1.y()));
    double d2 = std::sqrt((point.x() - p2.x()) * (point.x() - p2.x()) +
                          (point.y() - p2.y()) * (point.y() - p2.y()));
    return qMin(d1, d2);
}

DimensionCandidate DimensionCandidateGenerator::computePathFeatures(
    int pathId,
    int listIndex,
    const PathPrimitive& path,
    const QPointF& dimCenter,
    const QRectF& dimBbox,
    double dimAngle) const
{
    DimensionCandidate c;
    c.type = "path";
    c.token_id = pathId;
    c.list_index = listIndex;
    c.text = QString();  // Paths have no text
    c.bbox = path.bbox;
    c.p1 = path.start;
    c.p2 = path.end;
    c.segment_length = path.length;
    c.candidate_angle = path.angle;
    c.has_orientation = true;  // Paths always have orientation
    c.ml_score = 0.0;
    
    // Line classification info
    c.line_type = path.lineType;
    c.line_confidence = path.lineConfidence;
    
    // Compute center-to-center distance
    QPointF pathCenter = path.center();
    c.dx = pathCenter.x() - dimCenter.x();
    c.dy = pathCenter.y() - dimCenter.y();
    c.distance_center = std::sqrt(c.dx * c.dx + c.dy * c.dy);
    
    // Compute bbox overlap
    c.bbox_overlap = calculateOverlap(dimBbox, path.bbox);
    
    // Compute distance to nearest bbox edge
    c.nearest_edge_dist = distanceToNearestEdge(dimCenter, path.bbox);
    
    // Path-specific features
    c.distance_to_segment = distanceToSegment(dimCenter, path.start, path.end);
    c.nearest_endpoint_dist = distanceToNearestEndpoint(dimCenter, path.start, path.end);
    
    // Angle difference (always computed for paths)
    c.angle_diff = normalizeAngleDiff(dimAngle, path.angle);
    
    return c;
}

// =============================================================================
// LineClassifier Implementation
// =============================================================================

LineClassifier::LineClassifier()
    : m_pageWidth(0)
    , m_pageHeight(0)
{
}

void LineClassifier::setPageSize(double width, double height)
{
    m_pageWidth = width;
    m_pageHeight = height;
}

void LineClassifier::setDimensionTokens(const QVector<QRectF>& dimBboxes,
                                        const QVector<double>& dimAngles)
{
    m_dimBboxes = dimBboxes;
    m_dimAngles = dimAngles;
}

void LineClassifier::setTextTokens(const QVector<QRectF>& textBboxes)
{
    m_textBboxes = textBboxes;
}

void LineClassifier::classify(PathPrimitive& path) const
{
    // Check BORDER first (highest priority - near page edges and long)
    if (classifyAsBorder(path)) return;
    
    // Check DIMENSION/EXTENSION lines (near dimension tokens)
    if (classifyAsDimensionOrExtension(path)) return;
    
    // Check LEADER (short angled line ending near text)
    if (classifyAsLeader(path)) return;
    
    // Default to OBJECT (geometry we want to link dimensions to)
    path.lineType = LineType::OBJECT;
    path.lineConfidence = 0.5;  // Medium confidence for default classification
}

void LineClassifier::classifyAll(QVector<PathPrimitive>& paths) const
{
    // First pass: individual classification
    for (auto& path : paths) {
        classify(path);
    }
    
    // Second pass: detect hatch patterns (overrides OBJECT if pattern found)
    classifyHatchPatterns(paths);
}

bool LineClassifier::classifyAsBorder(PathPrimitive& path) const
{
    if (m_pageWidth <= 0 || m_pageHeight <= 0) {
        return false;  // No page size set
    }
    
    const double margin = m_params.borderMarginPx;
    
    // Check if both endpoints are near the same edge
    bool startNearLeft = path.start.x() < margin;
    bool endNearLeft = path.end.x() < margin;
    bool startNearRight = path.start.x() > m_pageWidth - margin;
    bool endNearRight = path.end.x() > m_pageWidth - margin;
    bool startNearTop = path.start.y() < margin;
    bool endNearTop = path.end.y() < margin;
    bool startNearBottom = path.start.y() > m_pageHeight - margin;
    bool endNearBottom = path.end.y() > m_pageHeight - margin;
    
    bool nearLeftEdge = startNearLeft && endNearLeft;
    bool nearRightEdge = startNearRight && endNearRight;
    bool nearTopEdge = startNearTop && endNearTop;
    bool nearBottomEdge = startNearBottom && endNearBottom;
    
    if (!nearLeftEdge && !nearRightEdge && !nearTopEdge && !nearBottomEdge) {
        return false;
    }
    
    // Check if long enough relative to page dimension
    double minLength;
    if (nearLeftEdge || nearRightEdge) {
        // Vertical edge - compare to page height
        minLength = m_pageHeight * m_params.borderMinLengthRatio;
    } else {
        // Horizontal edge - compare to page width
        minLength = m_pageWidth * m_params.borderMinLengthRatio;
    }
    
    if (path.length >= minLength) {
        path.lineType = LineType::BORDER;
        path.lineConfidence = 0.9;  // High confidence for border
        return true;
    }
    
    return false;
}

bool LineClassifier::classifyAsDimensionOrExtension(PathPrimitive& path) const
{
    if (m_dimBboxes.isEmpty()) {
        return false;  // No dimension tokens to compare against
    }
    
    // Find nearby dimension tokens
    for (int i = 0; i < m_dimBboxes.size(); ++i) {
        const QRectF& dimBbox = m_dimBboxes[i];
        double dimAngle = (i < m_dimAngles.size()) ? m_dimAngles[i] : 0.0;
        
        // Check distance from path center to dim bbox
        QPointF pathCenter = path.center();
        double dist = distanceToRect(pathCenter, dimBbox);
        
        if (dist > m_params.dimProximityPx) {
            continue;  // Too far from this dimension
        }
        
        // Normalize path angle to [0, π) for comparison
        double pathAngleNorm = normalizeAngle(path.angle);
        double dimAngleNorm = normalizeAngle(dimAngle);
        
        // Check angle alignment
        double angleDiff = std::abs(pathAngleNorm - dimAngleNorm);
        // Also check 180° flip (parallel lines)
        if (angleDiff > PI / 2) angleDiff = PI - angleDiff;
        
        double perpDiff = std::abs(angleDiff - PI / 2);
        
        if (angleDiff < m_params.angleToleranceRad) {
            // Parallel to dimension - likely DIMENSION_LINE
            // Additional check: is it close to the dimension's centerline?
            QPointF dimCenter = dimBbox.center();
            double perpDist = perpendicularDistance(dimCenter, path.start, path.end);
            
            // If perpendicular distance is small relative to dim height, it's the dim line
            if (perpDist < dimBbox.height() * 2.5) {
                path.lineType = LineType::DIMENSION_LINE;
                path.lineConfidence = 0.8;
                return true;
            }
        } else if (perpDiff < m_params.angleToleranceRad) {
            // Perpendicular to dimension - likely EXTENSION_LINE
            path.lineType = LineType::EXTENSION_LINE;
            path.lineConfidence = 0.75;
            return true;
        }
    }
    
    return false;
}

bool LineClassifier::classifyAsLeader(PathPrimitive& path) const
{
    // Leaders are short lines at an angle (typically 30-60°)
    if (path.length > m_params.leaderMaxLengthPx) {
        return false;  // Too long for a leader
    }
    
    // Check angle (typically 30-60 degrees from horizontal)
    double absAngle = std::abs(normalizeAngle(path.angle));
    // Normalize to first quadrant for angle check
    if (absAngle > PI / 2) absAngle = PI - absAngle;
    
    if (absAngle < m_params.leaderAngleMinRad || 
        absAngle > m_params.leaderAngleMaxRad) {
        return false;  // Not in typical leader angle range
    }
    
    // Check if either endpoint is near a text token
    for (const QRectF& textBbox : m_textBboxes) {
        double d1 = distanceToRect(path.start, textBbox);
        double d2 = distanceToRect(path.end, textBbox);
        
        if (d1 < m_params.leaderTextProximityPx || 
            d2 < m_params.leaderTextProximityPx) {
            path.lineType = LineType::LEADER;
            path.lineConfidence = 0.7;
            return true;
        }
    }
    
    return false;
}

void LineClassifier::classifyHatchPatterns(QVector<PathPrimitive>& paths) const
{
    // Group lines by angle (within tolerance)
    // For each angle group, find dense parallel clusters
    // Mark as HATCH if density exceeds threshold
    
    if (paths.size() < m_params.hatchMinCount) {
        return;  // Not enough lines for hatch pattern
    }
    
    // Build angle buckets (bucket by ~5° increments)
    const double bucketSize = 0.087;  // ~5 degrees in radians
    QMap<int, QVector<int>> angleBuckets;
    
    for (int i = 0; i < paths.size(); ++i) {
        if (paths[i].lineType != LineType::OBJECT && 
            paths[i].lineType != LineType::UNKNOWN) {
            continue;  // Already classified as something else
        }
        
        double angle = normalizeAngle(paths[i].angle);
        int bucket = static_cast<int>(angle / bucketSize);
        angleBuckets[bucket].append(i);
    }
    
    // For each bucket with enough lines, check for parallel clustering
    for (auto it = angleBuckets.begin(); it != angleBuckets.end(); ++it) {
        const QVector<int>& indices = it.value();
        
        if (indices.size() < static_cast<int>(m_params.hatchMinCount)) {
            continue;  // Not enough parallel lines
        }
        
        // Check spacing between lines
        // Sort by perpendicular position
        QVector<QPair<double, int>> perpPositions;
        for (int idx : indices) {
            const PathPrimitive& p = paths[idx];
            // Use the line's midpoint perpendicular to the line direction
            double perpPos = p.start.x() * std::sin(p.angle) - 
                            p.start.y() * std::cos(p.angle);
            perpPositions.append({perpPos, idx});
        }
        
        std::sort(perpPositions.begin(), perpPositions.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });
        
        // Check for regular spacing (hatch pattern characteristic)
        int regularSpacingCount = 0;
        for (int i = 1; i < perpPositions.size(); ++i) {
            double spacing = perpPositions[i].first - perpPositions[i-1].first;
            if (spacing > 0 && spacing < m_params.hatchMaxSpacingPx) {
                regularSpacingCount++;
            }
        }
        
        // If most adjacent pairs have regular spacing, classify as hatch
        if (regularSpacingCount >= static_cast<int>(m_params.hatchMinCount) - 1) {
            for (const auto& pair : perpPositions) {
                paths[pair.second].lineType = LineType::HATCH;
                paths[pair.second].lineConfidence = 0.85;
            }
        }
    }
}

double LineClassifier::distanceToRect(const QPointF& pt, const QRectF& rect) const
{
    if (rect.contains(pt)) {
        return 0.0;
    }
    
    double clampedX = qBound(rect.left(), pt.x(), rect.right());
    double clampedY = qBound(rect.top(), pt.y(), rect.bottom());
    
    double dx = pt.x() - clampedX;
    double dy = pt.y() - clampedY;
    
    return std::sqrt(dx * dx + dy * dy);
}

double LineClassifier::normalizeAngle(double angle) const
{
    // Normalize to [0, π) - we treat opposite directions as same orientation
    while (angle < 0) angle += PI;
    while (angle >= PI) angle -= PI;
    return angle;
}

double LineClassifier::perpendicularDistance(const QPointF& pt, 
                                              const QPointF& p1, 
                                              const QPointF& p2) const
{
    // Distance from point to infinite line defined by p1-p2
    double dx = p2.x() - p1.x();
    double dy = p2.y() - p1.y();
    double len = std::sqrt(dx * dx + dy * dy);
    
    if (len < 1e-10) {
        // Degenerate line
        return std::sqrt((pt.x() - p1.x()) * (pt.x() - p1.x()) + 
                        (pt.y() - p1.y()) * (pt.y() - p1.y()));
    }
    
    // Cross product gives signed area of parallelogram
    double cross = (pt.x() - p1.x()) * dy - (pt.y() - p1.y()) * dx;
    
    return std::abs(cross) / len;
}

