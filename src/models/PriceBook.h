#ifndef PRICEBOOK_H
#define PRICEBOOK_H

#include <QString>
#include <QVector>
#include "PriceBookItem.h"

/**
 * @brief In-memory price book loaded from pricebook.json.
 *
 * Lookup table for non-steel pricing (mesh, labor, etc.). Steel still uses
 * the existing per-lb global from QuoteDock as a fallback. Saved as JSON in
 * %APPDATA%/BlueprintTakeoff/pricebook.json so the user can edit live.
 */
class PriceBook
{
public:
    PriceBook() = default;

    const QVector<PriceBookItem>& items() const { return m_items; }
    QVector<PriceBookItem>& items() { return m_items; }

    /**
     * @brief Find an entry by code. Empty PriceBookItem returned when missing
     *        (rate=0.0, type=Unknown).
     */
    PriceBookItem findByCode(const QString& code) const;

    /**
     * @brief Load JSON from disk. Returns false on parse failure.
     *        Existing items are replaced.
     */
    bool loadFromFile(const QString& path, QString* errorOut = nullptr);

    /**
     * @brief Save JSON to disk. Returns false on write failure.
     */
    bool saveToFile(const QString& path, QString* errorOut = nullptr) const;

    /**
     * @brief Build a default price book with industry placeholder rates.
     *        Used as the seed when no pricebook.json exists yet.
     */
    static PriceBook defaultPriceBook();

    /**
     * @brief Resolve the file path used for user-editable pricebook.json.
     *        Falls back to QStandardPaths::AppDataLocation.
     */
    static QString userPriceBookPath();

private:
    QVector<PriceBookItem> m_items;
};

#endif // PRICEBOOK_H
