#ifndef TRADELENSMODELS_H
#define TRADELENSMODELS_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <QRectF>
#include <QJsonObject>
#include <QJsonArray>

/**
 * @brief A saved keyword list for searching PDFs.
 * 
 * Simple and direct: a name and a list of keywords to search for.
 * Example: "Railings" -> ["RAILING", "GUARDRAIL", "HANDRAIL", "RAIL", "BALUSTER"]
 */
struct KeywordList {
    QString id;
    QString name;           // Display name, e.g., "Railings"
    QStringList keywords;   // Keywords to search for
    
    QJsonObject toJson() const {
        QJsonObject obj;
        obj["id"] = id;
        obj["name"] = name;
        obj["keywords"] = QJsonArray::fromStringList(keywords);
        return obj;
    }
    
    static KeywordList fromJson(const QJsonObject& obj) {
        KeywordList k;
        k.id = obj["id"].toString();
        k.name = obj["name"].toString();
        
        QJsonArray arr = obj["keywords"].toArray();
        for (const QJsonValue& v : arr) {
            k.keywords.append(v.toString().toUpper());
        }
        return k;
    }
};

/**
 * @brief A single keyword match found in the PDF.
 * 
 * Simple: page number, what keyword was found, and where (bounding box).
 */
struct KeywordMatch {
    int page = 0;           // Page index (0-based)
    QString keyword;        // The keyword that was matched
    QRectF bbox;            // Bounding box (accurate, from findTextRects)
    
    QJsonObject toJson() const {
        QJsonObject obj;
        obj["page"] = page;
        obj["keyword"] = keyword;
        obj["x"] = bbox.x();
        obj["y"] = bbox.y();
        obj["w"] = bbox.width();
        obj["h"] = bbox.height();
        return obj;
    }
    
    static KeywordMatch fromJson(const QJsonObject& obj) {
        KeywordMatch m;
        m.page = obj["page"].toInt();
        m.keyword = obj["keyword"].toString();
        m.bbox = QRectF(obj["x"].toDouble(), obj["y"].toDouble(),
                        obj["w"].toDouble(), obj["h"].toDouble());
        return m;
    }
};

// ============================================================================
// Legacy types kept for compatibility during transition
// These can be removed once all code is updated
// ============================================================================

// Alias for backwards compatibility
using LensTemplate = KeywordList;
using TradeLensFinding = KeywordMatch;

// Legacy hit type (no longer used)
enum class TradeLensHitType {
    Primary,
    Secondary,
    Exclude,
    Dimension,
    DetailRef,
    MemberPattern
};

// Legacy scan options (simplified)
struct TradeLensScanOptions {
    int maxFindings = 500;  // Maximum matches to return
    int renderDpi = 150;    // DPI for coordinate system
};

#endif // TRADELENSMODELS_H
