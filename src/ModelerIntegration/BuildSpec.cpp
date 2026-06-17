#include "BuildSpec.h"
#include "../models/Project.h"
#include "../models/TakeoffItem.h"

#include <QFile>
#include <QTextStream>
#include <QDir>
#include <QDebug>
#include <QStringConverter>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

bool BuildSpec::generate(const Project& project, const QString& jobId, int revision,
                        const QDir& outputDir)
{
    QVector<Item> items = extractHandrailItems(project);
    return generate(jobId, revision, items, outputDir);
}

bool BuildSpec::generate(const QString& jobId, int revision,
                        const QVector<Item>& items, const QDir& outputDir)
{
    // Ensure output directory exists
    if (!outputDir.exists()) {
        if (!QDir().mkpath(outputDir.absolutePath())) {
            qWarning() << "[BuildSpec] Failed to create output directory:" << outputDir.absolutePath();
            return false;
        }
    }

    // Build JSON using nlohmann::json
    json buildspec;
    buildspec["schemaVersion"] = "1.0.0";
    buildspec["jobId"] = jobId.toStdString();
    buildspec["revision"] = revision;
    buildspec["units"] = "in";
    
    json itemsArray = json::array();
    for (const Item& item : items) {
        json itemObj;
        itemObj["type"] = item.type.toStdString();
        itemObj["lengthIn"] = item.lengthIn;
        if (item.heightIn > 0.0) {
            itemObj["heightIn"] = item.heightIn;
        }
        itemsArray.push_back(itemObj);
    }
    buildspec["items"] = itemsArray;

    // Write to file
    QString filePath = outputDir.absoluteFilePath("buildspec.json");
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning() << "[BuildSpec] Failed to open file for writing:" << filePath;
        return false;
    }

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    std::string jsonStr = buildspec.dump(2);  // Pretty print with 2-space indent
    out << QString::fromStdString(jsonStr);
    file.close();

    qInfo() << "[BuildSpec] Generated buildspec.json at" << filePath;
    return true;
}

QVector<BuildSpec::Item> BuildSpec::extractHandrailItems(const Project& project)
{
    QVector<Item> items;
    
    // Get all takeoff items
    QVector<TakeoffItem> takeoffItems = project.takeoffItems();
    
    for (const TakeoffItem& item : takeoffItems) {
        // Check if this is a handrail item
        // We'll consider items with "handrail" in designation or notes as handrails
        QString designation = item.designation().toLower();
        QString notes = item.notes().toLower();
        
        bool isHandrail = designation.contains("handrail") || 
                         designation.contains("rail") ||
                         notes.contains("handrail") ||
                         notes.contains("rail");
        
        if (isHandrail) {
            // Use the length for pricing (handles OCR vs measured)
            double lengthIn = item.getLengthForPricing();
            
            // Default height (could be extracted from notes or other fields in future)
            double heightIn = 42.0;  // Standard handrail height
            
            // Try to extract height from notes if available
            // This is a simple heuristic - could be enhanced
            if (!item.notes().isEmpty()) {
                // Look for patterns like "42in", "42\"", "3'6\"", etc.
                // For now, use default
            }
            
            items.append(Item("handrail", lengthIn, heightIn));
        }
    }
    
    return items;
}

bool BuildSpec::writeJsonFile(const QString& filePath, const QString& jsonContent)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << jsonContent;
    file.close();
    
    return true;
}

QString BuildSpec::escapeJsonString(const QString& str)
{
    // nlohmann::json handles escaping automatically, but this is kept for manual JSON building if needed
    QString result;
    result.reserve(str.length() + 10);
    
    for (QChar ch : str) {
        if (ch == '\\') {
            result += "\\\\";
        } else if (ch == '"') {
            result += "\\\"";
        } else if (ch == '\n') {
            result += "\\n";
        } else if (ch == '\r') {
            result += "\\r";
        } else if (ch == '\t') {
            result += "\\t";
        } else if (ch.unicode() < 0x20) {
            // Control characters
            ushort code = ch.unicode();
            result += QString("\\u%1").arg(code, 4, 16, QLatin1Char('0'));
        } else {
            result += ch;
        }
    }
    
    return result;
}

