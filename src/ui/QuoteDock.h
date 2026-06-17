#ifndef QUOTEDOCK_H
#define QUOTEDOCK_H

#include <QDockWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QVector>

#include "../models/Project.h"
#include "../models/TakeoffItem.h"
#include "../models/Assembly.h"
#include "../models/PriceBook.h"

/**
 * @brief Dock widget for quote summary display with weight/cost calculations.
 *
 * Tree-view layout. Top-level rows:
 *   - One per non-empty designation group (standalone items rolled by shape)
 *   - One per non-empty assembly (assembly rollup)
 *   - "(No designation)" pinned at the top in yellow for un-priced items
 *
 * Assembly rows expand to show one child per TakeoffItem inside the assembly,
 * with that piece's individual length / weight / cost. Click an expanded
 * child to highlight just that line on the PDF.
 *
 * Columns: Designation | Count | Total (ft) | lb/ft | Weight (lb) | $/lb | Cost ($)
 */
class QuoteDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit QuoteDock(QWidget* parent = nullptr);
    ~QuoteDock();

    void updateFromProject(Project* project);
    void updateFromSnapshot(const Project::QuoteSummarySnapshot& snapshot,
                            double pricePerLb,
                            const QString& pageFilter = QString());

    double materialPricePerLb() const;
    void setMaterialPricePerLb(double pricePerLb);

    void setAssemblies(const QVector<Assembly>& assemblies);
    void setPriceBook(const PriceBook& pb);

    bool isCurrentPageOnly() const;

signals:
    void materialPriceChanged(double pricePerLb);
    void currentPageOnlyChanged(bool currentPageOnly);

    /**
     * @brief Emitted when the user changes selection in the tree.
     * @param itemIds Union of TakeoffItem IDs covered by the selected node(s).
     */
    void quoteRowItemsSelected(const QSet<int>& itemIds);

public:
    QString selectedRowDesignation() const;
    QSet<int> selectedRowItemIds() const;

    // Task 2 (mirror): select the quote row whose item-ids best match the
    // given set. "Best match" = the first top-level row whose item-id set
    // contains any of the target ids (and prefer one that contains ALL of
    // them, if such a row exists). Clears prior selection. No-op if nothing
    // matches.
    void selectRowForItems(const QSet<int>& itemIds);

private slots:
    void onExportCsv();
    void onExportPdf();
    void onPriceChanged();
    void onCurrentPageOnlyToggled(bool checked);
    void onTreeSelectionChanged();

private:
    void setupUi();
    void updateTotals(double totalWeight, double totalCost, int totalQty);

    // userData roles on QTreeWidgetItem so we can resolve back to data later
    static constexpr int RoleKey      = Qt::UserRole + 1;   // QString: designation or assembly mark
    static constexpr int RoleItemIds  = Qt::UserRole + 2;   // QVariantList of ints
    static constexpr int RoleIsAssembly = Qt::UserRole + 3; // bool
    static constexpr int RoleIsUnassigned = Qt::UserRole + 4; // bool

    QSet<int> collectItemIdsForNode(QTreeWidgetItem* node) const;

    QWidget* m_container = nullptr;

    QTreeWidget* m_tree = nullptr;

    QCheckBox* m_currentPageOnlyCheck = nullptr;
    QDoubleSpinBox* m_pricePerLbSpin = nullptr;

    QLabel* m_totalWeightLabel = nullptr;
    QLabel* m_totalCostLabel = nullptr;
    QLabel* m_totalQtyLabel = nullptr;

    QPushButton* m_exportCsvButton = nullptr;
    QPushButton* m_exportPdfButton = nullptr;

    Project* m_cachedProject = nullptr;
    QString m_currentPageId;

    PriceBook m_priceBook;
    QVector<Assembly> m_assemblies;

    // Task 2 recursion guard for mirror selection
    bool m_syncingSelection = false;

    // Assembly filter: when >= 0, the quote summary only shows items that
    // belong to that assembly (rolled-up rows and standalone designations
    // get filtered). -1 = no filter (default: show everything).
    int m_assemblyFilter = -1;

public:
    /**
     * @brief Filter the quote summary to a single assembly.
     * @param assemblyId Assembly id to filter to, or -1 to clear the filter.
     *
     * Triggers an immediate rebuild of the tree. Used by MainWindow when
     * the user picks an assembly folder in the items panel: the quote
     * dock then shows ONLY that folder's contents, not the whole project.
     */
    void setAssemblyFilter(int assemblyId);
    int assemblyFilter() const { return m_assemblyFilter; }
};

#endif // QUOTEDOCK_H
