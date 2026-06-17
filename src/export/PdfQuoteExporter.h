#ifndef PDFQUOTEEXPORTER_H
#define PDFQUOTEEXPORTER_H

#include <QString>
#include <QTableWidget>
#include <QTreeWidget>

/**
 * @brief Render the QuoteDock table to a paginated PDF quote.
 *
 * Header (project name + date) + body (one row per quote line) + footer
 * (subtotal, grand total). Customer-facing CSV alternative.
 */
class PdfQuoteExporter
{
public:
    /**
     * @brief Render the current quote table to the given output path.
     * @param table The QTableWidget instance from QuoteDock.
     * @param totalsText A short string like "Items: 12 | Weight: 480 lb | Total: $1,240".
     * @param projectName Optional project label shown in the header.
     * @param outPath Destination .pdf path. The file is overwritten if it exists.
     * @param errorOut Optional error message on failure.
     * @return true on success.
     */
    static bool exportTable(const QTableWidget* table,
                            const QString& totalsText,
                            const QString& projectName,
                            const QString& outPath,
                            QString* errorOut = nullptr);

    /**
     * @brief Render a tree-shaped quote summary to PDF. Top-level rows are
     *        rendered bold; child rows are rendered indented and lighter.
     */
    static bool exportTree(const QTreeWidget* tree,
                           const QString& totalsText,
                           const QString& projectName,
                           const QString& outPath,
                           QString* errorOut = nullptr);
};

#endif // PDFQUOTEEXPORTER_H
