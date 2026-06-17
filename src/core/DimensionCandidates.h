#ifndef DIMENSIONCANDIDATES_H
#define DIMENSIONCANDIDATES_H

#include <QString>
#include <QRectF>
#include <QPointF>
#include <QVector>
#include <QSet>
#include <optional>
#include <vector>

/**
 * @brief Classification of line segment type.
 * 
 * Used to filter path candidates for dimension linking.
 * OBJECT segments are preferred targets; annotation lines
 * (DIMENSION_LINE, EXTENSION_LINE, LEADER) and decoration
 * (BORDER, HATCH) are typically excluded.
 */
enum class LineType {
    UNKNOWN,         // Not yet classified
    OBJECT,          // Object geometry (wall, stair, handrail, etc.)
    DIMENSION_LINE,  // The line connecting extension lines (with arrows)
    EXTENSION_LINE,  // Lines extending from measured object to dimension
    BORDER,          // Page border/frame/title block
    HATCH,           // Hatching/fill pattern lines
    LEADER           // Leader line pointing to annotation/note
};

/**
 * @brief Convert LineType to string for JSON serialization.
 */
inline QString lineTypeToString(LineType type) {
    switch (type) {
        case LineType::OBJECT: return "OBJECT";
        case LineType::DIMENSION_LINE: return "DIMENSION_LINE";
        case LineType::EXTENSION_LINE: return "EXTENSION_LINE";
        case LineType::BORDER: return "BORDER";
        case LineType::HATCH: return "HATCH";
        case LineType::LEADER: return "LEADER";
        default: return "UNKNOWN";
    }
}

/**
 * @brief Parse LineType from string.
 */
inline LineType lineTypeFromString(const QString& str) {
    QString upper = str.toUpper().trimmed();
    if (upper == "OBJECT") return LineType::OBJECT;
    if (upper == "DIMENSION_LINE") return LineType::DIMENSION_LINE;
    if (upper == "EXTENSION_LINE") return LineType::EXTENSION_LINE;
    if (upper == "BORDER") return LineType::BORDER;
    if (upper == "HATCH") return LineType::HATCH;
    if (upper == "LEADER") return LineType::LEADER;
    return LineType::UNKNOWN;
}

/**
 * @brief Path primitive representing a detected line segment.
 * 
 * Extracted from raster analysis (PdfLineDetector) or vector paths.
 * Includes classification metadata for filtering during candidate generation.
 */
struct PathPrimitive {
    int id = 0;
    QRectF bbox;
    QPointF start;
    QPointF end;
    double length = 0.0;
    double angle = 0.0;      // Orientation in radians
    bool isHorizontal = false;
    bool isVertical = false;
    QString type;            // "line", "arc", "polyline", etc.
    
    // Line classification (for filtering in candidate generation)
    LineType lineType = LineType::UNKNOWN;
    double lineConfidence = 0.0;  // Classification confidence [0, 1]
    
    QPointF center() const {
        return bbox.center();
    }
};

/**
 * @brief A candidate target for a dimension token.
 * 
 * Candidates are nearby elements (paths, text tokens) that a dimension
 * might be measuring or annotating.
 */
struct DimensionCandidate {
    QString type;           // "path" or "text"
    int token_id;           // Original page token index (stable ID for referencing)
    int list_index;         // Index within the candidates array (for iteration)
    QString text;           // For text candidates; empty for paths
    QRectF bbox;            // Bounding box in page pixels
    
    // Path-specific fields (valid when type=="path")
    QPointF p1;             // Line segment start point
    QPointF p2;             // Line segment end point
    double segment_length = 0.0;  // Length of the line segment
    LineType line_type = LineType::UNKNOWN;  // Classification of path segment
    double line_confidence = 0.0;  // Classification confidence [0, 1]
    
    // Features for ML/ranking (common)
    double distance_center;      // Distance from dim center to candidate center
    double dx;                   // Horizontal offset (candidate - dim)
    double dy;                   // Vertical offset (candidate - dim)
    double bbox_overlap;         // Intersection area / min(dim area, candidate area)
    double nearest_edge_dist;    // Distance from dim center to nearest candidate edge
    std::optional<double> angle_diff;  // Angle difference if candidate has orientation
    
    // Path-specific features (valid when type=="path")
    double distance_to_segment = 0.0;  // Perpendicular distance to line segment
    double nearest_endpoint_dist = 0.0; // Distance to nearest segment endpoint
    
    // Source info
    double candidate_angle;      // Orientation of candidate (radians), 0 if N/A
    bool has_orientation;        // True if angle_diff is meaningful
    
    // ML inference results (set by ranking)
    double ml_score = 0.0;       // Model confidence score [0, 1]
    
    /**
     * @brief Build feature vector for ML inference (text candidates).
     * @return Vector of 7 features in order expected by text model
     */
    std::vector<float> toFeatureVector() const {
        return {
            static_cast<float>(distance_center),
            static_cast<float>(dx),
            static_cast<float>(dy),
            static_cast<float>(bbox_overlap),
            static_cast<float>(nearest_edge_dist),
            static_cast<float>(angle_diff.value_or(0.0)),
            angle_diff.has_value() ? 1.0f : 0.0f  // has_angle_diff
        };
    }
    
    /**
     * @brief Build feature vector for ML inference (path candidates).
     * @return Vector of 8 features in order expected by path model
     */
    std::vector<float> toPathFeatureVector() const {
        return {
            static_cast<float>(distance_to_segment),
            static_cast<float>(angle_diff.value_or(0.0)),
            static_cast<float>(segment_length),
            static_cast<float>(nearest_endpoint_dist),
            static_cast<float>(distance_center),
            static_cast<float>(dx),
            static_cast<float>(dy),
            static_cast<float>(bbox_overlap)
        };
    }
};

/**
 * @brief Result of dimension token analysis with its candidates.
 */
struct DimensionWithCandidates {
    int token_index;             // Index in text tokens array
    QString text;                // Dimension text (e.g., "11'-2 3/8\"")
    double parsed_inches;        // Parsed value in inches
    QRectF bbox;                 // Dimension token bounding box
    QPointF center;              // Dimension token center
    double angle;                // Dimension token orientation (radians)
    
    QVector<DimensionCandidate> candidates;  // Sorted by distance_center
};

/**
 * @brief Generator for dimension target candidates.
 * 
 * Given a dimension token and nearby elements (paths, text), generates
 * ranked candidate targets with computed features.
 */
class DimensionCandidateGenerator {
public:
    DimensionCandidateGenerator();
    
    /**
     * @brief Set search radius around dimension tokens.
     * @param radius Radius in page pixels (default: 250)
     */
    void setRadius(double radius) { m_radius = radius; }
    double radius() const { return m_radius; }
    
    /**
     * @brief Set maximum number of candidates to return.
     * @param topK Max candidates per dimension (default: 15)
     */
    void setTopK(int topK) { m_topK = topK; }
    int topK() const { return m_topK; }
    
    /**
     * @brief Set line types to exclude from path candidates.
     * @param types Set of LineType values to exclude (default: BORDER, HATCH)
     */
    void setExcludedLineTypes(const QSet<LineType>& types) { m_excludedTypes = types; }
    QSet<LineType> excludedLineTypes() const { return m_excludedTypes; }
    
    /**
     * @brief Whether to allow DIMENSION_LINE segments as candidates.
     * @param allow If true, include DIMENSION_LINE in candidates (default: false)
     * 
     * Note: Only applies when no OBJECT candidates are found within radius.
     */
    void setAllowDimensionLines(bool allow) { m_allowDimLines = allow; }
    bool allowDimensionLines() const { return m_allowDimLines; }
    
    /**
     * @brief Generate candidates for a dimension token.
     * 
     * @param dimCenter Center of dimension token bbox
     * @param dimBbox Dimension token bounding box
     * @param dimAngle Dimension token orientation (radians)
     * @param paths Available path primitives on the page
     * @param textTokens Available text tokens on the page (excluding this dim)
     * @param textBboxes Bounding boxes for text tokens
     * @param textAngles Angles for text tokens
     * @param tokenIdMapping Maps from candidateTexts index to original page token index
     * @return Sorted candidates (closest first), limited to topK
     */
    QVector<DimensionCandidate> generateCandidates(
        const QPointF& dimCenter,
        const QRectF& dimBbox,
        double dimAngle,
        const QVector<PathPrimitive>& paths,
        const QVector<QString>& textTokens,
        const QVector<QRectF>& textBboxes,
        const QVector<double>& textAngles,
        const QVector<int>& tokenIdMapping = {}) const;

private:
    double m_radius = 250.0;
    int m_topK = 15;
    QSet<LineType> m_excludedTypes = { LineType::BORDER, LineType::HATCH };
    bool m_allowDimLines = false;
    
    /**
     * @brief Compute features for a candidate.
     */
    DimensionCandidate computeFeatures(
        const QString& type,
        int tokenId,
        int listIndex,
        const QString& text,
        const QRectF& candidateBbox,
        double candidateAngle,
        bool hasOrientation,
        const QPointF& dimCenter,
        const QRectF& dimBbox,
        double dimAngle) const;
    
    /**
     * @brief Calculate distance from point to nearest edge of rectangle.
     */
    double distanceToNearestEdge(const QPointF& point, const QRectF& rect) const;
    
    /**
     * @brief Calculate bbox overlap ratio.
     */
    double calculateOverlap(const QRectF& a, const QRectF& b) const;
    
    /**
     * @brief Normalize angle difference to [-π, π].
     */
    double normalizeAngleDiff(double a1, double a2) const;
    
    /**
     * @brief Compute perpendicular distance from point to line segment.
     * @param point The query point
     * @param p1 Segment start
     * @param p2 Segment end
     * @return Distance to segment (clamped to segment, not extended line)
     */
    double distanceToSegment(const QPointF& point, const QPointF& p1, const QPointF& p2) const;
    
    /**
     * @brief Compute distance to nearest endpoint of a segment.
     */
    double distanceToNearestEndpoint(const QPointF& point, const QPointF& p1, const QPointF& p2) const;
    
    /**
     * @brief Compute features for a path candidate.
     */
    DimensionCandidate computePathFeatures(
        int pathId,
        int listIndex,
        const PathPrimitive& path,
        const QPointF& dimCenter,
        const QRectF& dimBbox,
        double dimAngle) const;
};

/**
 * @brief Parameters for line classification heuristics.
 */
struct LineClassificationParams {
    double borderMarginPx = 20.0;       // Margin from page edge for borders
    double borderMinLengthRatio = 0.3;  // Min length as ratio of page dimension
    double dimProximityPx = 150.0;      // Search radius for nearby dimensions
    double angleToleranceRad = 0.15;    // ~8.6° tolerance for alignment
    double hatchMinCount = 5;           // Min parallel lines to form hatch pattern
    double hatchMaxSpacingPx = 30.0;    // Max spacing between hatch lines
    double hatchAngleToleranceRad = 0.05; // Stricter angle tolerance for hatch
    double leaderMaxLengthPx = 200.0;   // Max length for leader lines
    double leaderAngleMinRad = 0.5;     // ~30° min angle from horizontal
    double leaderAngleMaxRad = 1.1;     // ~60° max angle from horizontal
    double leaderTextProximityPx = 30.0; // Max distance from leader end to text
};

/**
 * @brief Classifies line segments by type using geometric heuristics.
 * 
 * Applies rules to distinguish object geometry from annotation lines
 * (dimension lines, extension lines, leaders) and decoration (borders, hatching).
 * 
 * Classification priority:
 * 1. BORDER - near page edges and long
 * 2. HATCH - dense parallel lines in a pattern
 * 3. DIMENSION_LINE - parallel to nearby dimension, close to centerline
 * 4. EXTENSION_LINE - perpendicular to nearby dimension
 * 5. LEADER - short angled line ending near text
 * 6. OBJECT - default for unclassified lines
 */
class LineClassifier {
public:
    LineClassifier();
    
    /**
     * @brief Set page dimensions for border detection.
     */
    void setPageSize(double width, double height);
    
    /**
     * @brief Set dimension token locations for dim/ext line detection.
     * @param dimBboxes Bounding boxes of dimension tokens
     * @param dimAngles Orientation angles of dimension tokens (radians)
     */
    void setDimensionTokens(const QVector<QRectF>& dimBboxes,
                            const QVector<double>& dimAngles);
    
    /**
     * @brief Set text token locations for leader detection.
     * @param textBboxes Bounding boxes of all text tokens
     */
    void setTextTokens(const QVector<QRectF>& textBboxes);
    
    /**
     * @brief Set classification parameters.
     */
    void setParams(const LineClassificationParams& params) { m_params = params; }
    LineClassificationParams params() const { return m_params; }
    
    /**
     * @brief Classify a single path primitive.
     * 
     * Updates path.lineType and path.lineConfidence in place.
     */
    void classify(PathPrimitive& path) const;
    
    /**
     * @brief Classify all paths, including batch operations like hatch detection.
     * 
     * Performs individual classification first, then detects hatch patterns
     * which require analyzing multiple lines together.
     */
    void classifyAll(QVector<PathPrimitive>& paths) const;

private:
    double m_pageWidth = 0;
    double m_pageHeight = 0;
    QVector<QRectF> m_dimBboxes;
    QVector<double> m_dimAngles;
    QVector<QRectF> m_textBboxes;
    LineClassificationParams m_params;
    
    bool classifyAsBorder(PathPrimitive& path) const;
    bool classifyAsDimensionOrExtension(PathPrimitive& path) const;
    bool classifyAsLeader(PathPrimitive& path) const;
    void classifyHatchPatterns(QVector<PathPrimitive>& paths) const;
    
    // Helper functions
    double distanceToRect(const QPointF& pt, const QRectF& rect) const;
    double normalizeAngle(double angle) const;
    double perpendicularDistance(const QPointF& pt, const QPointF& p1, const QPointF& p2) const;
};

#endif // DIMENSIONCANDIDATES_H

