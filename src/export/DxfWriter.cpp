#include "DxfWriter.h"
#include <QFile>
#include <QTextStream>
#include <QFileInfo>
#include <QDir>

bool DxfWriter::writePolyline(const QString& filePath,
                               const QVector<QPointF>& points,
                               bool closed,
                               const QString& layerName)
{
    if (points.isEmpty()) {
        return false;
    }
    
    // Ensure directory exists
    QFileInfo fileInfo(filePath);
    QDir dir = fileInfo.dir();
    if (!dir.exists()) {
        dir.mkpath(".");
    }
    
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    
    QTextStream stream(&file);
    
    // Write DXF sections
    writeHeader(stream);
    writeTables(stream, QStringList() << layerName);
    writeEntitiesStart(stream);
    writeLwPolyline(stream, points, closed, layerName);
    writeEof(stream);
    
    file.close();
    return true;
}

bool DxfWriter::writeCopeProfile(const QString& filePath,
                                  const CopeResult& result,
                                  const CopeSpec& spec)
{
    if (!result.success || result.profile.isEmpty()) {
        return false;
    }
    
    // Ensure directory exists
    QFileInfo fileInfo(filePath);
    QDir dir = fileInfo.dir();
    if (!dir.exists()) {
        dir.mkpath(".");
    }
    
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    
    QTextStream stream(&file);
    
    // Write DXF sections
    writeHeader(stream);
    writeTables(stream, QStringList() << "COPE" << "TEXT");
    writeEntitiesStart(stream);
    
    // Write the cope profile polyline
    writeLwPolyline(stream, result.profile, true, "COPE");
    
    // Calculate text position (below the profile)
    double textY = -0.5; // Half inch below origin
    double textHeight = 0.125; // 1/8" text height
    
    // Write specification annotations
    QString specText = QString("COPE: %1\" branch onto %2\" main @ %3 deg")
                           .arg(spec.branchOD, 0, 'f', 3)
                           .arg(spec.mainOD, 0, 'f', 3)
                           .arg(spec.angleDeg, 0, 'f', 1);
    writeText(stream, 0, textY, textHeight, specText, "TEXT");
    
    QString depthText = QString("Max Depth: %1\"  Clearance: %2\"")
                            .arg(result.maxDepthIn, 0, 'f', 3)
                            .arg(spec.clearanceIn, 0, 'f', 4);
    writeText(stream, 0, textY - 0.2, textHeight, depthText, "TEXT");
    
    if (!spec.name.isEmpty()) {
        writeText(stream, 0, textY - 0.4, textHeight, spec.name, "TEXT");
    }
    
    writeEof(stream);
    
    file.close();
    return true;
}

bool DxfWriter::writeMultiplePolylines(const QString& filePath,
                                        const QVector<QVector<QPointF>>& polylines,
                                        const QStringList& layerNames)
{
    if (polylines.isEmpty()) {
        return false;
    }
    
    // Ensure directory exists
    QFileInfo fileInfo(filePath);
    QDir dir = fileInfo.dir();
    if (!dir.exists()) {
        dir.mkpath(".");
    }
    
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    
    QTextStream stream(&file);
    
    // Collect unique layer names
    QStringList uniqueLayers;
    for (int i = 0; i < polylines.size(); ++i) {
        QString layer = (i < layerNames.size()) ? layerNames[i] : "0";
        if (!uniqueLayers.contains(layer)) {
            uniqueLayers.append(layer);
        }
    }
    
    // Write DXF sections
    writeHeader(stream);
    writeTables(stream, uniqueLayers);
    writeEntitiesStart(stream);
    
    // Write each polyline
    for (int i = 0; i < polylines.size(); ++i) {
        QString layer = (i < layerNames.size()) ? layerNames[i] : "0";
        writeLwPolyline(stream, polylines[i], true, layer);
    }
    
    writeEof(stream);
    
    file.close();
    return true;
}

void DxfWriter::writeHeader(QTextStream& stream)
{
    stream << "0\n";
    stream << "SECTION\n";
    stream << "2\n";
    stream << "HEADER\n";
    
    // DXF version (AC1009 = R12)
    stream << "9\n";
    stream << "$ACADVER\n";
    stream << "1\n";
    stream << "AC1009\n";
    
    // Units: 1 = inches
    stream << "9\n";
    stream << "$INSUNITS\n";
    stream << "70\n";
    stream << "1\n";
    
    // Measurement: 0 = English
    stream << "9\n";
    stream << "$MEASUREMENT\n";
    stream << "70\n";
    stream << "0\n";
    
    stream << "0\n";
    stream << "ENDSEC\n";
}

void DxfWriter::writeTables(QTextStream& stream, const QStringList& layerNames)
{
    stream << "0\n";
    stream << "SECTION\n";
    stream << "2\n";
    stream << "TABLES\n";
    
    // Layer table
    stream << "0\n";
    stream << "TABLE\n";
    stream << "2\n";
    stream << "LAYER\n";
    stream << "70\n";
    stream << QString::number(layerNames.size() + 1) << "\n"; // +1 for layer 0
    
    // Default layer 0
    stream << "0\n";
    stream << "LAYER\n";
    stream << "2\n";
    stream << "0\n";
    stream << "70\n";
    stream << "0\n";
    stream << "62\n";
    stream << "7\n";  // White
    stream << "6\n";
    stream << "CONTINUOUS\n";
    
    // Custom layers
    int colorIndex = 1;
    for (const QString& layerName : layerNames) {
        if (layerName == "0") continue;
        
        stream << "0\n";
        stream << "LAYER\n";
        stream << "2\n";
        stream << layerName << "\n";
        stream << "70\n";
        stream << "0\n";
        stream << "62\n";
        stream << QString::number(colorIndex) << "\n";
        stream << "6\n";
        stream << "CONTINUOUS\n";
        
        colorIndex = (colorIndex % 7) + 1; // Cycle through colors 1-7
    }
    
    stream << "0\n";
    stream << "ENDTAB\n";
    
    stream << "0\n";
    stream << "ENDSEC\n";
}

void DxfWriter::writeEntitiesStart(QTextStream& stream)
{
    stream << "0\n";
    stream << "SECTION\n";
    stream << "2\n";
    stream << "ENTITIES\n";
}

void DxfWriter::writeLwPolyline(QTextStream& stream,
                                 const QVector<QPointF>& points,
                                 bool closed,
                                 const QString& layerName)
{
    if (points.isEmpty()) return;
    
    stream << "0\n";
    stream << "LWPOLYLINE\n";
    
    // Layer
    stream << "8\n";
    stream << layerName << "\n";
    
    // Number of vertices
    stream << "90\n";
    stream << QString::number(points.size()) << "\n";
    
    // Polyline flag: 1 = closed
    stream << "70\n";
    stream << (closed ? "1" : "0") << "\n";
    
    // Write vertices
    for (const QPointF& pt : points) {
        stream << "10\n";
        stream << QString::number(pt.x(), 'f', 6) << "\n";
        stream << "20\n";
        stream << QString::number(pt.y(), 'f', 6) << "\n";
    }
}

void DxfWriter::writeText(QTextStream& stream,
                           double x, double y,
                           double height,
                           const QString& text,
                           const QString& layerName)
{
    stream << "0\n";
    stream << "TEXT\n";
    
    // Layer
    stream << "8\n";
    stream << layerName << "\n";
    
    // Insertion point
    stream << "10\n";
    stream << QString::number(x, 'f', 6) << "\n";
    stream << "20\n";
    stream << QString::number(y, 'f', 6) << "\n";
    stream << "30\n";
    stream << "0.0\n";  // Z = 0
    
    // Text height
    stream << "40\n";
    stream << QString::number(height, 'f', 6) << "\n";
    
    // Text string
    stream << "1\n";
    stream << text << "\n";
}

void DxfWriter::writeEof(QTextStream& stream)
{
    stream << "0\n";
    stream << "ENDSEC\n";
    stream << "0\n";
    stream << "EOF\n";
}

