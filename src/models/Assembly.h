#ifndef ASSEMBLY_H
#define ASSEMBLY_H

#include <QString>

/**
 * @brief A user-named container for takeoff items (file-explorer "folder").
 *
 * An assembly groups one or more drawn items under a piecemark like
 * "MeshPanel-1". The user supplies a stem name ("MeshPanel") and the
 * app auto-suffixes the next free integer. Quantity is the number of
 * identical assemblies in the bid (e.g., 12 panels of this type).
 *
 * Persisted via the `assemblies` SQLite table. Items reference their
 * assembly through `takeoff_items.assembly_id`.
 */
class Assembly
{
public:
    Assembly() = default;

    int id() const { return m_id; }
    void setId(int id) { m_id = id; }

    QString pageId() const { return m_pageId; }
    void setPageId(const QString& p) { m_pageId = p; }

    QString name() const { return m_name; }
    void setName(const QString& n) { m_name = n; }

    QString mark() const { return m_mark; }
    void setMark(const QString& m) { m_mark = m; }

    int qty() const { return m_qty; }
    void setQty(int q) { m_qty = q > 0 ? q : 1; }

    QString notes() const { return m_notes; }
    void setNotes(const QString& n) { m_notes = n; }

    /**
     * @brief Display label suitable for the tree widget and QuoteDock.
     *        Example: "MeshPanel-1 [qty: 12]" or just "MeshPanel-1" when qty=1.
     */
    QString displayLabel() const;

private:
    int m_id = -1;
    QString m_pageId;     // Optional — empty = project-wide.
    QString m_name;       // User-given stem, e.g., "MeshPanel".
    QString m_mark;       // Full unique mark, e.g., "MeshPanel-1".
    int m_qty = 1;
    QString m_notes;
};

#endif // ASSEMBLY_H
