#include "PdfLineDetector.h"
#include "DebugLogger.h"
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>

PdfLineDetector::PdfLineDetector()
    : m_darknessThreshold(170)  // Includes mid-gray pixels (anti-aliased lines,
                                // lighter line weights). Original 100 was too
                                // strict and missed many real lines.
    , m_minLineLength(40)       // Catches shorter dimension/callout segments.
                                // Original 150 only picked up major beams.
    , m_maxGap(8)               // Slightly larger to span dashed/dotted gaps.
{
}

QVector<DetectedLine> PdfLineDetector::detectLines(const QImage& image)
{
    QElapsedTimer timer;
    timer.start();
    
    if (image.isNull()) {
        DEBUG_LOG("PdfLineDetector", "Image is null");
        return {};
    }
    
    // Convert to grayscale for processing
    QImage gray = toGrayscale(image);
    
    // Detect horizontal and vertical lines
    QVector<DetectedLine> horizontal = detectHorizontalLines(gray);
    QVector<DetectedLine> vertical = detectVerticalLines(gray);
    
    // Combine results
    QVector<DetectedLine> allLines;
    allLines.reserve(horizontal.size() + vertical.size());
    allLines.append(horizontal);
    allLines.append(vertical);
    
    // Merge nearby parallel lines to reduce duplicates
    QVector<DetectedLine> merged = mergeNearbyLines(allLines);
    
    // Cap at 500 lines max to prevent slowness
    const int MAX_LINES = 500;
    if (merged.size() > MAX_LINES) {
        // Sort by length and keep only longest lines
        std::sort(merged.begin(), merged.end(), [](const DetectedLine& a, const DetectedLine& b) {
            return a.length > b.length;
        });
        merged.resize(MAX_LINES);
        DEBUG_LOG("PdfLineDetector", QString("Capped to %1 longest lines").arg(MAX_LINES));
    }
    
    DEBUG_LOG("PdfLineDetector", QString("Found %1 horizontal, %2 vertical, %3 merged lines in %4ms")
              .arg(horizontal.size()).arg(vertical.size()).arg(merged.size()).arg(timer.elapsed()));
    
    return merged;
}

QImage PdfLineDetector::toGrayscale(const QImage& image)
{
    if (image.format() == QImage::Format_Grayscale8) {
        return image;
    }
    return image.convertToFormat(QImage::Format_Grayscale8);
}

QVector<DetectedLine> PdfLineDetector::detectHorizontalLines(const QImage& gray)
{
    QVector<DetectedLine> lines;
    const int width = gray.width();
    const int height = gray.height();
    
    // Scan each row for horizontal line segments
    for (int y = 0; y < height; ++y) {
        const uchar* row = gray.constScanLine(y);
        
        int lineStart = -1;
        int gapCount = 0;
        
        for (int x = 0; x < width; ++x) {
            bool dark = isDark(row[x]);
            
            if (dark) {
                if (lineStart < 0) {
                    lineStart = x;
                }
                gapCount = 0;
            } else {
                if (lineStart >= 0) {
                    gapCount++;
                    if (gapCount > m_maxGap) {
                        // End of line segment
                        int lineEnd = x - gapCount;
                        int length = lineEnd - lineStart;
                        
                        if (length >= m_minLineLength) {
                            DetectedLine line;
                            line.start = QPointF(lineStart, y);
                            line.end = QPointF(lineEnd, y);
                            line.isHorizontal = true;
                            line.isVertical = false;
                            line.length = length;
                            lines.append(line);
                        }
                        
                        lineStart = -1;
                        gapCount = 0;
                    }
                }
            }
        }
        
        // Handle line that extends to edge
        if (lineStart >= 0) {
            int lineEnd = width - 1;
            int length = lineEnd - lineStart;
            
            if (length >= m_minLineLength) {
                DetectedLine line;
                line.start = QPointF(lineStart, y);
                line.end = QPointF(lineEnd, y);
                line.isHorizontal = true;
                line.isVertical = false;
                line.length = length;
                lines.append(line);
            }
        }
    }
    
    return lines;
}

QVector<DetectedLine> PdfLineDetector::detectVerticalLines(const QImage& gray)
{
    QVector<DetectedLine> lines;
    const int width = gray.width();
    const int height = gray.height();
    
    // Scan each column for vertical line segments
    for (int x = 0; x < width; ++x) {
        int lineStart = -1;
        int gapCount = 0;
        
        for (int y = 0; y < height; ++y) {
            const uchar* row = gray.constScanLine(y);
            bool dark = isDark(row[x]);
            
            if (dark) {
                if (lineStart < 0) {
                    lineStart = y;
                }
                gapCount = 0;
            } else {
                if (lineStart >= 0) {
                    gapCount++;
                    if (gapCount > m_maxGap) {
                        // End of line segment
                        int lineEnd = y - gapCount;
                        int length = lineEnd - lineStart;
                        
                        if (length >= m_minLineLength) {
                            DetectedLine line;
                            line.start = QPointF(x, lineStart);
                            line.end = QPointF(x, lineEnd);
                            line.isHorizontal = false;
                            line.isVertical = true;
                            line.length = length;
                            lines.append(line);
                        }
                        
                        lineStart = -1;
                        gapCount = 0;
                    }
                }
            }
        }
        
        // Handle line that extends to edge
        if (lineStart >= 0) {
            int lineEnd = height - 1;
            int length = lineEnd - lineStart;
            
            if (length >= m_minLineLength) {
                DetectedLine line;
                line.start = QPointF(x, lineStart);
                line.end = QPointF(x, lineEnd);
                line.isHorizontal = false;
                line.isVertical = true;
                line.length = length;
                lines.append(line);
            }
        }
    }
    
    return lines;
}

QVector<DetectedLine> PdfLineDetector::mergeNearbyLines(const QVector<DetectedLine>& lines)
{
    // Simple merge: group lines that are very close and parallel
    // For now, just filter out lines that overlap with longer lines
    
    QVector<DetectedLine> result;
    QVector<bool> used(lines.size(), false);
    
    // Sort by length (longest first)
    QVector<int> indices(lines.size());
    for (int i = 0; i < lines.size(); ++i) indices[i] = i;
    std::sort(indices.begin(), indices.end(), [&lines](int a, int b) {
        return lines[a].length > lines[b].length;
    });
    
    const double mergeDistance = 15.0;  // Merge lines within 15 pixels (more aggressive)
    
    for (int idx : indices) {
        if (used[idx]) continue;
        
        const DetectedLine& line = lines[idx];
        used[idx] = true;
        result.append(line);
        
        // Mark nearby parallel lines as used
        for (int j = 0; j < lines.size(); ++j) {
            if (used[j]) continue;
            
            const DetectedLine& other = lines[j];
            
            // Must be same orientation
            if (line.isHorizontal != other.isHorizontal) continue;
            
            // Check if they're close and overlapping
            if (line.isHorizontal) {
                // Horizontal: check if Y coords are close and X ranges overlap
                double yDist = std::abs(line.start.y() - other.start.y());
                if (yDist <= mergeDistance) {
                    // Check X overlap
                    double minX1 = std::min(line.start.x(), line.end.x());
                    double maxX1 = std::max(line.start.x(), line.end.x());
                    double minX2 = std::min(other.start.x(), other.end.x());
                    double maxX2 = std::max(other.start.x(), other.end.x());
                    
                    if (!(maxX1 < minX2 || maxX2 < minX1)) {
                        used[j] = true;
                    }
                }
            } else {
                // Vertical: check if X coords are close and Y ranges overlap
                double xDist = std::abs(line.start.x() - other.start.x());
                if (xDist <= mergeDistance) {
                    // Check Y overlap
                    double minY1 = std::min(line.start.y(), line.end.y());
                    double maxY1 = std::max(line.start.y(), line.end.y());
                    double minY2 = std::min(other.start.y(), other.end.y());
                    double maxY2 = std::max(other.start.y(), other.end.y());
                    
                    if (!(maxY1 < minY2 || maxY2 < minY1)) {
                        used[j] = true;
                    }
                }
            }
        }
    }
    
    return result;
}

