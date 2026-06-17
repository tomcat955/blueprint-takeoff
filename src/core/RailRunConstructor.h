#ifndef RAILRUNCONSTRUCTOR_H
#define RAILRUNCONSTRUCTOR_H

#include <QVector>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QMap>
#include <QSet>
#include <cmath>
#include "DimensionCandidates.h"

/**
 * @brief A node in the rail graph representing an endpoint.
 */
struct RailNode {
    int id = -1;
    QPointF position;
    QVector<int> connectedEdges;  // Edge IDs connected to this node
    
    int degree() const { return connectedEdges.size(); }
};

/**
 * @brief An edge in the rail graph representing a line segment.
 */
struct RailEdge {
    int id = -1;
    int pathId = -1;          // Source PathPrimitive ID
    int node1Id = -1;         // First endpoint node
    int node2Id = -1;         // Second endpoint node
    QPointF p1;               // Start point
    QPointF p2;               // End point
    double length = 0.0;      // Length in pixels
    double angle = 0.0;       // Angle in radians [0, π)
    bool used = false;        // Already included in a run
    
    /**
     * @brief Get the other node connected to this edge.
     */
    int otherNode(int nodeId) const {
        return (nodeId == node1Id) ? node2Id : node1Id;
    }
    
    /**
     * @brief Get endpoint position for a given node.
     */
    QPointF endpointAt(int nodeId) const {
        return (nodeId == node1Id) ? p1 : p2;
    }
    
    /**
     * @brief Get direction vector from the given node.
     */
    QPointF directionFrom(int nodeId) const {
        if (nodeId == node1Id) {
            return QPointF(p2.x() - p1.x(), p2.y() - p1.y());
        } else {
            return QPointF(p1.x() - p2.x(), p1.y() - p2.y());
        }
    }
};

/**
 * @brief A point with additional metadata in a rail run.
 */
struct RunPoint {
    QPointF position;
    int sourceEdgeId = -1;    // Edge that created this point
    double cumulativeLength = 0.0;  // Distance from run start
};

/**
 * @brief A source edge reference in a rail run.
 */
struct RunEdgeRef {
    int pathId = -1;
    QPointF p1;
    QPointF p2;
    double length = 0.0;
};

/**
 * @brief A corner detected in a rail run.
 */
struct RunCorner {
    QPointF position;
    double turnAngle = 0.0;   // Angle in degrees
    int pointIndex = -1;      // Index in run's points array
};

/**
 * @brief A detected rail run (continuous polyline).
 */
struct RailRun {
    QString runId;            // Unique ID (e.g., "p0_r3")
    int pageIndex = 0;
    QVector<RunPoint> points;
    QVector<RunEdgeRef> sourceEdges;
    double lengthPx = 0.0;
    double lengthInches = 0.0;
    double lengthFeet = 0.0;
    int cornerCount = 0;
    int returnCount = 0;
    QVector<RunCorner> corners;
    double confidence = 0.0;  // Aggregate confidence
    bool isLoop = false;      // True if run forms a closed loop
    
    /**
     * @brief Convert to nlohmann::json for output.
     */
    template<typename JsonType>
    JsonType toNlohmannJson() const {
        JsonType json;
        json["run_id"] = runId.toStdString();
        json["page_index"] = pageIndex;
        json["length_px"] = lengthPx;
        json["length_inches"] = lengthInches;
        json["length_feet"] = lengthFeet;
        json["corner_count"] = cornerCount;
        json["return_count"] = returnCount;
        json["is_loop"] = isLoop;
        json["confidence"] = confidence;
        
        // Points array
        JsonType pointsArray = JsonType::array();
        for (const RunPoint& pt : points) {
            pointsArray.push_back({
                {"x", pt.position.x()},
                {"y", pt.position.y()},
                {"cumulative_length", pt.cumulativeLength}
            });
        }
        json["points"] = pointsArray;
        
        // Source edges
        JsonType edgesArray = JsonType::array();
        for (const RunEdgeRef& e : sourceEdges) {
            edgesArray.push_back({
                {"path_id", e.pathId},
                {"p1", {{"x", e.p1.x()}, {"y", e.p1.y()}}},
                {"p2", {{"x", e.p2.x()}, {"y", e.p2.y()}}},
                {"length", e.length}
            });
        }
        json["source_edges"] = edgesArray;
        
        // Corners
        JsonType cornersArray = JsonType::array();
        for (const RunCorner& c : corners) {
            cornersArray.push_back({
                {"x", c.position.x()},
                {"y", c.position.y()},
                {"turn_angle_deg", c.turnAngle},
                {"point_index", c.pointIndex}
            });
        }
        json["corners"] = cornersArray;
        
        return json;
    }
};

/**
 * @brief Parameters for rail run construction.
 */
struct RailRunParams {
    double mergeAngleRad = 0.10;      // Max angle diff for collinear merge (~5.7°)
    double mergeGapPx = 8.0;          // Max gap to bridge between segments
    double endpointSnapPx = 2.0;      // Grid quantization for endpoint matching
    double cornerMinAngleDeg = 30.0;  // Min turn angle to count as corner
    double cornerMaxAngleDeg = 150.0; // Max turn angle to count as corner
    double returnAngleDeg = 90.0;     // Angle for return detection
    double returnTolerance = 15.0;    // Tolerance for return angle matching
    double minRunLengthPx = 20.0;     // Minimum run length to keep
    double pixelsPerInch = 150.0;     // For length conversion
};

/**
 * @brief Page summary for rail runs.
 */
struct RailRunPageSummary {
    int pageIndex = 0;
    int runCount = 0;
    double totalRunFeet = 0.0;
    double totalRunInches = 0.0;
    int totalCorners = 0;
    int totalReturns = 0;
};

/**
 * @brief Graph-based rail run constructor.
 * 
 * Builds a graph from OBJECT path segments, then traverses it to
 * construct continuous polyline runs. Merges collinear segments,
 * bridges small gaps, and detects corners/returns.
 */
class RailRunConstructor {
public:
    RailRunConstructor();
    
    /**
     * @brief Set construction parameters.
     */
    void setParams(const RailRunParams& params) { m_params = params; }
    RailRunParams params() const { return m_params; }
    
    /**
     * @brief Build the rail graph from path primitives.
     * 
     * Filters for OBJECT line type and builds node/edge graph.
     * 
     * @param paths All path primitives on the page
     * @param pageIndex Page index for run IDs
     */
    void buildGraph(const QVector<PathPrimitive>& paths, int pageIndex);
    
    /**
     * @brief Construct runs by traversing the graph.
     * 
     * @return Vector of detected rail runs
     */
    QVector<RailRun> constructRuns();
    
    /**
     * @brief Get statistics from last construction.
     */
    struct ConstructionStats {
        int totalPaths = 0;
        int objectPaths = 0;
        int nodesCreated = 0;
        int edgesCreated = 0;
        int runsDetected = 0;
        int cornersDetected = 0;
        int returnsDetected = 0;
        double totalLengthPx = 0.0;
    };
    ConstructionStats lastStats() const { return m_lastStats; }
    
    /**
     * @brief Compute page summary from runs.
     */
    static RailRunPageSummary computeSummary(const QVector<RailRun>& runs, int pageIndex);

private:
    RailRunParams m_params;
    int m_pageIndex = 0;
    QMap<int, RailNode> m_nodes;
    QMap<int, RailEdge> m_edges;
    int m_nextNodeId = 0;
    int m_nextEdgeId = 0;
    int m_nextRunId = 0;
    ConstructionStats m_lastStats;
    
    /**
     * @brief Quantize a point to the snap grid.
     */
    QPoint quantizePoint(const QPointF& pt) const;
    
    /**
     * @brief Find or create a node at the given position.
     */
    int findOrCreateNode(const QPointF& position);
    
    /**
     * @brief Add an edge to the graph.
     */
    void addEdge(const PathPrimitive& path);
    
    /**
     * @brief Normalize angle to [0, π).
     */
    double normalizeAngle(double angle) const;
    
    /**
     * @brief Compute angle difference (always positive, [0, π)).
     */
    double angleDiff(double a1, double a2) const;
    
    /**
     * @brief Find starting nodes for run construction.
     * 
     * Returns nodes with degree 1 (endpoints) first, then others.
     */
    QVector<int> findStartNodes() const;
    
    /**
     * @brief Extend a run from the current node.
     * 
     * @param run The run being built
     * @param currentNodeId Current node
     * @param currentDirection Current run direction (or null for start)
     * @return True if extended, false if end reached
     */
    bool extendRun(RailRun& run, int currentNodeId, QPointF currentDirection);
    
    /**
     * @brief Find the best next edge from a node.
     * 
     * Prefers edges that continue in the same direction.
     * 
     * @param nodeId Current node
     * @param currentDirection Current run direction
     * @return Edge ID or -1 if none available
     */
    int findBestNextEdge(int nodeId, const QPointF& currentDirection) const;
    
    /**
     * @brief Detect corners and returns in a run.
     */
    void detectCornersAndReturns(RailRun& run);
    
    /**
     * @brief Compute turn angle between consecutive edges.
     * 
     * @param dir1 First edge direction (unit vector)
     * @param dir2 Second edge direction (unit vector)
     * @return Turn angle in degrees (0-180)
     */
    double computeTurnAngle(const QPointF& dir1, const QPointF& dir2) const;
    
    /**
     * @brief Check if an edge can bridge a gap to another node.
     */
    bool canBridgeGap(int fromNodeId, int toNodeId, double maxGap) const;
};

#endif // RAILRUNCONSTRUCTOR_H









