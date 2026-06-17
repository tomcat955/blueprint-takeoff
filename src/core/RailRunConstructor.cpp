#include "RailRunConstructor.h"
#include <QtMath>
#include <algorithm>
#include <cmath>

RailRunConstructor::RailRunConstructor()
{
}

QPoint RailRunConstructor::quantizePoint(const QPointF& pt) const
{
    // Quantize to snap grid
    double snap = m_params.endpointSnapPx;
    return QPoint(
        static_cast<int>(std::round(pt.x() / snap) * snap),
        static_cast<int>(std::round(pt.y() / snap) * snap)
    );
}

int RailRunConstructor::findOrCreateNode(const QPointF& position)
{
    QPoint quantized = quantizePoint(position);
    
    // Check if node already exists at this quantized position
    for (auto it = m_nodes.begin(); it != m_nodes.end(); ++it) {
        QPoint nodeQuant = quantizePoint(it.value().position);
        if (nodeQuant == quantized) {
            return it.key();
        }
    }
    
    // Create new node
    RailNode node;
    node.id = m_nextNodeId++;
    node.position = position;  // Store original position
    m_nodes[node.id] = node;
    m_lastStats.nodesCreated++;
    
    return node.id;
}

double RailRunConstructor::normalizeAngle(double angle) const
{
    while (angle < 0) angle += M_PI;
    while (angle >= M_PI) angle -= M_PI;
    return angle;
}

double RailRunConstructor::angleDiff(double a1, double a2) const
{
    double diff = std::abs(normalizeAngle(a1) - normalizeAngle(a2));
    if (diff > M_PI / 2) {
        diff = M_PI - diff;
    }
    return diff;
}

void RailRunConstructor::addEdge(const PathPrimitive& path)
{
    int node1 = findOrCreateNode(path.start);
    int node2 = findOrCreateNode(path.end);
    
    // Don't add self-loops
    if (node1 == node2) {
        return;
    }
    
    RailEdge edge;
    edge.id = m_nextEdgeId++;
    edge.pathId = path.id;
    edge.node1Id = node1;
    edge.node2Id = node2;
    edge.p1 = path.start;
    edge.p2 = path.end;
    edge.length = path.length;
    edge.angle = normalizeAngle(path.angle);
    edge.used = false;
    
    m_edges[edge.id] = edge;
    m_nodes[node1].connectedEdges.append(edge.id);
    m_nodes[node2].connectedEdges.append(edge.id);
    m_lastStats.edgesCreated++;
}

void RailRunConstructor::buildGraph(const QVector<PathPrimitive>& paths, int pageIndex)
{
    // Reset state
    m_nodes.clear();
    m_edges.clear();
    m_nextNodeId = 0;
    m_nextEdgeId = 0;
    m_nextRunId = 0;
    m_pageIndex = pageIndex;
    m_lastStats = ConstructionStats();
    m_lastStats.totalPaths = paths.size();
    
    // Filter for OBJECT line type and add to graph
    for (const PathPrimitive& path : paths) {
        if (path.lineType == LineType::OBJECT) {
            m_lastStats.objectPaths++;
            addEdge(path);
        }
    }
}

QVector<int> RailRunConstructor::findStartNodes() const
{
    QVector<int> degree1Nodes;
    QVector<int> otherNodes;
    
    for (auto it = m_nodes.begin(); it != m_nodes.end(); ++it) {
        // Count available (unused) edges
        int availableEdges = 0;
        for (int edgeId : it.value().connectedEdges) {
            if (!m_edges[edgeId].used) {
                availableEdges++;
            }
        }
        
        if (availableEdges == 1) {
            degree1Nodes.append(it.key());
        } else if (availableEdges > 1) {
            otherNodes.append(it.key());
        }
    }
    
    // Prioritize degree-1 nodes (natural endpoints)
    QVector<int> result = degree1Nodes + otherNodes;
    return result;
}

int RailRunConstructor::findBestNextEdge(int nodeId, const QPointF& currentDirection) const
{
    if (!m_nodes.contains(nodeId)) {
        return -1;
    }
    
    const RailNode& node = m_nodes[nodeId];
    int bestEdge = -1;
    double bestScore = -1.0;
    
    for (int edgeId : node.connectedEdges) {
        if (!m_edges.contains(edgeId)) continue;
        const RailEdge& edge = m_edges[edgeId];
        
        if (edge.used) continue;
        
        // Compute direction match score
        QPointF edgeDir = edge.directionFrom(nodeId);
        double edgeLen = std::sqrt(edgeDir.x() * edgeDir.x() + edgeDir.y() * edgeDir.y());
        if (edgeLen < 0.001) continue;
        
        // Normalize
        edgeDir = QPointF(edgeDir.x() / edgeLen, edgeDir.y() / edgeLen);
        
        double score = 1.0;  // Base score
        
        if (currentDirection.x() != 0 || currentDirection.y() != 0) {
            // Compute dot product for direction match
            double dot = edgeDir.x() * currentDirection.x() + 
                        edgeDir.y() * currentDirection.y();
            // dot = 1 means same direction, -1 means opposite
            // We prefer continuing in same direction
            score = (dot + 1.0) / 2.0;  // Map [-1, 1] to [0, 1]
        }
        
        if (score > bestScore) {
            bestScore = score;
            bestEdge = edgeId;
        }
    }
    
    return bestEdge;
}

bool RailRunConstructor::extendRun(RailRun& run, int currentNodeId, QPointF currentDirection)
{
    int nextEdgeId = findBestNextEdge(currentNodeId, currentDirection);
    
    if (nextEdgeId < 0) {
        return false;  // No more edges to extend
    }
    
    RailEdge& edge = m_edges[nextEdgeId];
    edge.used = true;
    
    int nextNodeId = edge.otherNode(currentNodeId);
    QPointF nextPoint = edge.endpointAt(nextNodeId);
    
    // Add edge reference
    RunEdgeRef ref;
    ref.pathId = edge.pathId;
    ref.p1 = edge.p1;
    ref.p2 = edge.p2;
    ref.length = edge.length;
    run.sourceEdges.append(ref);
    
    // Add endpoint to run
    RunPoint pt;
    pt.position = nextPoint;
    pt.sourceEdgeId = edge.id;
    pt.cumulativeLength = run.lengthPx + edge.length;
    run.points.append(pt);
    run.lengthPx += edge.length;
    
    // Update direction for next iteration
    QPointF newDir = edge.directionFrom(currentNodeId);
    double dirLen = std::sqrt(newDir.x() * newDir.x() + newDir.y() * newDir.y());
    if (dirLen > 0.001) {
        newDir = QPointF(newDir.x() / dirLen, newDir.y() / dirLen);
    }
    
    // Continue extending from the next node
    return extendRun(run, nextNodeId, newDir);
}

double RailRunConstructor::computeTurnAngle(const QPointF& dir1, const QPointF& dir2) const
{
    // Compute angle between two direction vectors
    double dot = dir1.x() * dir2.x() + dir1.y() * dir2.y();
    // Clamp to [-1, 1] to handle floating point errors
    dot = std::max(-1.0, std::min(1.0, dot));
    double angleRad = std::acos(dot);
    return qRadiansToDegrees(angleRad);
}

void RailRunConstructor::detectCornersAndReturns(RailRun& run)
{
    run.cornerCount = 0;
    run.returnCount = 0;
    run.corners.clear();
    
    if (run.sourceEdges.size() < 2) {
        return;
    }
    
    // Compute direction vectors for each edge
    QVector<QPointF> directions;
    for (const RunEdgeRef& edge : run.sourceEdges) {
        QPointF dir(edge.p2.x() - edge.p1.x(), edge.p2.y() - edge.p1.y());
        double len = std::sqrt(dir.x() * dir.x() + dir.y() * dir.y());
        if (len > 0.001) {
            dir = QPointF(dir.x() / len, dir.y() / len);
        }
        directions.append(dir);
    }
    
    // Detect corners at each junction
    for (int i = 0; i < directions.size() - 1; ++i) {
        double turnAngle = computeTurnAngle(directions[i], directions[i + 1]);
        
        // Check if this is a corner (significant turn)
        if (turnAngle >= m_params.cornerMinAngleDeg && 
            turnAngle <= m_params.cornerMaxAngleDeg) {
            
            RunCorner corner;
            // Corner is at the end of edge i (= start of edge i+1)
            corner.position = run.sourceEdges[i].p2;
            corner.turnAngle = turnAngle;
            corner.pointIndex = i + 1;  // Index in points array
            run.corners.append(corner);
            run.cornerCount++;
            
            m_lastStats.cornersDetected++;
        }
        
        // Check for return (~90° or ~180° turn at end of short segment)
        double returnTol = m_params.returnTolerance;
        bool isNear90 = std::abs(turnAngle - 90.0) < returnTol;
        bool isNear180 = std::abs(turnAngle - 180.0) < returnTol;
        
        // Return typically at start or end of run, with short segment
        bool isNearEnd = (i == 0 || i == directions.size() - 2);
        bool isShortSegment = run.sourceEdges[i].length < 24.0;  // ~2 inches at 150 DPI
        
        if ((isNear90 || isNear180) && isNearEnd && isShortSegment) {
            run.returnCount++;
            m_lastStats.returnsDetected++;
        }
    }
}

QVector<RailRun> RailRunConstructor::constructRuns()
{
    QVector<RailRun> runs;
    m_lastStats.runsDetected = 0;
    m_lastStats.cornersDetected = 0;
    m_lastStats.returnsDetected = 0;
    m_lastStats.totalLengthPx = 0;
    
    // Mark all edges as unused
    for (auto it = m_edges.begin(); it != m_edges.end(); ++it) {
        it.value().used = false;
    }
    
    // Get start nodes (degree-1 first, then others)
    QVector<int> startNodes = findStartNodes();
    
    // Also add any nodes that have unused edges (for loops)
    QSet<int> processedStarts;
    
    for (int startNodeId : startNodes) {
        if (processedStarts.contains(startNodeId)) continue;
        
        // Check if this node has any unused edges
        bool hasUnusedEdges = false;
        for (int edgeId : m_nodes[startNodeId].connectedEdges) {
            if (!m_edges[edgeId].used) {
                hasUnusedEdges = true;
                break;
            }
        }
        
        if (!hasUnusedEdges) continue;
        
        // Start a new run
        RailRun run;
        run.runId = QString("p%1_r%2").arg(m_pageIndex).arg(m_nextRunId++);
        run.pageIndex = m_pageIndex;
        
        // Add starting point
        RunPoint startPt;
        startPt.position = m_nodes[startNodeId].position;
        startPt.cumulativeLength = 0;
        run.points.append(startPt);
        
        // Extend the run
        extendRun(run, startNodeId, QPointF(0, 0));
        
        // Check if it's a loop (ends where it started)
        if (run.points.size() > 2) {
            QPointF start = run.points.first().position;
            QPointF end = run.points.last().position;
            double dist = std::sqrt(std::pow(end.x() - start.x(), 2) + 
                                   std::pow(end.y() - start.y(), 2));
            run.isLoop = dist < m_params.endpointSnapPx * 2;
        }
        
        // Skip runs that are too short
        if (run.lengthPx < m_params.minRunLengthPx) {
            continue;
        }
        
        // Convert length to inches and feet
        run.lengthInches = run.lengthPx / m_params.pixelsPerInch;
        run.lengthFeet = run.lengthInches / 12.0;
        
        // Detect corners and returns
        detectCornersAndReturns(run);
        
        runs.append(run);
        m_lastStats.runsDetected++;
        m_lastStats.totalLengthPx += run.lengthPx;
        
        processedStarts.insert(startNodeId);
    }
    
    return runs;
}

RailRunPageSummary RailRunConstructor::computeSummary(
    const QVector<RailRun>& runs, int pageIndex)
{
    RailRunPageSummary summary;
    summary.pageIndex = pageIndex;
    summary.runCount = runs.size();
    
    for (const RailRun& run : runs) {
        summary.totalRunInches += run.lengthInches;
        summary.totalCorners += run.cornerCount;
        summary.totalReturns += run.returnCount;
    }
    
    summary.totalRunFeet = summary.totalRunInches / 12.0;
    
    return summary;
}









