#include "VectorDimensionDetector.h"
#include <QtMath>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <algorithm>
#include <cmath>

// DimensionSystem implementation
QRectF DimensionSystem::bbox() const {
    QRectF rect;
    
    // Include dimension line
    rect = rect.united(QRectF(dimensionLine.p1(), dimensionLine.p2()).normalized());
    
    // Include extension lines
    if (!extensionLine1.isNull()) {
        rect = rect.united(QRectF(extensionLine1.p1(), extensionLine1.p2()).normalized());
    }
    if (!extensionLine2.isNull()) {
        rect = rect.united(QRectF(extensionLine2.p1(), extensionLine2.p2()).normalized());
    }
    
    // Include arrowheads
    for (const auto& arrow : arrowheads) {
        rect = rect.united(QRectF(arrow.p1(), arrow.p2()).normalized());
    }
    
    return rect;
}

QPointF DimensionSystem::center() const {
    return bbox().center();
}

QString DimensionSystem::orientationBucket() const {
    // Classify based on angle: H = horizontal, V = vertical, D = diagonal
    // Angle is in radians, normalized to [0, π)
    const double angleThreshold = 0.3;  // ~17 degrees
    double normalizedAngle = angle;
    while (normalizedAngle < 0) normalizedAngle += M_PI;
    while (normalizedAngle >= M_PI) normalizedAngle -= M_PI;
    
    if (normalizedAngle < angleThreshold || normalizedAngle > (M_PI - angleThreshold)) {
        return "H";  // Horizontal
    } else if (std::abs(normalizedAngle - M_PI / 2) < angleThreshold) {
        return "V";  // Vertical
    } else {
        return "D";  // Diagonal
    }
}

QString DimensionSystem::computeVectorDimId() const {
    // Build geometry string for hashing
    // Format: "p<pageIndex>|dim(<p1x>,<p1y>)-(<p2x>,<p2y>)|ext1(...)|ext2(...)|<orient>"
    // Coordinates rounded to 1px for stability
    
    auto roundPt = [](const QPointF& pt) -> QString {
        return QString("(%1,%2)")
            .arg(qRound(pt.x()))
            .arg(qRound(pt.y()));
    };
    
    QString geomStr = QString("p%1|dim%2-%3")
        .arg(pageIndex)
        .arg(roundPt(dimensionLine.p1()))
        .arg(roundPt(dimensionLine.p2()));
    
    if (!extensionLine1.isNull()) {
        geomStr += QString("|ext1%1-%2")
            .arg(roundPt(extensionLine1.p1()))
            .arg(roundPt(extensionLine1.p2()));
    }
    
    if (!extensionLine2.isNull()) {
        geomStr += QString("|ext2%1-%2")
            .arg(roundPt(extensionLine2.p1()))
            .arg(roundPt(extensionLine2.p2()));
    }
    
    geomStr += QString("|%1").arg(orientationBucket());
    
    // Compute SHA1 hash
    QByteArray hash = QCryptographicHash::hash(
        geomStr.toUtf8(), 
        QCryptographicHash::Sha1);
    
    return QString(hash.toHex());
}

// =============================================================================
// VectorDimensionLabelManager implementation
// =============================================================================

int VectorDimensionLabelManager::loadLabels(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return 0;
    }
    
    m_labels.clear();
    QTextStream in(&file);
    int count = 0;
    
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;
        
        // Parse JSON line
        QJsonParseError error;
        QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &error);
        if (error.error != QJsonParseError::NoError || !doc.isObject()) {
            continue;
        }
        
        QJsonObject obj = doc.object();
        VectorDimensionLabel label;
        label.pdfPath = obj["pdf_path"].toString();
        label.pageIndex = obj["page_index"].toInt();
        label.vectorDimId = obj["vector_dim_id"].toString();
        label.inferredInches = obj["inferred_inches"].toDouble();
        label.confidence = obj["confidence"].toDouble();
        label.approve = obj["approve"].toBool();
        label.timestamp = obj["timestamp"].toString();
        
        m_labels.append(label);
        count++;
    }
    
    file.close();
    return count;
}

bool VectorDimensionLabelManager::appendLabel(const QString& filePath, 
                                              const VectorDimensionLabel& label) {
    QFile file(filePath);
    if (!file.open(QIODevice::Append | QIODevice::Text)) {
        return false;
    }
    
    // Build JSON object
    QJsonObject obj;
    obj["pdf_path"] = label.pdfPath;
    obj["page_index"] = label.pageIndex;
    obj["vector_dim_id"] = label.vectorDimId;
    obj["inferred_inches"] = label.inferredInches;
    obj["confidence"] = label.confidence;
    obj["approve"] = label.approve;
    obj["timestamp"] = label.timestamp;
    
    QJsonDocument doc(obj);
    QTextStream out(&file);
    out << doc.toJson(QJsonDocument::Compact) << "\n";
    
    file.close();
    return true;
}

const VectorDimensionLabel* VectorDimensionLabelManager::findLabel(
    const QString& pdfPath, int pageIndex, const QString& vectorDimId) const 
{
    // Search in reverse order to get the most recent label for duplicates
    for (int i = m_labels.size() - 1; i >= 0; --i) {
        const VectorDimensionLabel& label = m_labels[i];
        if (label.pageIndex == pageIndex && 
            label.vectorDimId == vectorDimId &&
            label.pdfPath == pdfPath) {
            return &label;
        }
    }
    return nullptr;
}

int VectorDimensionLabelManager::applyLabels(QVector<DimensionSystem>& systems,
                                             const QString& pdfPath) const 
{
    int applied = 0;
    
    for (DimensionSystem& sys : systems) {
        const VectorDimensionLabel* label = findLabel(pdfPath, sys.pageIndex, sys.vectorDimId);
        if (label) {
            sys.manualOverride = true;
            sys.approved = label->approve;
            sys.rejected = !label->approve;
            applied++;
        }
    }
    
    return applied;
}

int VectorDimensionLabelManager::applyLabels(QVector<VectorMeasurement>& measurements,
                                             const QString& pdfPath) const 
{
    int applied = 0;
    
    for (VectorMeasurement& m : measurements) {
        const VectorDimensionLabel* label = findLabel(pdfPath, m.pageIndex, m.vectorDimId);
        if (label) {
            m.manualOverride = true;
            
            // Preserve original values
            m.vectorInferredInches = m.lengthInches;
            m.vectorInferenceConfidence = m.inferenceConfidence;
            
            if (label->approve) {
                m.needsReview = false;
                m.confirmed = true;
                m.source = "manual";
                m.inferenceConfidence = 1.0;  // Override confidence
                m.rejected = false;
            } else {
                m.rejected = true;
                m.needsReview = true;
            }
            
            applied++;
        }
    }
    
    return applied;
}

// VectorMeasurement implementation
QJsonObject VectorMeasurement::toJson() const {
    QJsonObject json;
    json["id"] = id;
    json["page_index"] = pageIndex;
    json["page_id"] = pageId;
    json["source"] = source;
    json["inferred"] = inferred;
    
    // Geometry
    QJsonObject geometry;
    geometry["p1_x"] = p1.x();
    geometry["p1_y"] = p1.y();
    geometry["p2_x"] = p2.x();
    geometry["p2_y"] = p2.y();
    geometry["length_pixels"] = lengthPixels;
    geometry["length_inches"] = lengthInches;
    json["geometry"] = geometry;
    
    // Classification
    json["dimension_type"] = inferredDimTypeToString(dimType);
    json["category"] = category;
    
    // Confidence
    QJsonObject confidence;
    confidence["inference_confidence"] = inferenceConfidence;
    confidence["anchor_quality"] = anchorQuality;
    json["confidence"] = confidence;
    
    // Review status
    json["needs_review"] = needsReview;
    json["confirmed"] = confirmed;
    json["dimension_system_id"] = dimensionSystemId;
    
    return json;
}

VectorMeasurement VectorMeasurement::fromJson(const QJsonObject& json) {
    VectorMeasurement m;
    m.id = json["id"].toInt(-1);
    m.pageIndex = json["page_index"].toInt(0);
    m.pageId = json["page_id"].toString();
    m.source = json["source"].toString("vector_inferred");
    m.inferred = json["inferred"].toBool(true);
    
    QJsonObject geometry = json["geometry"].toObject();
    m.p1 = QPointF(geometry["p1_x"].toDouble(), geometry["p1_y"].toDouble());
    m.p2 = QPointF(geometry["p2_x"].toDouble(), geometry["p2_y"].toDouble());
    m.lengthPixels = geometry["length_pixels"].toDouble();
    m.lengthInches = geometry["length_inches"].toDouble();
    
    QString typeStr = json["dimension_type"].toString("LENGTH");
    if (typeStr == "HEIGHT") m.dimType = InferredDimensionType::HEIGHT;
    else if (typeStr == "SPACING") m.dimType = InferredDimensionType::SPACING;
    else m.dimType = InferredDimensionType::LENGTH;
    
    m.category = json["category"].toString();
    
    QJsonObject confidence = json["confidence"].toObject();
    m.inferenceConfidence = confidence["inference_confidence"].toDouble();
    m.anchorQuality = confidence["anchor_quality"].toDouble();
    
    m.needsReview = json["needs_review"].toBool(true);
    m.confirmed = json["confirmed"].toBool(false);
    m.dimensionSystemId = json["dimension_system_id"].toInt(-1);
    
    return m;
}

// VectorDimensionDetector implementation
VectorDimensionDetector::VectorDimensionDetector()
    : m_pixelsPerInch(1.0)
{
}

QVector<DimensionSystem> VectorDimensionDetector::detectDimensionSystems(
    const QVector<PathPrimitive>& paths, int pageIndex)
{
    QVector<DimensionSystem> systems;
    
    // Reset stats
    m_lastStats = DetectionStats();
    m_lastStats.totalPaths = paths.size();
    
    // Separate paths by line type
    QVector<PathPrimitive> dimensionLines;
    QVector<PathPrimitive> extensionLines;
    QVector<PathPrimitive> otherPaths;
    
    for (const auto& path : paths) {
        if (path.lineType == LineType::DIMENSION_LINE) {
            dimensionLines.append(path);
            m_lastStats.dimensionLines++;
        } else if (path.lineType == LineType::EXTENSION_LINE) {
            extensionLines.append(path);
            m_lastStats.extensionLines++;
        } else {
            // For unclassified paths, check if they could be dimension/extension lines
            if (path.length >= m_params.dimLineMinLength && path.isHorizontal) {
                dimensionLines.append(path);
                m_lastStats.dimensionLines++;
            } else if (path.length >= m_params.extLineMinLength && path.isVertical) {
                extensionLines.append(path);
                m_lastStats.extensionLines++;
            } else {
                otherPaths.append(path);
            }
        }
    }
    
    // For each dimension line, try to form a complete system
    int systemId = 0;
    for (const auto& dimPath : dimensionLines) {
        QLineF dimLine(dimPath.start, dimPath.end);
        double dimAngle = normalizeAngle(dimPath.angle);
        
        // Find extension line pairs
        auto extPairs = findExtensionLinePairs(dimPath, extensionLines);
        
        for (const auto& pair : extPairs) {
            DimensionSystem system;
            system.id = systemId++;
            system.pageIndex = pageIndex;
            system.dimensionLine = dimLine;
            system.extensionLine1 = QLineF(pair.first->start, pair.first->end);
            system.extensionLine2 = QLineF(pair.second->start, pair.second->end);
            system.angle = dimAngle;
            system.isHorizontal = dimPath.isHorizontal;
            system.isVertical = dimPath.isVertical;
            
            // Track source paths
            system.pathIds.append(dimPath.id);
            system.pathIds.append(pair.first->id);
            system.pathIds.append(pair.second->id);
            
            // Find arrowheads
            QVector<const PathPrimitive*> arrows = findArrowheads(dimPath, otherPaths);
            for (const auto* arrow : arrows) {
                system.arrowheads.append(QLineF(arrow->start, arrow->end));
                system.pathIds.append(arrow->id);
            }
            m_lastStats.arrowheadCandidates += arrows.size();
            
            // Compute span
            system.spanPixels = computeSpan(system.extensionLine1, system.extensionLine2, dimAngle);
            
            // Skip if span is too small
            if (system.spanPixels < m_params.minSpanPixels) {
                continue;
            }
            
            // Convert to inches
            if (isCalibrated()) {
                system.spanInches = system.spanPixels / m_pixelsPerInch;
            }
            
            // Classify type
            system.type = classifyType(system);
            
            // Compute confidence
            system.confidence = computeConfidence(system);
            
            // Compute stable ID after all geometry is set
            system.vectorDimId = system.computeVectorDimId();
            
            // Only add if confidence meets threshold
            if (system.confidence >= m_params.minConfidence) {
                systems.append(system);
            }
        }
    }
    
    m_lastStats.systemsDetected = systems.size();
    return systems;
}

QVector<QPair<const PathPrimitive*, const PathPrimitive*>> 
VectorDimensionDetector::findExtensionLinePairs(
    const PathPrimitive& dimLine,
    const QVector<PathPrimitive>& extensionLines)
{
    QVector<QPair<const PathPrimitive*, const PathPrimitive*>> pairs;
    
    double dimAngle = normalizeAngle(dimLine.angle);
    QLineF dimLineGeom(dimLine.start, dimLine.end);
    
    // Find extension lines that are perpendicular to the dimension line
    // and close to its endpoints
    QVector<const PathPrimitive*> nearStart;
    QVector<const PathPrimitive*> nearEnd;
    
    for (const auto& ext : extensionLines) {
        double extAngle = normalizeAngle(ext.angle);
        
        // Check if perpendicular to dimension line
        if (!arePerpendicular(dimAngle, extAngle, m_params.dimLinePerpendicularTol)) {
            continue;
        }
        
        // Check proximity to dimension line endpoints
        double distToStart = std::min(
            distanceToSegment(dimLine.start, QLineF(ext.start, ext.end)),
            std::min(QLineF(dimLine.start, ext.start).length(),
                     QLineF(dimLine.start, ext.end).length()));
        double distToEnd = std::min(
            distanceToSegment(dimLine.end, QLineF(ext.start, ext.end)),
            std::min(QLineF(dimLine.end, ext.start).length(),
                     QLineF(dimLine.end, ext.end).length()));
        
        if (distToStart < m_params.extLineMaxGap) {
            nearStart.append(&ext);
        }
        if (distToEnd < m_params.extLineMaxGap) {
            nearEnd.append(&ext);
        }
    }
    
    // Form pairs from nearStart x nearEnd
    for (const auto* ext1 : nearStart) {
        for (const auto* ext2 : nearEnd) {
            if (ext1 != ext2) {
                // Check that extension lines are roughly parallel
                double angle1 = normalizeAngle(ext1->angle);
                double angle2 = normalizeAngle(ext2->angle);
                if (areParallel(angle1, angle2, m_params.extLineMaxAngleDiff)) {
                    pairs.append(qMakePair(ext1, ext2));
                }
            }
        }
    }
    
    return pairs;
}

QVector<const PathPrimitive*> VectorDimensionDetector::findArrowheads(
    const PathPrimitive& dimLine,
    const QVector<PathPrimitive>& allPaths)
{
    QVector<const PathPrimitive*> arrows;
    
    double dimAngle = normalizeAngle(dimLine.angle);
    
    for (const auto& path : allPaths) {
        // Arrowheads are short
        if (path.length > m_params.arrowMaxLength) {
            continue;
        }
        
        // Check if near dimension line endpoint
        double distToStart = std::min(
            QLineF(dimLine.start, path.start).length(),
            QLineF(dimLine.start, path.end).length());
        double distToEnd = std::min(
            QLineF(dimLine.end, path.start).length(),
            QLineF(dimLine.end, path.end).length());
        
        if (distToStart > m_params.arrowProximity && 
            distToEnd > m_params.arrowProximity) {
            continue;
        }
        
        // Check angle: arrowheads are at an angle to the dimension line
        double pathAngle = normalizeAngle(path.angle);
        double angleDiff = std::abs(pathAngle - dimAngle);
        if (angleDiff > M_PI / 2) {
            angleDiff = M_PI - angleDiff;
        }
        
        if (angleDiff >= m_params.arrowMinAngle && 
            angleDiff <= m_params.arrowMaxAngle) {
            arrows.append(&path);
        }
    }
    
    return arrows;
}

double VectorDimensionDetector::computeSpan(
    const QLineF& ext1, const QLineF& ext2, double dimAngle)
{
    // Project extension lines onto a perpendicular to the dimension angle
    // The span is the distance between the projection points
    
    // Use the midpoints of extension lines
    QPointF mid1 = ext1.center();
    QPointF mid2 = ext2.center();
    
    // Project onto dimension line direction
    double dx = mid2.x() - mid1.x();
    double dy = mid2.y() - mid1.y();
    
    // Distance along dimension line direction
    double cosA = std::cos(dimAngle);
    double sinA = std::sin(dimAngle);
    double span = std::abs(dx * cosA + dy * sinA);
    
    return span;
}

double VectorDimensionDetector::computeConfidence(const DimensionSystem& system) {
    double confidence = 0.0;
    
    // Base confidence from having all components
    double hasExtLines = (!system.extensionLine1.isNull() && 
                          !system.extensionLine2.isNull()) ? 0.3 : 0.0;
    double hasArrows = (system.arrowheads.size() >= 2) ? 0.2 : 
                       (system.arrowheads.size() == 1) ? 0.1 : 0.0;
    
    confidence += hasExtLines + hasArrows;
    
    // Arrow symmetry: both ends should have similar arrowheads
    double arrowSymmetryScore = 0.0;
    if (system.arrowheads.size() >= 2) {
        // Check that arrows are at opposite ends
        QPointF dimStart = system.dimensionLine.p1();
        QPointF dimEnd = system.dimensionLine.p2();
        
        bool hasArrowAtStart = false;
        bool hasArrowAtEnd = false;
        
        for (const auto& arrow : system.arrowheads) {
            QPointF arrowMid = arrow.center();
            double distToStart = QLineF(arrowMid, dimStart).length();
            double distToEnd = QLineF(arrowMid, dimEnd).length();
            
            if (distToStart < m_params.arrowProximity) hasArrowAtStart = true;
            if (distToEnd < m_params.arrowProximity) hasArrowAtEnd = true;
        }
        
        arrowSymmetryScore = (hasArrowAtStart && hasArrowAtEnd) ? 1.0 : 0.5;
        confidence += 0.2 * arrowSymmetryScore;
    }
    
    // Alignment score: extension lines should be parallel
    double alignmentScore = 0.0;
    if (!system.extensionLine1.isNull() && !system.extensionLine2.isNull()) {
        double angle1 = std::atan2(
            system.extensionLine1.dy(), 
            system.extensionLine1.dx());
        double angle2 = std::atan2(
            system.extensionLine2.dy(), 
            system.extensionLine2.dx());
        
        angle1 = normalizeAngle(angle1);
        angle2 = normalizeAngle(angle2);
        
        double angleDiff = std::abs(angle1 - angle2);
        if (angleDiff > M_PI / 2) angleDiff = M_PI - angleDiff;
        
        alignmentScore = 1.0 - (angleDiff / (M_PI / 4)); // 0 at 45°, 1 at 0°
        alignmentScore = std::max(0.0, std::min(1.0, alignmentScore));
        confidence += 0.2 * alignmentScore;
    }
    
    // Intersection cleanness: extension lines should meet dimension line cleanly
    // (simplified: check that extension lines are near dimension line ends)
    double intersectionScore = 0.0;
    if (!system.extensionLine1.isNull()) {
        double dist = distanceToSegment(
            system.extensionLine1.center(), 
            system.dimensionLine);
        intersectionScore += (dist < 30.0) ? 0.5 : (dist < 60.0) ? 0.25 : 0.0;
    }
    if (!system.extensionLine2.isNull()) {
        double dist = distanceToSegment(
            system.extensionLine2.center(), 
            system.dimensionLine);
        intersectionScore += (dist < 30.0) ? 0.5 : (dist < 60.0) ? 0.25 : 0.0;
    }
    confidence += 0.1 * intersectionScore;
    
    return std::min(1.0, confidence);
}

InferredDimensionType VectorDimensionDetector::classifyType(
    const DimensionSystem& system)
{
    // Classify based on orientation
    if (system.isVertical) {
        return InferredDimensionType::HEIGHT;
    }
    
    // TODO: Detect SPACING by finding repeated dimension systems
    
    return InferredDimensionType::LENGTH;
}

QVector<VectorMeasurement> VectorDimensionDetector::systemsToMeasurements(
    const QVector<DimensionSystem>& systems,
    int pageIndex,
    const QString& pageId)
{
    QVector<VectorMeasurement> measurements;
    
    int measurementId = 0;
    for (const auto& system : systems) {
        VectorMeasurement m;
        m.id = measurementId++;
        m.pageIndex = pageIndex;
        m.pageId = pageId;
        m.vectorDimId = system.vectorDimId;  // Copy stable ID
        m.source = "vector_inferred";
        m.inferred = true;
        
        // Use extension line base points as measurement endpoints
        // (where they would intersect with object geometry)
        m.p1 = system.extensionLine1.p2(); // Assume p2 is closer to object
        m.p2 = system.extensionLine2.p2();
        
        m.lengthPixels = system.spanPixels;
        m.lengthInches = system.spanInches;
        
        m.dimType = system.type;
        m.inferenceConfidence = system.confidence;
        m.anchorQuality = system.alignmentScore; // Reuse alignment as anchor quality
        
        // Copy manual override status from system if set
        if (system.manualOverride) {
            m.manualOverride = true;
            m.vectorInferredInches = m.lengthInches;
            m.vectorInferenceConfidence = m.inferenceConfidence;
            
            if (system.approved) {
                m.needsReview = false;
                m.confirmed = true;
                m.source = "manual";
                m.inferenceConfidence = 1.0;
                m.rejected = false;
            } else if (system.rejected) {
                m.rejected = true;
                m.needsReview = true;
            }
        } else {
            m.needsReview = true;  // Always needs review unless manually approved
            m.confirmed = false;
        }
        
        m.dimensionSystemId = system.id;
        
        measurements.append(m);
    }
    
    m_lastStats.measurementsOutput = measurements.size();
    return measurements;
}

QVector<VectorMeasurement> VectorDimensionDetector::detect(
    const QVector<PathPrimitive>& paths,
    int pageIndex,
    const QString& pageId)
{
    auto systems = detectDimensionSystems(paths, pageIndex);
    return systemsToMeasurements(systems, pageIndex, pageId);
}

bool VectorDimensionDetector::areParallel(
    double angle1, double angle2, double tolerance) const
{
    double diff = std::abs(angle1 - angle2);
    if (diff > M_PI / 2) diff = M_PI - diff;
    return diff < tolerance;
}

bool VectorDimensionDetector::arePerpendicular(
    double angle1, double angle2, double tolerance) const
{
    double diff = std::abs(angle1 - angle2);
    double perpDiff = std::abs(diff - M_PI / 2);
    if (perpDiff > M_PI / 4) {
        perpDiff = std::abs(diff - M_PI);
        if (perpDiff > M_PI / 4) {
            perpDiff = diff; // small angle case
        }
    }
    return perpDiff < tolerance || std::abs(perpDiff - M_PI / 2) < tolerance;
}

double VectorDimensionDetector::normalizeAngle(double angle) const {
    while (angle < 0) angle += M_PI;
    while (angle >= M_PI) angle -= M_PI;
    return angle;
}

double VectorDimensionDetector::distanceToSegment(
    const QPointF& pt, const QLineF& segment) const
{
    // Vector from segment start to point
    double dx = pt.x() - segment.p1().x();
    double dy = pt.y() - segment.p1().y();
    
    // Segment direction
    double segDx = segment.dx();
    double segDy = segment.dy();
    double segLen = segment.length();
    
    if (segLen < 0.0001) {
        return std::sqrt(dx * dx + dy * dy);
    }
    
    // Project point onto segment line
    double t = (dx * segDx + dy * segDy) / (segLen * segLen);
    t = std::max(0.0, std::min(1.0, t)); // Clamp to segment
    
    // Closest point on segment
    double closestX = segment.p1().x() + t * segDx;
    double closestY = segment.p1().y() + t * segDy;
    
    double distX = pt.x() - closestX;
    double distY = pt.y() - closestY;
    
    return std::sqrt(distX * distX + distY * distY);
}

QPointF VectorDimensionDetector::projectExtensionToDimLine(
    const QLineF& extLine, const QLineF& dimLine) const
{
    // Find intersection of extension line (extended) with dimension line
    QPointF intersection;
    auto intersectType = extLine.intersects(dimLine, &intersection);
    
    if (intersectType == QLineF::BoundedIntersection ||
        intersectType == QLineF::UnboundedIntersection) {
        return intersection;
    }
    
    // Fallback: project extension line center onto dimension line
    QPointF extMid = extLine.center();
    double t = ((extMid.x() - dimLine.p1().x()) * dimLine.dx() +
                (extMid.y() - dimLine.p1().y()) * dimLine.dy()) /
               (dimLine.length() * dimLine.length());
    
    return QPointF(
        dimLine.p1().x() + t * dimLine.dx(),
        dimLine.p1().y() + t * dimLine.dy());
}

// =============================================================================
// VectorSpacingDetector implementation
// =============================================================================

VectorSpacingDetector::VectorSpacingDetector()
    : m_pixelsPerInch(150.0)
{
}

double VectorSpacingDetector::bucketRound(double inches, double bucketSize) {
    // Round to nearest bucket
    return std::round(inches / bucketSize) * bucketSize;
}

QVector<VectorSpacingCandidate> VectorSpacingDetector::detectSpacing(
    const QVector<DimensionSystem>& systems,
    int pageIndex)
{
    QVector<VectorSpacingCandidate> candidates;
    
    // Reset stats
    m_lastStats = DetectionStats();
    m_lastStats.totalSystems = systems.size();
    
    // Step 1: Filter systems by confidence and approval status
    QVector<const DimensionSystem*> qualified;
    for (const DimensionSystem& sys : systems) {
        // Check confidence threshold
        if (sys.confidence < m_params.minConfidence) {
            continue;
        }
        
        // Check approval status (unless includeUnapproved)
        if (!m_params.includeUnapproved) {
            // Include if: approved, OR not rejected and no manual override
            if (sys.rejected) {
                continue;
            }
        }
        
        qualified.append(&sys);
    }
    m_lastStats.qualifiedSystems = qualified.size();
    
    if (qualified.isEmpty()) {
        return candidates;
    }
    
    // Step 2: Separate by orientation (H/V only, ignore diagonal)
    QVector<const DimensionSystem*> horizontal;
    QVector<const DimensionSystem*> vertical;
    
    for (const DimensionSystem* sys : qualified) {
        QString orient = sys->orientationBucket();
        if (orient == "H") {
            horizontal.append(sys);
            m_lastStats.horizontalSystems++;
        } else if (orient == "V") {
            vertical.append(sys);
            m_lastStats.verticalSystems++;
        }
        // Ignore diagonal for spacing detection
    }
    
    // Step 3: Cluster by bucketted spacing value
    auto processOrientation = [this, pageIndex, &candidates](
        const QVector<const DimensionSystem*>& systems,
        const QString& orientation) 
    {
        if (systems.size() < m_params.minSamples) {
            return;
        }
        
        // Group by bucket
        QMap<double, QVector<const DimensionSystem*>> buckets;
        for (const DimensionSystem* sys : systems) {
            double bucket = bucketRound(sys->spanInches, m_params.bucketSizeInches);
            buckets[bucket].append(sys);
        }
        
        // Process each bucket
        for (auto it = buckets.begin(); it != buckets.end(); ++it) {
            const QVector<const DimensionSystem*>& members = it.value();
            
            // Check minimum sample count
            if (members.size() < m_params.minSamples) {
                continue;
            }
            
            // Compute statistics
            double sum = 0.0;
            double sumConfidence = 0.0;
            for (const DimensionSystem* sys : members) {
                sum += sys->spanInches;
                sumConfidence += sys->confidence;
            }
            double mean = sum / members.size();
            double avgConf = sumConfidence / members.size();
            
            // Compute stddev
            double sumSqDiff = 0.0;
            for (const DimensionSystem* sys : members) {
                double diff = sys->spanInches - mean;
                sumSqDiff += diff * diff;
            }
            double stddev = std::sqrt(sumSqDiff / members.size());
            
            // Check stddev tolerance
            if (stddev > m_params.maxStddevInches) {
                continue;
            }
            
            m_lastStats.clustersFound++;
            
            // Create candidate
            VectorSpacingCandidate cand;
            cand.pageIndex = pageIndex;
            cand.orientation = orientation;
            cand.spacingInches = it.key();  // Use bucket value
            cand.spacingPx = cand.spacingInches * m_pixelsPerInch;
            cand.sampleCount = members.size();
            cand.stddevInches = stddev;
            cand.avgConfidence = avgConf;
            
            // Collect supporting IDs
            for (const DimensionSystem* sys : members) {
                cand.supportingVectorDimIds.append(sys->vectorDimId);
            }
            
            // Compute bounding box
            cand.bbox = computeBbox(members);
            
            // Compute final confidence
            cand.confidence = computeConfidence(members);
            
            candidates.append(cand);
        }
    };
    
    processOrientation(horizontal, "H");
    processOrientation(vertical, "V");
    
    // Sort by confidence descending
    std::sort(candidates.begin(), candidates.end(),
        [](const VectorSpacingCandidate& a, const VectorSpacingCandidate& b) {
            return a.confidence > b.confidence;
        });
    
    m_lastStats.candidatesOutput = candidates.size();
    
    return candidates;
}

double VectorSpacingDetector::computeConfidence(
    const QVector<const DimensionSystem*>& members)
{
    if (members.isEmpty()) return 0.0;
    
    // Base confidence from sample count: min(1.0, count / 10)
    double base = std::min(1.0, static_cast<double>(members.size()) / 10.0);
    
    // Average member confidence
    double sumConf = 0.0;
    for (const DimensionSystem* sys : members) {
        sumConf += sys->confidence;
    }
    double avgConf = sumConf / members.size();
    
    // Combined base confidence
    double conf = base * avgConf;
    
    // Spatial proximity boost: if members are clustered together, boost confidence
    int closeCount = 0;
    int pairCount = 0;
    for (int i = 0; i < members.size(); ++i) {
        for (int j = i + 1; j < members.size(); ++j) {
            pairCount++;
            if (areSpatiallyClose(*members[i], *members[j])) {
                closeCount++;
            }
        }
    }
    
    if (pairCount > 0) {
        double proximityRatio = static_cast<double>(closeCount) / pairCount;
        conf += m_params.spatialBoost * proximityRatio;
    }
    
    return std::min(1.0, conf);
}

QRectF VectorSpacingDetector::computeBbox(
    const QVector<const DimensionSystem*>& members) const
{
    QRectF result;
    for (const DimensionSystem* sys : members) {
        if (result.isNull()) {
            result = sys->bbox();
        } else {
            result = result.united(sys->bbox());
        }
    }
    return result;
}

bool VectorSpacingDetector::areSpatiallyClose(
    const DimensionSystem& a, const DimensionSystem& b) const
{
    QPointF centerA = a.center();
    QPointF centerB = b.center();
    double dx = centerA.x() - centerB.x();
    double dy = centerA.y() - centerB.y();
    double dist = std::sqrt(dx * dx + dy * dy);
    return dist < m_params.spatialProximityPx;
}

const VectorSpacingCandidate* VectorSpacingDetector::getBestSpacing(
    const QVector<VectorSpacingCandidate>& candidates,
    double minConfidence)
{
    for (const VectorSpacingCandidate& cand : candidates) {
        if (cand.confidence >= minConfidence) {
            return &cand;
        }
    }
    return nullptr;
}

