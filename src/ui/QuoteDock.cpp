#include "QuoteDock.h"
#include "../export/PdfQuoteExporter.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFileDialog>
#include <QMessageBox>
#include <QFile>
#include <QTextStream>
#include <QMap>
#include <QDebug>
#include <QThread>
#include <QApplication>
#include <QFont>
#include <QBrush>
#include <QVariant>
#include <QSignalBlocker>
#include <cmath>
#include <exception>

QuoteDock::QuoteDock(QWidget* parent)
    : QDockWidget("Quote Summary", parent)
{
    setupUi();
}

QuoteDock::~QuoteDock() = default;

void QuoteDock::setupUi()
{
    m_container = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(m_container);
    mainLayout->setContentsMargins(10, 10, 10, 10);

    // ---- Top controls: page filter + material rate ----
    auto* topLayout = new QHBoxLayout();
    m_currentPageOnlyCheck = new QCheckBox("Current Page Only", m_container);
    m_currentPageOnlyCheck->setToolTip("Show quote summary for current page only");
    connect(m_currentPageOnlyCheck, &QCheckBox::toggled,
            this, &QuoteDock::onCurrentPageOnlyToggled);
    topLayout->addWidget(m_currentPageOnlyCheck);
    topLayout->addStretch();

    topLayout->addWidget(new QLabel("Material Rate:"));
    m_pricePerLbSpin = new QDoubleSpinBox(m_container);
    m_pricePerLbSpin->setRange(0, 999.99);
    m_pricePerLbSpin->setDecimals(2);
    m_pricePerLbSpin->setPrefix("$");
    m_pricePerLbSpin->setSuffix("/lb");
    m_pricePerLbSpin->setValue(0.50);
    m_pricePerLbSpin->setToolTip("Price per pound for material cost calculation");
    topLayout->addWidget(m_pricePerLbSpin);
    connect(m_pricePerLbSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &QuoteDock::onPriceChanged);
    mainLayout->addLayout(topLayout);

    // ---- Tree ----
    m_tree = new QTreeWidget(m_container);
    m_tree->setColumnCount(7);
    m_tree->setHeaderLabels({
        "Designation", "Count", "Total", "Rate", "Weight (lb)", "$/lb", "Cost ($)"
    });
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setRootIsDecorated(true);
    m_tree->setExpandsOnDoubleClick(true);
    m_tree->setAnimated(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setIndentation(18);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c = 1; c < 7; ++c) {
        m_tree->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    }
    connect(m_tree, &QTreeWidget::itemSelectionChanged,
            this, &QuoteDock::onTreeSelectionChanged);
    mainLayout->addWidget(m_tree, 1);

    // ---- Totals + export row ----
    auto* bottomLayout = new QHBoxLayout();
    m_totalQtyLabel = new QLabel("Items: 0", m_container);
    m_totalQtyLabel->setStyleSheet("font-weight: bold;");
    bottomLayout->addWidget(m_totalQtyLabel);
    bottomLayout->addSpacing(20);

    m_totalWeightLabel = new QLabel("Total Weight: 0 lb", m_container);
    m_totalWeightLabel->setStyleSheet("font-weight: bold;");
    bottomLayout->addWidget(m_totalWeightLabel);
    bottomLayout->addSpacing(20);

    m_totalCostLabel = new QLabel("Total Cost: $0.00", m_container);
    m_totalCostLabel->setStyleSheet("font-weight: bold; font-size: 14px; color: #2a7;");
    bottomLayout->addWidget(m_totalCostLabel);
    bottomLayout->addStretch();

    m_exportCsvButton = new QPushButton("Export CSV...", m_container);
    connect(m_exportCsvButton, &QPushButton::clicked, this, &QuoteDock::onExportCsv);
    bottomLayout->addWidget(m_exportCsvButton);

    m_exportPdfButton = new QPushButton("Export PDF...", m_container);
    connect(m_exportPdfButton, &QPushButton::clicked, this, &QuoteDock::onExportPdf);
    bottomLayout->addWidget(m_exportPdfButton);

    mainLayout->addLayout(bottomLayout);
    setWidget(m_container);
}

void QuoteDock::updateFromProject(Project* project)
{
    if (!m_tree) return;
    m_cachedProject = project;

    if (!project || !project->isOpen()) {
        m_tree->clear();
        updateTotals(0, 0, 0);
        emit quoteRowItemsSelected(QSet<int>());
        return;
    }

    QString pageFilter;
    if (m_currentPageOnlyCheck && m_currentPageOnlyCheck->isChecked() && !m_currentPageId.isEmpty()) {
        pageFilter = m_currentPageId;
    }

    try {
        Project::QuoteSummarySnapshot snapshot = project->snapshotForQuoteSummary();
        const double pricePerLb = m_pricePerLbSpin ? m_pricePerLbSpin->value() : 0.0;
        updateFromSnapshot(snapshot, pricePerLb, pageFilter);
    } catch (const std::exception& e) {
        qWarning() << "[QuoteDock] Exception in updateFromProject:" << e.what();
        m_tree->clear();
        updateTotals(0, 0, 0);
    } catch (...) {
        qWarning() << "[QuoteDock] Unknown exception in updateFromProject";
        m_tree->clear();
        updateTotals(0, 0, 0);
    }
}

double QuoteDock::materialPricePerLb() const
{
    return m_pricePerLbSpin ? m_pricePerLbSpin->value() : 0.0;
}

void QuoteDock::setMaterialPricePerLb(double pricePerLb)
{
    if (!m_pricePerLbSpin) return;
    m_pricePerLbSpin->blockSignals(true);
    m_pricePerLbSpin->setValue(pricePerLb);
    m_pricePerLbSpin->blockSignals(false);
}

bool QuoteDock::isCurrentPageOnly() const
{
    return m_currentPageOnlyCheck && m_currentPageOnlyCheck->isChecked();
}

void QuoteDock::setAssemblyFilter(int assemblyId)
{
    if (m_assemblyFilter == assemblyId) return;
    m_assemblyFilter = assemblyId;
    updateFromProject(m_cachedProject);
}

void QuoteDock::setAssemblies(const QVector<Assembly>& assemblies)
{
    m_assemblies = assemblies;
}

void QuoteDock::setPriceBook(const PriceBook& pb)
{
    m_priceBook = pb;
}

namespace {
QString formatFeet(double inches)
{
    if (!std::isfinite(inches) || inches <= 0) return "--";
    return QString::number(inches / 12.0, 'f', 2);
}
QVariantList toVariantList(const QSet<int>& s)
{
    QVariantList out;
    out.reserve(s.size());
    for (int id : s) out.append(id);
    return out;
}
} // namespace

void QuoteDock::updateFromSnapshot(const Project::QuoteSummarySnapshot& snapshot,
                                   double pricePerLb,
                                   const QString& pageFilter)
{
    if (!m_tree) return;
    Q_ASSERT(QThread::currentThread() == qApp->thread());

    // Aggregate per-designation groups for standalone items.
    struct DesignationGroup {
        QString designation;
        int qty = 0;
        double totalLengthFt = 0.0;
        double wLbPerFt = 0.0;
        double totalWeightLb = 0.0;
        double totalCost = 0.0;
        QSet<int> itemIds;
        bool isAreaMaterial = false;  // true for MESH/PLATE rows -> show sqft
        bool isCount = false;         // true for Count rows -> show EA
        QString shapeType;
    };
    QMap<QString, DesignationGroup> groups;

    // Aggregate per-assembly rollups.
    struct AssemblyRollup {
        QString mark;
        int assemblyQty = 1;
        double perPieceLengthFt = 0.0;
        double perPieceWeightLb = 0.0;
        double perPieceCost = 0.0;
        int pieceCount = 0;
        // Each child: itemId, designation, lengthFt, lbPerFt, weight, cost
        struct Child {
            int itemId = 0;
            QString designation;
            int qty = 1;
            double lengthFt = 0.0;
            double lbPerFt = 0.0;
            double weightLb = 0.0;
            double cost = 0.0;
            bool isCount = false;
        };
        QVector<Child> children;
        QSet<int> itemIds;
    };
    QMap<int, AssemblyRollup> rollups;
    for (const Assembly& a : m_assemblies) {
        AssemblyRollup r;
        r.mark = a.mark();
        r.assemblyQty = a.qty();
        rollups.insert(a.id(), r);
    }

    // One pass over snapshot items.
    for (const TakeoffItem& item : snapshot.items) {
        if (!pageFilter.isEmpty() && item.pageId() != pageFilter) continue;
        // Assembly filter — when set, drop items not in the target assembly
        // so the user gets a "just this folder" view of the quote.
        if (m_assemblyFilter >= 0 && item.assemblyId() != m_assemblyFilter) continue;
        const int itemQty = item.qty() > 0 ? item.qty() : 1;
        const double rawSize = item.getLengthForPricing();  // sqin for Area, in for Line/Polyline
        const bool isArea = (item.kind() == TakeoffItem::Area);
        const bool isCount = (item.kind() == TakeoffItem::Count);
        const QString shapeType = (item.shapeId() > 0)
            ? snapshot.shapeTypes.value(item.shapeId(), QString())
            : QString();

        double pieceLengthFt = 0.0;   // Linear: ft. Area: sqft (kept in same column for display).
        double pieceWeight = 0.0;
        double pieceCost = 0.0;
        double rateColumn = 0.0;       // What to show in the lb/ft column.

        if (isArea) {
            const double sqft = (rawSize > 0 && std::isfinite(rawSize))
                ? (rawSize / 144.0) * itemQty : 0.0;
            pieceLengthFt = sqft;
            if (shapeType == QStringLiteral("MESH")) {
                const double ratePerSqft = snapshot.shapeRatesSqft.value(item.shapeId(), 0.0);
                pieceCost   = sqft * ratePerSqft;
                pieceWeight = 0.0;  // mesh sold by area, not weight
                rateColumn  = ratePerSqft;  // shown in lb/ft slot as $/sqft for mesh
            } else if (shapeType == QStringLiteral("PLATE")) {
                const double lbPerSqft = snapshot.shapeWeights.value(item.shapeId(), 0.0);
                pieceWeight = sqft * lbPerSqft;
                pieceCost   = pieceWeight * pricePerLb;
                rateColumn  = lbPerSqft;
            }
        } else {
            const double lengthIn = rawSize;
            pieceLengthFt = (lengthIn > 0 && std::isfinite(lengthIn))
                ? (lengthIn / 12.0) * itemQty : 0.0;
            const double lbPerFt = (item.shapeId() > 0)
                ? snapshot.shapeWeights.value(item.shapeId(), 0.0) : 0.0;
            pieceWeight = pieceLengthFt * lbPerFt;
            pieceCost   = pieceWeight * pricePerLb;
            rateColumn  = lbPerFt;
        }

        if (item.assemblyId() > 0 && rollups.contains(item.assemblyId())) {
            AssemblyRollup& r = rollups[item.assemblyId()];
            r.pieceCount += itemQty;
            if (item.id() > 0) r.itemIds.insert(item.id());
            r.perPieceLengthFt += pieceLengthFt;
            r.perPieceWeightLb += pieceWeight;
            r.perPieceCost     += pieceCost;
            AssemblyRollup::Child child;
            child.itemId      = item.id();
            child.designation = item.designation().isEmpty()
                ? QStringLiteral("(no designation)")
                : item.designation();
            child.qty       = itemQty;
            child.lengthFt  = pieceLengthFt;
            child.lbPerFt   = rateColumn;
            child.weightLb  = pieceWeight;
            child.cost      = pieceCost;
            child.isCount   = isCount;
            r.children.append(child);
            continue;
        }

        const QString key = item.designation().isEmpty() ? "(No designation)" : item.designation();
        if (!groups.contains(key)) {
            groups[key].designation = key;
            groups[key].wLbPerFt = rateColumn;
            groups[key].isAreaMaterial = isArea;
            groups[key].isCount = isCount;
            groups[key].shapeType = shapeType;
        }
        DesignationGroup& g = groups[key];
        g.qty += itemQty;
        if (item.id() > 0) g.itemIds.insert(item.id());
        g.totalLengthFt += pieceLengthFt;
        g.totalWeightLb += pieceWeight;
        g.totalCost     += pieceCost;
    }

    // Remember the previously selected key + expansion state.
    const QString previouslySelected = selectedRowDesignation();
    QSet<QString> previouslyExpanded;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = m_tree->topLevelItem(i);
        if (top && top->isExpanded()) {
            previouslyExpanded.insert(top->data(0, RoleKey).toString());
        }
    }

    m_tree->blockSignals(true);
    m_tree->clear();

    static const QBrush UNASSIGNED_BRUSH(QColor(255, 244, 196));
    static const QBrush ASSEMBLY_BRUSH(QColor(220, 240, 255));

    // ---- Order: (No designation) first, then alphabetical designations, then assembly rollups ----
    const QString UNASSIGNED_KEY = QStringLiteral("(No designation)");
    QStringList orderedKeys;
    if (groups.contains(UNASSIGNED_KEY)) orderedKeys.append(UNASSIGNED_KEY);
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
        if (it.key() != UNASSIGNED_KEY) orderedKeys.append(it.key());
    }

    double grandTotalWeight = 0.0, grandTotalCost = 0.0;
    int grandTotalQty = 0;
    QTreeWidgetItem* nodeToRestore = nullptr;

    for (const QString& key : orderedKeys) {
        const DesignationGroup& g = groups[key];
        const bool isUnassigned = (key == UNASSIGNED_KEY);

        // Unit-aware formatting.
        QString totalStr, rateStr, weightStr;
        if (g.isCount) {
            totalStr  = QString("%1 EA").arg(g.qty);
            rateStr   = "--";
            weightStr = "--";
        } else if (g.isAreaMaterial) {
            totalStr = std::isfinite(g.totalLengthFt)
                ? QString("%1 sqft").arg(g.totalLengthFt, 0, 'f', 2) : "0 sqft";
            if (g.shapeType == "MESH") {
                rateStr = g.wLbPerFt > 0
                    ? QString("$%1/sqft").arg(g.wLbPerFt, 0, 'f', 2) : "--";
                weightStr = "--";  // mesh has no weight contribution
            } else {  // PLATE
                rateStr = g.wLbPerFt > 0
                    ? QString("%1 lb/sqft").arg(g.wLbPerFt, 0, 'f', 2) : "--";
                weightStr = (g.totalWeightLb > 0 && std::isfinite(g.totalWeightLb))
                    ? QString::number(g.totalWeightLb, 'f', 1) : "-";
            }
        } else {
            totalStr = std::isfinite(g.totalLengthFt)
                ? QString("%1 ft").arg(g.totalLengthFt, 0, 'f', 2) : "0 ft";
            rateStr = g.wLbPerFt > 0
                ? QString("%1 lb/ft").arg(g.wLbPerFt, 0, 'f', 2) : "-";
            weightStr = (g.totalWeightLb > 0 && std::isfinite(g.totalWeightLb))
                ? QString::number(g.totalWeightLb, 'f', 1) : "-";
        }

        auto* node = new QTreeWidgetItem(m_tree);
        node->setText(0, g.designation);
        node->setText(1, QString::number(g.qty));
        node->setText(2, totalStr);
        node->setText(3, rateStr);
        node->setText(4, weightStr);
        node->setText(5, QString::number(pricePerLb, 'f', 2));
        node->setText(6, (g.totalCost > 0 && std::isfinite(g.totalCost))
                        ? QString::number(g.totalCost, 'f', 2) : "-");
        node->setData(0, RoleKey, g.designation);
        node->setData(0, RoleItemIds, toVariantList(g.itemIds));
        node->setData(0, RoleIsAssembly, false);
        node->setData(0, RoleIsUnassigned, isUnassigned);
        if (isUnassigned) {
            QFont bold = node->font(0); bold.setBold(true);
            node->setFont(0, bold);
            for (int c = 0; c < 7; ++c) {
                node->setBackground(c, UNASSIGNED_BRUSH);
                node->setToolTip(c,
                    "These items were drawn but no steel shape was picked yet.\n"
                    "Fix it: multi-select them in the items panel, right-click, "
                    "and pick 'Set Designation...'.");
            }
        }
        if (std::isfinite(g.totalWeightLb)) grandTotalWeight += g.totalWeightLb;
        if (std::isfinite(g.totalCost))     grandTotalCost   += g.totalCost;
        grandTotalQty += g.qty;
        if (g.designation == previouslySelected) nodeToRestore = node;
    }

    // Assembly rollup rows (with children showing the breakdown).
    for (auto it = rollups.cbegin(); it != rollups.cend(); ++it) {
        const AssemblyRollup& r = it.value();
        if (r.pieceCount == 0) continue;  // hide empty assemblies
        const double totalLengthFt = r.perPieceLengthFt * r.assemblyQty;
        const double totalWeightLb = r.perPieceWeightLb * r.assemblyQty;
        const double totalCost     = r.perPieceCost     * r.assemblyQty;

        auto* node = new QTreeWidgetItem(m_tree);
        node->setText(0, QString("%1 (assembly)").arg(r.mark));
        node->setText(1, QString::number(r.assemblyQty));
        node->setText(2, std::isfinite(totalLengthFt) ? QString::number(totalLengthFt, 'f', 2) : "0.00");
        node->setText(3, "--");
        node->setText(4, std::isfinite(totalWeightLb) ? QString::number(totalWeightLb, 'f', 1) : "0.0");
        node->setText(5, QString::number(pricePerLb, 'f', 2));
        node->setText(6, std::isfinite(totalCost) ? QString::number(totalCost, 'f', 2) : "0.00");
        node->setData(0, RoleKey, r.mark);
        node->setData(0, RoleItemIds, toVariantList(r.itemIds));
        node->setData(0, RoleIsAssembly, true);
        node->setData(0, RoleIsUnassigned, false);
        QFont bold = node->font(0); bold.setBold(true);
        node->setFont(0, bold);
        for (int c = 0; c < 7; ++c) {
            node->setBackground(c, ASSEMBLY_BRUSH);
        }
        node->setToolTip(0, QString(
            "Assembly: %1\n%2 piece(s) per assembly x qty %3 = %4 total pieces.\n"
            "Expand to see the breakdown. Click any child to highlight just that "
            "piece on the PDF.")
            .arg(r.mark).arg(r.pieceCount / qMax(1, r.assemblyQty))
            .arg(r.assemblyQty).arg(r.pieceCount));

        // Children: one row per TakeoffItem inside the assembly.
        for (const AssemblyRollup::Child& c : r.children) {
            auto* child = new QTreeWidgetItem(node);
            child->setText(0, c.designation);
            child->setText(1, QString::number(c.qty));
            child->setText(2, c.isCount ? QString("%1 EA").arg(c.qty)
                                        : QString::number(c.lengthFt, 'f', 2));
            child->setText(3, c.isCount ? QStringLiteral("--")
                                        : (c.lbPerFt > 0 ? QString::number(c.lbPerFt, 'f', 2) : "-"));
            child->setText(4, c.isCount ? QStringLiteral("--")
                                        : (c.weightLb > 0 ? QString::number(c.weightLb, 'f', 1) : "-"));
            child->setText(5, QString::number(pricePerLb, 'f', 2));
            child->setText(6, c.cost > 0 ? QString::number(c.cost, 'f', 2) : "-");
            QSet<int> oneId;
            if (c.itemId > 0) oneId.insert(c.itemId);
            child->setData(0, RoleKey, QString("%1::%2").arg(r.mark).arg(c.itemId));
            child->setData(0, RoleItemIds, toVariantList(oneId));
            child->setData(0, RoleIsAssembly, false);
            child->setData(0, RoleIsUnassigned, false);
        }

        if (std::isfinite(totalWeightLb)) grandTotalWeight += totalWeightLb;
        if (std::isfinite(totalCost))     grandTotalCost   += totalCost;
        grandTotalQty += r.pieceCount * r.assemblyQty;
        if (r.mark == previouslySelected) nodeToRestore = node;

        // Restore expand state.
        if (previouslyExpanded.contains(r.mark)) node->setExpanded(true);
    }

    m_tree->blockSignals(false);

    if (nodeToRestore) {
        m_tree->setCurrentItem(nodeToRestore);
    } else if (!previouslySelected.isEmpty()) {
        m_tree->clearSelection();
        emit quoteRowItemsSelected(QSet<int>());
    }

    updateTotals(grandTotalWeight, grandTotalCost, grandTotalQty);
}

QString QuoteDock::selectedRowDesignation() const
{
    if (!m_tree) return QString();
    QTreeWidgetItem* node = m_tree->currentItem();
    if (!node) return QString();
    return node->data(0, RoleKey).toString();
}

QSet<int> QuoteDock::collectItemIdsForNode(QTreeWidgetItem* node) const
{
    QSet<int> out;
    if (!node) return out;
    const QVariantList ids = node->data(0, RoleItemIds).toList();
    for (const QVariant& v : ids) out.insert(v.toInt());
    return out;
}

QSet<int> QuoteDock::selectedRowItemIds() const
{
    QSet<int> out;
    if (!m_tree) return out;
    const QList<QTreeWidgetItem*> selected = m_tree->selectedItems();
    for (QTreeWidgetItem* node : selected) {
        out.unite(collectItemIdsForNode(node));
    }
    return out;
}

void QuoteDock::onTreeSelectionChanged()
{
    if (m_syncingSelection) return;  // suppress while mirroring inbound
    emit quoteRowItemsSelected(selectedRowItemIds());
}

void QuoteDock::selectRowForItems(const QSet<int>& itemIds)
{
    if (!m_tree) return;
    if (m_syncingSelection) return;
    if (itemIds.isEmpty()) {
        m_syncingSelection = true;
        QSignalBlocker blocker(m_tree);
        m_tree->clearSelection();
        m_syncingSelection = false;
        return;
    }

    // Walk top-level rows + their children. Score each node by intersection
    // size; prefer a row that contains ALL inbound ids; fall back to the row
    // with the largest intersection.
    QTreeWidgetItem* bestNode = nullptr;
    int bestScore = 0;
    bool bestIsFullCover = false;

    auto evaluate = [&](QTreeWidgetItem* node) {
        const QSet<int> nodeIds = collectItemIdsForNode(node);
        if (nodeIds.isEmpty()) return;
        QSet<int> inter = nodeIds;
        inter.intersect(itemIds);
        const int score = inter.size();
        if (score == 0) return;
        const bool fullCover = inter.size() == itemIds.size();
        // Prefer full cover; among full covers prefer the smallest (most
        // specific) node; among partial matches prefer the largest intersection.
        if (fullCover && !bestIsFullCover) {
            bestNode = node; bestScore = score; bestIsFullCover = true;
        } else if (fullCover && bestIsFullCover) {
            if (nodeIds.size() < collectItemIdsForNode(bestNode).size()) {
                bestNode = node; bestScore = score;
            }
        } else if (!bestIsFullCover && score > bestScore) {
            bestNode = node; bestScore = score;
        }
    };

    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = m_tree->topLevelItem(i);
        if (!top) continue;
        evaluate(top);
        for (int c = 0; c < top->childCount(); ++c) {
            evaluate(top->child(c));
        }
    }

    m_syncingSelection = true;
    QSignalBlocker blocker(m_tree);
    m_tree->clearSelection();
    if (bestNode) {
        if (QTreeWidgetItem* parent = bestNode->parent()) {
            if (!parent->isExpanded()) parent->setExpanded(true);
        }
        m_tree->setCurrentItem(bestNode);
        bestNode->setSelected(true);
        m_tree->scrollToItem(bestNode);
    }
    m_syncingSelection = false;
}

void QuoteDock::updateTotals(double totalWeight, double totalCost, int totalQty)
{
    m_totalQtyLabel->setText(QString("Items: %1").arg(totalQty));
    m_totalWeightLabel->setText(QString("Total Weight: %1 lb").arg(totalWeight, 0, 'f', 1));
    m_totalCostLabel->setText(QString("Total Cost: $%1").arg(totalCost, 0, 'f', 2));
}

void QuoteDock::onPriceChanged()
{
    if (m_cachedProject) updateFromProject(m_cachedProject);
    emit materialPriceChanged(m_pricePerLbSpin->value());
}

void QuoteDock::onCurrentPageOnlyToggled(bool checked)
{
    if (m_cachedProject) updateFromProject(m_cachedProject);
    emit currentPageOnlyChanged(checked);
}

void QuoteDock::onExportCsv()
{
    QString filePath = QFileDialog::getSaveFileName(
        this, "Export Quote Summary", QString(),
        "CSV Files (*.csv);;All Files (*)");
    if (filePath.isEmpty()) return;
    if (!filePath.endsWith(".csv", Qt::CaseInsensitive)) filePath += ".csv";

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::critical(this, "Export Error",
            QString("Cannot open file for writing: %1").arg(file.errorString()));
        return;
    }
    QTextStream out(&file);
    out << "Level,Designation,Qty,Total (ft),lb/ft,Weight (lb),$/lb,Cost ($)\n";

    auto writeRow = [&out](const QString& level, QTreeWidgetItem* node) {
        QStringList fields;
        fields << level;
        for (int c = 0; c < 7; ++c) {
            QString t = node->text(c);
            if (t.contains(',') || t.contains('"')) {
                t = "\"" + t.replace("\"", "\"\"") + "\"";
            }
            fields << t;
        }
        out << fields.join(",") << "\n";
    };

    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = m_tree->topLevelItem(i);
        if (!top) continue;
        writeRow("ROW", top);
        for (int c = 0; c < top->childCount(); ++c) {
            writeRow("  child", top->child(c));
        }
    }

    out << "\n";
    out << "Material Rate:,$" << QString::number(m_pricePerLbSpin->value(), 'f', 2) << "/lb\n";
    out << m_totalQtyLabel->text() << "\n";
    out << m_totalWeightLabel->text() << "\n";
    out << m_totalCostLabel->text() << "\n";
    file.close();

    QMessageBox::information(this, "Export Complete",
        QString("Quote summary exported to:\n%1").arg(filePath));
}

void QuoteDock::onExportPdf()
{
    const QString path = QFileDialog::getSaveFileName(
        this, "Export Quote PDF", QString(), "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    const QString totalsLine = QString("%1   |   %2   |   %3")
        .arg(m_totalQtyLabel->text(), m_totalWeightLabel->text(), m_totalCostLabel->text());
    QString err;
    if (!PdfQuoteExporter::exportTree(m_tree, totalsLine, QString(), path, &err)) {
        QMessageBox::warning(this, "Export failed", err);
        return;
    }
    QMessageBox::information(this, "Export Complete",
        QString("Quote PDF saved to:\n%1").arg(path));
}
