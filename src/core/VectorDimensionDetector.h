#ifndef VECTORDIMENSIONDETECTOR_H
#define VECTORDIMENSIONDETECTOR_H

#include <QVector>
#include <QPointF>
#include <QRectF>
#include <QLineF>
#include <QString>
#include <QJsonObject>
#include <QCryptographicHash>
#include "DimensionCandidates.h"

/**
 * @brief Type of inferred dimension.
 */
enum class InferredDimensionType {
    LENGTH,     // Horizontal or diagonal span
    HEIGHT,     // Vertical span
    SPACING     // Repeated spacing pattern
};

/**
 * @brief Convert InferredDimensionType to string.
 */
inline QString inferredDimTypeToString(InferredDimensionType type) {
    switch (type) {
        case InferredDimensionType::HEIGHT: return "HEIGHT";
        case InferredDimensionType::SPACING: return "SPACING";
        default: return "LENGTH";
    }
}

/**
 * @brief A detected dimension system from vector graphics.
 * 
 * Represents a complete dimension annotation inferred from:
 * - A dimension line (horizontal line with arrows)
 * - Two extension lines (perpendicular lines from object to dimension line)
 * - Optional arrowheads at the dimension line ends
 */
struct DimensionSystem {
    int id = -1;
    int pageIndex = 0;              // Page index for stable ID computation
    
    // Stable ID for cross-run identification
    // Computed as SHA1 hash of geometry (dimension line endpoints, extension lines, orientation)
    QString vectorDimId;
    
    // Core geometry
    QLineF dimensionLine;           // The main dimension line
    QLineF extensionLine1;          // First extension line
    QLineF extensionLine2;          // Second extension line
    QVector<QLineF> arrowheads;     // Arrowhead lines (typically 2-4)
    
    // Measured span
    double spanPixels = 0.0;        // Distance between extension lines in pixels
    double spanInches = 0.0;        // Converted to inches (if calibration available)
    
    // Classification
    InferredDimensionType type = InferredDimensionType::LENGTH;
    double angle = 0.0;             // Orientation of dimension line (radians)
    bool isVertical = false;
    bool isHorizontal = false;
    
    // Confidence metrics
    double confidence = 0.0;        // Overall inference confidence [0, 1]
    double arrowSymmetry = 0.0;     // How symmetric the arrowheads are [0, 1]
    double alignmentScore = 0.0;    // How well extension lines align [0, 1]
    double intersectionCleanness = 0.0; // Quality of line intersections [0, 1]
    
    // Source tracking
    QVector<int> pathIds;           // IDs of PathPrimitives used
    
    // Manual review status (from labels)
    bool approved = false;          // Set by manual review
    bool rejected = false;          // Set by manual review (mutually exclusive with approved)
    bool manualOverride = false;    // True if label was applied
    
    // Bounding box
    QRectF bbox() const;
    QPointF center() const;
    
    /**
     * @brief Compute stable vector_dim_id from geometry.
     * 
     * Format: "p<pageIndex>|dim(<p1x>,<p1y>)-(<p2x>,<p2y>)|ext1(...)|ext2(...)|<orient>"
     * Where coordinates are rounded to 1px and orient is H/V/D.
     * 
     * @return SHA1 hex string (40 chars)
     */
    QString computeVectorDimId() const;
    
    /**
     * @brief Get orientation bucket string.
     * @return "H" for horizontal, "V" for vertical, "D" for diagonal
     */
    QString orientationBucket() const;
};

/**
 * @brief An inferred measurement from vector dimension graphics.
 * 
 * Similar to text-based dimension detection but source="vector_inferred".
 */
struct VectorMeasurement {
    int id = -1;
    int pageIndex = 0;
    QString pageId;
    
    // Stable ID (from DimensionSystem)
    QString vectorDimId;            // Stable hash for cross-run identification
    
    // Geometry
    QPointF p1;                     // Start point (on object geometry)
    QPointF p2;                     // End point (on object geometry)
    double lengthPixels = 0.0;
    double lengthInches = 0.0;
    
    // Classification
    InferredDimensionType dimType = InferredDimensionType::LENGTH;
    QString category;               // "Handrail", "Stairs", etc.
    
    // Confidence
    double inferenceConfidence = 0.0;  // How confident we are in the inference
    double anchorQuality = 0.0;        // Reused from existing geometry score
    bool needsReview = true;           // Always true for inferred measurements (unless approved)
    bool confirmed = false;            // Set to true after manual confirmation
    
    // Source tracking
    QString source = "vector_inferred";
    bool inferred = true;
    int dimensionSystemId = -1;     // Link to DimensionSystem
    
    // Manual review status (from labels)
    bool manualOverride = false;    // True if label was applied
    bool rejected = false;          // True if rejected by manual review
    double vectorInferredInches = 0.0;    // Original inferred value (preserved after override)
    double vectorInferenceConfidence = 0.0; // Original confidence (preserved after override)
    
    // Serialization
    QJsonObject toJson() const;
    static VectorMeasurement fromJson(const QJsonObject& json);
    
    /**
     * @brief Convert to nlohmann::json for CLI output.
     * 
     * NOTE: This returns a nested json object that can be embedded in
     * nlohmann::json arrays. Include nlohmann/json.hpp before using.
     */
    template<typename JsonType>
    JsonType toNlohmannJson() const {
        JsonType json;
        json["id"] = id;
        json["page_index"] = pageIndex;
        json["page_id"] = pageId.toStdString();
        json["vector_dim_id"] = vectorDimId.toStdString();
        json["source"] = source.toStdString();
        json["inferred"] = inferred;
        
        json["geometry"] = {
            {"p1_x", p1.x()},
            {"p1_y", p1.y()},
            {"p2_x", p2.x()},
            {"p2_y", p2.y()},
            {"length_pixels", lengthPixels},
            {"length_inches", lengthInches}
        };
        
        json["dimension_type"] = inferredDimTypeToString(dimType).toStdString();
        json["category"] = category.toStdString();
        
        json["confidence"] = {
            {"inference_confidence", inferenceConfidence},
            {"anchor_quality", anchorQuality}
        };
        
        json["needs_review"] = needsReview;
        json["confirmed"] = confirmed;
        json["dimension_system_id"] = dimensionSystemId;
        
        // Manual override fields
        if (manualOverride) {
            json["manual_override"] = true;
            json["vector_inferred_inches"] = vectorInferredInches;
            json["vector_inference_confidence"] = vectorInferenceConfidence;
        }
        if (rejected) {
            json["rejected"] = true;
        }
        
        return json;
    }
};

/**
 * @brief A manual label for a vector dimension (approve/reject).
 * 
 * Stored in JSONL format for human-in-the-loop workflow.
 */
struct VectorDimensionLabel {
    QString pdfPath;
    int pageIndex = 0;
    QString vectorDimId;
    double inferredInches = 0.0;
    double confidence = 0.0;
    bool approve = false;           // true = approve, false = reject
    QString timestamp;
    
    /**
     * @brief Convert to nlohmann::json for JSONL output.
     */
    template<typename JsonType>
    JsonType toNlohmannJson() const {
        JsonType json;
        json["pdf_path"] = pdfPath.toStdString();
        json["page_index"] = pageIndex;
        json["vector_dim_id"] = vectorDimId.toStdString();
        json["inferred_inches"] = inferredInches;
        json["confidence"] = confidence;
        json["approve"] = approve;
        json["timestamp"] = timestamp.toStdString();
        return json;
    }
    
    /**
     * @brief Parse from nlohmann::json.
     */
    template<typename JsonType>
    static VectorDimensionLabel fromNlohmannJson(const JsonType& json) {
        VectorDimensionLabel label;
        label.pdfPath = QString::fromStdString(json.value("pdf_path", ""));
        label.pageIndex = json.value("page_index", 0);
        label.vectorDimId = QString::fromStdString(json.value("vector_dim_id", ""));
        label.inferredInches = json.value("inferred_inches", 0.0);
        label.confidence = json.value("confidence", 0.0);
        label.approve = json.value("approve", false);
        label.timestamp = QString::fromStdString(json.value("timestamp", ""));
        return label;
    }
};

/**
 * @brief Helper class for managing vector dimension labels.
 */
class VectorDimensionLabelManager {
public:
    VectorDimensionLabelManager() = default;
    
    /**
     * @brief Load labels from a JSONL file.
     * @param filePath Path to JSONL file
     * @return Number of labels loaded
     */
    int loadLabels(const QString& filePath);
    
    /**
     * @brief Append a label to a JSONL file.
     * @param filePath Path to JSONL file
     * @param label Label to append
     * @return true if successful
     */
    static bool appendLabel(const QString& filePath, const VectorDimensionLabel& label);
    
    /**
     * @brief Find a label by (pdf_path, page_index, vector_dim_id).
     * @return Pointer to label or nullptr if not found
     */
    const VectorDimensionLabel* findLabel(const QString& pdfPath, int pageIndex, 
                                          const QString& vectorDimId) const;
    
    /**
     * @brief Apply labels to dimension systems.
     * 
     * Updates approved/rejected/manualOverride flags on matching systems.
     * 
     * @param systems Vector of dimension systems to update
     * @param pdfPath PDF path for matching
     * @return Number of labels applied
     */
    int applyLabels(QVector<DimensionSystem>& systems, const QString& pdfPath) const;
    
    /**
     * @brief Apply labels to vector measurements.
     * @param measurements Vector of measurements to update
     * @param pdfPath PDF path for matching
     * @return Number of labels applied
     */
    int applyLabels(QVector<VectorMeasurement>& measurements, const QString& pdfPath) const;
    
    /**
     * @brief Get all loaded labels.
     */
    const QVector<VectorDimensionLabel>& labels() const { return m_labels; }
    
    /**
     * @brief Clear all loaded labels.
     */
    void clear() { m_labels.clear(); }

private:
    QVector<VectorDimensionLabel> m_labels;
};

/**
 * @brief A spacing candidate detected from repeated vector dimension systems.
 * 
 * Represents a potential spacing value (like "48" O.C.") inferred from
 * multiple dimension measurements with the same value.
 */
struct VectorSpacingCandidate {
    int pageIndex = 0;
    QString orientation;            // "H" (horizontal) or "V" (vertical)
    double spacingInches = 0.0;     // The detected spacing value
    double spacingPx = 0.0;         // Spacing in pixels
    int sampleCount = 0;            // Number of supporting measurements
    double confidence = 0.0;        // Overall confidence [0, 1]
    double stddevInches = 0.0;      // Standard deviation of contributing values
    double avgConfidence = 0.0;     // Average confidence of contributing measurements
    QVector<QString> supportingVectorDimIds;  // IDs of dimension systems supporting this
    QRectF bbox;                    // Bounding region of contributing measurements
    
    /**
     * @brief Convert to nlohmann::json for output.
     */
    template<typename JsonType>
    JsonType toNlohmannJson() const {
        JsonType json;
        json["page_index"] = pageIndex;
        json["orientation"] = orientation.toStdString();
        json["spacing_inches"] = spacingInches;
        json["spacing_px"] = spacingPx;
        json["sample_count"] = sampleCount;
        json["confidence"] = confidence;
        json["stddev_inches"] = stddevInches;
        json["avg_member_confidence"] = avgConfidence;
        
        JsonType ids = JsonType::array();
        for (const QString& id : supportingVectorDimIds) {
            ids.push_back(id.toStdString());
        }
        json["supporting_vector_dim_ids"] = ids;
        
        json["bbox"] = {
            {"x", bbox.x()},
            {"y", bbox.y()},
            {"width", bbox.width()},
            {"height", bbox.height()}
        };
        
        return json;
    }
};

/**
 * @brief Parameters for vector spacing detection.
 */
struct VectorSpacingParams {
    double minConfidence = 0.6;         // Minimum confidence for a dimension to be included
    int minSamples = 3;                 // Minimum sample count for a valid cluster
    double bucketSizeInches = 0.125;    // Bucket size for clustering (1/8")
    double maxStddevInches = 0.125;     // Maximum stddev to consider a valid cluster
    double spatialBoost = 0.1;          // Confidence boost for spatially nearby members
    double spatialProximityPx = 500.0;  // Max distance for spatial proximity boost
    bool includeUnapproved = false;     // Include unapproved measurements
};

/**
 * @brief Detects spacing patterns from vector dimension systems.
 * 
 * Analyzes repeated equal-valued dimension measurements to infer spacing
 * values like "48" O.C." without relying on OCR text.
 * 
 * Algorithm:
 * 1. Collect dimension systems meeting confidence threshold
 * 2. Separate by orientation (H/V)
 * 3. Bucket by spacing value (1/8" granularity)
 * 4. Identify clusters with >= minSamples members
 * 5. Compute confidence based on sample count, variance, and spatial proximity
 */
class VectorSpacingDetector {
public:
    VectorSpacingDetector();
    
    /**
     * @brief Set detection parameters.
     */
    void setParams(const VectorSpacingParams& params) { m_params = params; }
    VectorSpacingParams params() const { return m_params; }
    
    /**
     * @brief Set pixels per inch for conversion.
     */
    void setPixelsPerInch(double ppi) { m_pixelsPerInch = ppi; }
    
    /**
     * @brief Detect spacing candidates from dimension systems.
     * 
     * @param systems Vector of detected dimension systems
     * @param pageIndex Page index for output
     * @return Vector of spacing candidates, sorted by confidence descending
     */
    QVector<VectorSpacingCandidate> detectSpacing(
        const QVector<DimensionSystem>& systems,
        int pageIndex);
    
    /**
     * @brief Get the best spacing candidate for a page.
     * 
     * @param candidates All spacing candidates for the page
     * @param minConfidence Minimum confidence threshold
     * @return Pointer to best candidate or nullptr if none meet threshold
     */
    static const VectorSpacingCandidate* getBestSpacing(
        const QVector<VectorSpacingCandidate>& candidates,
        double minConfidence = 0.7);
    
    /**
     * @brief Round an inch value to the nearest bucket.
     * 
     * @param inches Raw inch value
     * @param bucketSize Size of each bucket (default 0.125 = 1/8")
     * @return Rounded value
     */
    static double bucketRound(double inches, double bucketSize = 0.125);
    
    struct DetectionStats {
        int totalSystems = 0;
        int qualifiedSystems = 0;
        int horizontalSystems = 0;
        int verticalSystems = 0;
        int clustersFound = 0;
        int candidatesOutput = 0;
    };
    DetectionStats lastStats() const { return m_lastStats; }

private:
    VectorSpacingParams m_params;
    double m_pixelsPerInch = 150.0;
    DetectionStats m_lastStats;
    
    /**
     * @brief Compute confidence for a spacing candidate.
     */
    double computeConfidence(const QVector<const DimensionSystem*>& members);
    
    /**
     * @brief Compute bounding box for a set of dimension systems.
     */
    QRectF computeBbox(const QVector<const DimensionSystem*>& members) const;
    
    /**
     * @brief Check if systems are spatially proximate.
     */
    bool areSpatiallyClose(const DimensionSystem& a, const DimensionSystem& b) const;
};

/**
 * @brief Parameters for vector dimension detection.
 */
struct VectorDetectionParams {
    // Extension line detection
    double extLineMinLength = 30.0;     // Minimum extension line length (px)
    double extLineMaxAngleDiff = 0.2;   // Max angle difference for parallel (rad, ~11°)
    double extLineMaxGap = 50.0;        // Max gap from dim line to ext line (px)
    
    // Dimension line detection
    double dimLineMinLength = 50.0;     // Minimum dimension line length (px)
    double dimLinePerpendicularTol = 0.2; // Tolerance for perpendicular check (rad)
    
    // Arrowhead detection
    double arrowMaxLength = 30.0;       // Maximum arrowhead line length (px)
    double arrowMinAngle = 0.3;         // Minimum angle from dim line (rad, ~17°)
    double arrowMaxAngle = 1.2;         // Maximum angle from dim line (rad, ~69°)
    double arrowProximity = 20.0;       // Max distance from dim line end (px)
    
    // Grouping
    double groupingRadius = 100.0;      // Max distance to group related lines (px)
    double minSpanPixels = 20.0;        // Minimum span to consider valid (px)
    
    // Confidence thresholds
    double minConfidence = 0.5;         // Minimum confidence to report
};

/**
 * @brief Detects dimension values from vector graphics without text/OCR.
 * 
 * Analyzes PathPrimitives (especially DIMENSION_LINE and EXTENSION_LINE types)
 * to infer dimension values from the graphical representation.
 * 
 * Detection algorithm:
 * 1. Find DIMENSION_LINE segments
 * 2. For each, find nearby parallel EXTENSION_LINE pairs
 * 3. Detect arrowheads at dimension line ends
 * 4. Compute span distance between extension lines
 * 5. Convert to inches using calibration
 * 6. Score confidence based on geometry quality
 */
class VectorDimensionDetector {
public:
    VectorDimensionDetector();
    
    /**
     * @brief Set detection parameters.
     */
    void setParams(const VectorDetectionParams& params) { m_params = params; }
    VectorDetectionParams params() const { return m_params; }
    
    /**
     * @brief Set calibration for pixel-to-inch conversion.
     * @param pixelsPerInch Scale factor (from page calibration)
     */
    void setPixelsPerInch(double pixelsPerInch) { m_pixelsPerInch = pixelsPerInch; }
    double pixelsPerInch() const { return m_pixelsPerInch; }
    bool isCalibrated() const { return m_pixelsPerInch > 0 && m_pixelsPerInch != 1.0; }
    
    /**
     * @brief Detect dimension systems from classified path primitives.
     * 
     * @param paths All detected paths (should be pre-classified with LineType)
     * @param pageIndex Page index for stable ID computation
     * @return Vector of detected dimension systems
     */
    QVector<DimensionSystem> detectDimensionSystems(const QVector<PathPrimitive>& paths, 
                                                     int pageIndex = 0);
    
    /**
     * @brief Convert dimension systems to vector measurements.
     * 
     * @param systems Detected dimension systems
     * @param pageIndex Page number for output
     * @param pageId Page ID for output
     * @return Vector of inferred measurements
     */
    QVector<VectorMeasurement> systemsToMeasurements(
        const QVector<DimensionSystem>& systems,
        int pageIndex,
        const QString& pageId);
    
    /**
     * @brief Full detection pipeline: paths → systems → measurements.
     */
    QVector<VectorMeasurement> detect(
        const QVector<PathPrimitive>& paths,
        int pageIndex,
        const QString& pageId);
    
    /**
     * @brief Get the last detection statistics.
     */
    struct DetectionStats {
        int totalPaths = 0;
        int dimensionLines = 0;
        int extensionLines = 0;
        int arrowheadCandidates = 0;
        int systemsDetected = 0;
        int measurementsOutput = 0;
    };
    DetectionStats lastStats() const { return m_lastStats; }

private:
    VectorDetectionParams m_params;
    double m_pixelsPerInch = 1.0;
    DetectionStats m_lastStats;
    
    /**
     * @brief Find extension line pairs for a dimension line.
     */
    QVector<QPair<const PathPrimitive*, const PathPrimitive*>> findExtensionLinePairs(
        const PathPrimitive& dimLine,
        const QVector<PathPrimitive>& extensionLines);
    
    /**
     * @brief Find arrowhead lines near dimension line ends.
     */
    QVector<const PathPrimitive*> findArrowheads(
        const PathPrimitive& dimLine,
        const QVector<PathPrimitive>& allPaths);
    
    /**
     * @brief Compute the span between two extension lines.
     * 
     * Projects extension lines onto the dimension line direction
     * and measures the distance.
     */
    double computeSpan(const QLineF& ext1, const QLineF& ext2, double dimAngle);
    
    /**
     * @brief Compute confidence score for a dimension system.
     */
    double computeConfidence(const DimensionSystem& system);
    
    /**
     * @brief Classify dimension type based on orientation.
     */
    InferredDimensionType classifyType(const DimensionSystem& system);
    
    /**
     * @brief Check if two lines are approximately parallel.
     */
    bool areParallel(double angle1, double angle2, double tolerance) const;
    
    /**
     * @brief Check if two lines are approximately perpendicular.
     */
    bool arePerpendicular(double angle1, double angle2, double tolerance) const;
    
    /**
     * @brief Normalize angle to [0, π).
     */
    double normalizeAngle(double angle) const;
    
    /**
     * @brief Compute distance from point to line segment.
     */
    double distanceToSegment(const QPointF& pt, const QLineF& segment) const;
    
    /**
     * @brief Find intersection point of extension line with dimension line.
     */
    QPointF projectExtensionToDimLine(const QLineF& extLine, const QLineF& dimLine) const;
};

#endif // VECTORDIMENSIONDETECTOR_H

