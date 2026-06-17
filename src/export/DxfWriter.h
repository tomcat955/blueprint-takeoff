#ifndef DXFWRITER_H
#define DXFWRITER_H

#include "../model/CopeSpec.h"
#include "../model/CopeSolver.h"
#include <QString>
#include <QStringList>
#include <QVector>
#include <QPointF>
#include <QTextStream>

/**
 * @brief Minimal DXF file writer for polylines and cope profiles.
 * 
 * Generates DXF R12 ASCII format files for maximum compatibility
 * with CAD software. Units are in inches.
 */
class DxfWriter
{
public:
    /**
     * @brief Write a polyline to a DXF file.
     * 
     * @param filePath Output file path
     * @param points Vector of 2D points forming the polyline
     * @param closed If true, close the polyline (connect last point to first)
     * @param layerName DXF layer name for the polyline
     * @return true if file was written successfully
     */
    static bool writePolyline(const QString& filePath,
                              const QVector<QPointF>& points,
                              bool closed = true,
                              const QString& layerName = "COPE");
    
    /**
     * @brief Write a cope profile to a DXF file.
     * 
     * Writes the unwrapped cope profile as a closed polyline,
     * suitable for printing and wrapping around a tube as a cutting template.
     * 
     * Also adds annotation text with cope specifications.
     * 
     * @param filePath Output file path
     * @param result The cope calculation result
     * @param spec The original cope specification (for metadata)
     * @return true if file was written successfully
     */
    static bool writeCopeProfile(const QString& filePath,
                                 const CopeResult& result,
                                 const CopeSpec& spec);
    
    /**
     * @brief Write multiple polylines to a single DXF file.
     * 
     * @param filePath Output file path
     * @param polylines Vector of polylines (each is a vector of points)
     * @param layerNames Layer name for each polyline
     * @return true if file was written successfully
     */
    static bool writeMultiplePolylines(const QString& filePath,
                                       const QVector<QVector<QPointF>>& polylines,
                                       const QStringList& layerNames);

private:
    /**
     * @brief Write the DXF header section.
     */
    static void writeHeader(QTextStream& stream);
    
    /**
     * @brief Write the DXF tables section (layers, etc).
     */
    static void writeTables(QTextStream& stream, const QStringList& layerNames);
    
    /**
     * @brief Write the DXF entities section start.
     */
    static void writeEntitiesStart(QTextStream& stream);
    
    /**
     * @brief Write a LWPOLYLINE entity.
     */
    static void writeLwPolyline(QTextStream& stream,
                                const QVector<QPointF>& points,
                                bool closed,
                                const QString& layerName);
    
    /**
     * @brief Write a TEXT entity.
     */
    static void writeText(QTextStream& stream,
                          double x, double y,
                          double height,
                          const QString& text,
                          const QString& layerName = "TEXT");
    
    /**
     * @brief Write the DXF EOF marker.
     */
    static void writeEof(QTextStream& stream);
};

#endif // DXFWRITER_H

