#include "MeasurementPanel.h"

#include <QHeaderView>
#include <QMenu>
#include <QAction>
#include <QStyle>
#include <QCompleter>
#include <QStringListModel>
#include <QSignalBlocker>

MeasurementPanel::MeasurementPanel(QWidget* parent)
    : QWidget(parent)
{
    setupUi();
}

MeasurementPanel::~MeasurementPanel() = default;

void MeasurementPanel::setupUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);
    root->setSpacing(3);

    // ---- Compact top toolbar: [Drawing into ▼] [+] | [Shape ▼] ----
    auto* topBar = new QHBoxLayout();
    topBar->setSpacing(4);

    m_activeAssemblyCombo = new QComboBox(this);
    m_activeAssemblyCombo->setToolTip(
        "All new measurements you draw will be attached to this assembly.\n"
        "Switch to 'Standalone' for ungrouped work.");
    m_activeAssemblyCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_activeAssemblyCombo->setMinimumContentsLength(8);
    connect(m_activeAssemblyCombo,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MeasurementPanel::onActiveAssemblyComboChanged);
    topBar->addWidget(m_activeAssemblyCombo, 1);

    m_newAssemblyBtn = new QPushButton("+", this);
    m_newAssemblyBtn->setToolTip("Create a new assembly (folder).");
    m_newAssemblyBtn->setFixedWidth(24);
    connect(m_newAssemblyBtn, &QPushButton::clicked, this,
            [this]() { emit newAssemblyRequested(); });
    topBar->addWidget(m_newAssemblyBtn);

    auto* sep = new QLabel("|", this);
    sep->setStyleSheet("color: #aaa;");
    topBar->addWidget(sep);

    m_activeShapeCombo = new QComboBox(this);
    m_activeShapeCombo->setEditable(true);
    m_activeShapeCombo->setInsertPolicy(QComboBox::NoInsert);
    m_activeShapeCombo->addItem("(none)", QString());
    m_activeShapeCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_activeShapeCombo->setMinimumContentsLength(8);
    m_activeShapeCombo->setToolTip(
        "Designation new lines auto-tag with. Pick from the dropdown or type "
        "a designation. '(none)' = blank lines that you set the shape on "
        "per-item via the Properties panel.");
    if (auto* completer = m_activeShapeCombo->completer()) {
        completer->setCaseSensitivity(Qt::CaseInsensitive);
        completer->setFilterMode(Qt::MatchContains);
    }
    connect(m_activeShapeCombo, &QComboBox::currentTextChanged,
            this, &MeasurementPanel::onActiveShapeComboChanged);
    topBar->addWidget(m_activeShapeCombo, 1);
    root->addLayout(topBar);

    // ---- Search filter ----
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText("Search...");
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged,
            this, &MeasurementPanel::onSearchTextChanged);
    root->addWidget(m_searchEdit);

    // ---- Tree (file-explorer style) ----
    m_tree = new AssemblyTreeWidget(this);
    m_tree->setColumnCount(2);
    m_tree->setHeaderLabels({"Item / Assembly", "Length / Qty"});
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setRootIsDecorated(true);
    m_tree->setItemsExpandable(true);
    m_tree->setExpandsOnDoubleClick(true);  // double-click toggles folder
    m_tree->setAnimated(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setIndentation(18);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setMinimumHeight(200);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    // Drag-drop between assemblies — items can be dragged into any folder.
    m_tree->setDragEnabled(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    m_tree->setDefaultDropAction(Qt::MoveAction);
    connect(m_tree, &QTreeWidget::itemSelectionChanged,
            this, &MeasurementPanel::onSelectionChanged);
    connect(m_tree, &QTreeWidget::customContextMenuRequested,
            this, &MeasurementPanel::onContextMenuRequested);
    connect(m_tree, &QTreeWidget::itemDoubleClicked,
            this, &MeasurementPanel::onItemDoubleClicked);
    connect(m_tree, &AssemblyTreeWidget::afterDrop,
            this, &MeasurementPanel::onAfterTreeDrop);
    root->addWidget(m_tree, 1);

    setLayout(root);
}

void MeasurementPanel::setProject(Project* project)
{
    m_project = project;
    refreshTree();
}

void MeasurementPanel::ensureUnassignedRoot()
{
    if (m_unassignedRoot) return;
    m_unassignedRoot = new QTreeWidgetItem(m_tree);
    m_unassignedRoot->setText(0, "(No assembly)");
    m_unassignedRoot->setText(1, "standalone");
    m_unassignedRoot->setData(0, RoleKind, AssemblyNode);
    m_unassignedRoot->setData(0, RoleAssemblyId, 0);
    // Accept drops (items can be moved BACK to standalone). Not draggable.
    m_unassignedRoot->setFlags(
        (m_unassignedRoot->flags() | Qt::ItemIsDropEnabled) & ~Qt::ItemIsDragEnabled);
    QFont f = m_unassignedRoot->font(0);
    f.setItalic(true);
    m_unassignedRoot->setFont(0, f);
    m_unassignedRoot->setForeground(0, QBrush(QColor(120, 120, 120)));
    m_unassignedRoot->setToolTip(0,
        "Items not yet attached to any assembly. Drag them into a folder "
        "to organize, or just draw new lines while an assembly is active.");
    // Keep it at the BOTTOM by always re-adding last (Qt sorts in insert order).
}

QTreeWidgetItem* MeasurementPanel::unassignedRootNode()
{
    ensureUnassignedRoot();
    return m_unassignedRoot;
}

QTreeWidgetItem* MeasurementPanel::makeAssemblyNode(const Assembly& a)
{
    auto* node = new QTreeWidgetItem();
    node->setText(0, a.mark());
    node->setText(1, a.qty() > 1 ? QString("qty %1").arg(a.qty()) : QString("qty 1"));
    node->setData(0, RoleKind, AssemblyNode);
    node->setData(0, RoleAssemblyId, a.id());
    // Folder: accept dropped items but DON'T itself become a draggable
    // payload (you can't drag an assembly inside another).
    node->setFlags((node->flags() | Qt::ItemIsDropEnabled) & ~Qt::ItemIsDragEnabled);
    QFont f = node->font(0);
    f.setBold(true);
    node->setFont(0, f);
    node->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
    node->setToolTip(0, QString("Assembly: %1\nName: %2\nQty: %3\n%4")
                            .arg(a.mark(), a.name())
                            .arg(a.qty())
                            .arg(a.notes()));
    return node;
}

QTreeWidgetItem* MeasurementPanel::makeItemNode(const Measurement& m)
{
    auto* node = new QTreeWidgetItem();
    QString label = m.size().isEmpty()
        ? QString("(no designation)")
        : m.size();
    node->setText(0, label);
    QString lengthStr;
    if (m.type() == MeasurementType::Count) {
        // Counts have no length — show the tally (EA). qty lives on the
        // TakeoffItem (Measurement has none), so look it up.
        int qty = 1;
        if (m_project) {
            if (const TakeoffItem* it = m_project->findTakeoffItem(m.id())) qty = it->qty();
        }
        lengthStr = QString("%1 EA").arg(qty);
    } else if (m.type() == MeasurementType::Area) {
        // m.lengthInches() stores square inches for area items.
        const double sqft = m.lengthInches() / 144.0;
        lengthStr = QString("%1 sqft").arg(sqft, 0, 'f', 2);
    } else {
        const double inches = m.lengthInches();
        if (inches < 12.0) {
            lengthStr = QString("%1\"").arg(inches, 0, 'f', 2);
        } else {
            const int ft = static_cast<int>(inches / 12.0);
            const double rem = inches - ft * 12.0;
            lengthStr = QString("%1'-%2\"").arg(ft).arg(rem, 0, 'f', 1);
        }
    }
    node->setText(1, lengthStr);
    node->setData(0, RoleKind, ItemNode);
    node->setData(0, RoleItemId, m.id());
    // Item nodes can be DRAGGED but can NOT be drop targets (you can't drop
    // one item onto another in our model).
    node->setFlags((node->flags() | Qt::ItemIsDragEnabled) & ~Qt::ItemIsDropEnabled);
    if (m.size().isEmpty()) {
        QFont f = node->font(0);
        f.setItalic(true);
        node->setFont(0, f);
        node->setForeground(0, QBrush(QColor(180, 80, 0)));  // amber-ish
    }
    return node;
}

void MeasurementPanel::refreshTree()
{
    // Snapshot the user's manual expand/collapse state so it survives the
    // rebuild — collapsing a folder shouldn't auto-expand when we redraw.
    QSet<int> wasCollapsed;
    bool unassignedWasCollapsed = false;
    bool sawAnyAssembly = false;
    for (auto it = m_assemblyNodes.cbegin(); it != m_assemblyNodes.cend(); ++it) {
        sawAnyAssembly = true;
        if (it.value() && !it.value()->isExpanded()) wasCollapsed.insert(it.key());
    }
    if (m_unassignedRoot && !m_unassignedRoot->isExpanded()) {
        unassignedWasCollapsed = true;
    }

    // Snapshot the current (routing) node so it survives the rebuild. Without
    // this, currentAssemblyId() resets to -1 after every edit and the "draw into
    // this assembly" target silently falls back to the combo.
    int curKind = -1, curId = -1;
    if (QTreeWidgetItem* cur = m_tree->currentItem()) {
        curKind = cur->data(0, RoleKind).toInt();
        curId = (curKind == AssemblyNode)
            ? cur->data(0, RoleAssemblyId).toInt()
            : cur->data(0, RoleItemId).toInt();
    }

    m_tree->clear();
    m_itemNodes.clear();
    m_assemblyNodes.clear();
    m_unassignedRoot = nullptr;
    if (!m_project) {
        ensureUnassignedRoot();
        rebuildActiveAssemblyCombo();
        return;
    }

    // Top-level assembly nodes first
    const QVector<Assembly> all = m_project->assemblies();
    for (const Assembly& a : all) {
        QTreeWidgetItem* node = makeAssemblyNode(a);
        m_tree->addTopLevelItem(node);
        m_assemblyNodes.insert(a.id(), node);
        const QVector<TakeoffItem> children = m_project->takeoffItemsForAssembly(a.id());
        for (const TakeoffItem& it : children) {
            Measurement m;
            m.setId(it.id());
            m.setType(it.kind() == TakeoffItem::Line ? MeasurementType::Line
                : it.kind() == TakeoffItem::Area ? MeasurementType::Area
                : it.kind() == TakeoffItem::Count ? MeasurementType::Count
                : MeasurementType::Polyline);
            m.setLengthInches(it.lengthInches());
            m.setSize(it.designation());
            QTreeWidgetItem* child = makeItemNode(m);
            node->addChild(child);
            m_itemNodes.insert(it.id(), child);
        }
        // Restore prior expand/collapse state. First-time render of an
        // assembly defaults to expanded so the user sees the contents.
        const bool wasKnown = sawAnyAssembly;  // any previous state to honor?
        node->setExpanded(!wasCollapsed.contains(a.id()) || !wasKnown);
    }

    // Unassigned root last (always at bottom)
    ensureUnassignedRoot();
    const QVector<TakeoffItem> standalone = m_project->takeoffItemsForAssembly(0);
    for (const TakeoffItem& it : standalone) {
        Measurement m;
        m.setId(it.id());
        m.setType(it.kind() == TakeoffItem::Line ? MeasurementType::Line
                : it.kind() == TakeoffItem::Area ? MeasurementType::Area
                : it.kind() == TakeoffItem::Count ? MeasurementType::Count
                : MeasurementType::Polyline);
        m.setLengthInches(it.lengthInches());
        m.setSize(it.designation());
        QTreeWidgetItem* child = makeItemNode(m);
        m_unassignedRoot->addChild(child);
        m_itemNodes.insert(it.id(), child);
    }
    m_unassignedRoot->setExpanded(!unassignedWasCollapsed);

    // Restore the current-item by identity (the nodes were recreated). Signals
    // blocked so this doesn't fire selection-changed mid-rebuild.
    if (curKind == AssemblyNode) {
        QTreeWidgetItem* n = (curId == 0) ? m_unassignedRoot
                                          : m_assemblyNodes.value(curId, nullptr);
        if (n) { QSignalBlocker b(m_tree); m_tree->setCurrentItem(n); }
    } else if (curKind == ItemNode) {
        if (QTreeWidgetItem* n = m_itemNodes.value(curId, nullptr)) {
            QSignalBlocker b(m_tree);
            m_tree->setCurrentItem(n);
        }
    }

    rebuildActiveAssemblyCombo();
}

void MeasurementPanel::rebuildActiveAssemblyCombo()
{
    if (!m_activeAssemblyCombo) return;
    m_updatingCombo = true;
    m_activeAssemblyCombo->clear();
    m_activeAssemblyCombo->addItem("Standalone (no assembly)", 0);
    if (m_project) {
        for (const Assembly& a : m_project->assemblies()) {
            m_activeAssemblyCombo->addItem(a.mark(), a.id());
        }
    }
    // Restore active selection if possible.
    int idx = m_activeAssemblyCombo->findData(m_activeAssemblyId);
    if (idx < 0) {
        m_activeAssemblyId = 0;
        idx = 0;
    }
    m_activeAssemblyCombo->setCurrentIndex(idx);
    m_updatingCombo = false;
}

void MeasurementPanel::setActiveAssemblyId(int id)
{
    m_activeAssemblyId = id;
    if (m_activeAssemblyCombo) {
        const int idx = m_activeAssemblyCombo->findData(id);
        if (idx >= 0) {
            m_updatingCombo = true;
            m_activeAssemblyCombo->setCurrentIndex(idx);
            m_updatingCombo = false;
        }
    }
}

void MeasurementPanel::setCurrentAssembly(int assemblyId)
{
    if (!m_tree) return;
    QTreeWidgetItem* node = (assemblyId == 0)
        ? m_unassignedRoot
        : m_assemblyNodes.value(assemblyId, nullptr);
    if (!node) return;
    // setCurrentItem() makes this the tree's current node, which is what
    // currentAssemblyId() reads — so new measurements route into it.
    m_tree->setCurrentItem(node);
    node->setExpanded(true);
    m_tree->scrollToItem(node);
}

void MeasurementPanel::onActiveAssemblyComboChanged(int comboIndex)
{
    if (m_updatingCombo || comboIndex < 0) return;
    const int newId = m_activeAssemblyCombo->itemData(comboIndex).toInt();
    if (newId == m_activeAssemblyId) return;
    m_activeAssemblyId = newId;
    emit activeAssemblyChanged(newId);
}

QString MeasurementPanel::activeShape() const
{
    if (!m_activeShapeCombo) return QString();
    const QString text = m_activeShapeCombo->currentText().trimmed();
    if (text.isEmpty() || text == "(none)") return QString();
    return text.toUpper();
}

void MeasurementPanel::setActiveShape(const QString& designation)
{
    if (!m_activeShapeCombo) return;
    m_updatingShapeCombo = true;
    if (designation.isEmpty()) {
        m_activeShapeCombo->setCurrentIndex(0);  // (none)
    } else {
        const QString upper = designation.toUpper();
        const int idx = m_activeShapeCombo->findText(upper, Qt::MatchFixedString);
        if (idx >= 0) {
            m_activeShapeCombo->setCurrentIndex(idx);
        } else {
            m_activeShapeCombo->setEditText(upper);
        }
    }
    m_updatingShapeCombo = false;
}

void MeasurementPanel::setAvailableDesignations(const QStringList& designations)
{
    if (!m_activeShapeCombo) return;
    m_updatingShapeCombo = true;
    const QString prev = m_activeShapeCombo->currentText();
    m_activeShapeCombo->clear();
    m_activeShapeCombo->addItem("(none)", QString());
    for (const QString& d : designations) {
        m_activeShapeCombo->addItem(d, d);
    }
    // Restore prior selection if still present.
    if (!prev.isEmpty() && prev != "(none)") {
        const int idx = m_activeShapeCombo->findText(prev, Qt::MatchFixedString);
        if (idx >= 0) m_activeShapeCombo->setCurrentIndex(idx);
        else m_activeShapeCombo->setEditText(prev);
    }
    m_updatingShapeCombo = false;
}

void MeasurementPanel::onActiveShapeComboChanged(const QString& text)
{
    if (m_updatingShapeCombo) return;
    const QString val = (text.trimmed() == "(none)") ? QString() : text.trimmed().toUpper();
    emit activeShapeChanged(val);
}

void MeasurementPanel::onAfterTreeDrop()
{
    if (!m_project) return;

    // Walk every item node, compare its current parent's assemblyId against
    // its stored value, and collect changes.
    QList<QPair<int, int>> changes;
    for (auto it = m_itemNodes.cbegin(); it != m_itemNodes.cend(); ++it) {
        QTreeWidgetItem* node = it.value();
        QTreeWidgetItem* parent = node->parent();
        if (!parent) continue;  // dropped to top-level — ignore for now
        const int newAssemblyId = parent->data(0, RoleAssemblyId).toInt();
        const TakeoffItem* item = m_project->findTakeoffItem(it.key());
        if (!item) continue;
        if (item->assemblyId() != newAssemblyId) {
            changes.append({it.key(), newAssemblyId});
        }
    }
    if (!changes.isEmpty()) {
        emit itemsReparentedViaDrop(changes);
    }
}

QTreeWidgetItem* MeasurementPanel::findItemNode(int takeoffItemId) const
{
    return m_itemNodes.value(takeoffItemId, nullptr);
}

QTreeWidgetItem* MeasurementPanel::findAssemblyNode(int assemblyId) const
{
    if (assemblyId == 0) return m_unassignedRoot;
    return m_assemblyNodes.value(assemblyId, nullptr);
}

void MeasurementPanel::addMeasurement(const Measurement& measurement)
{
    if (findItemNode(measurement.id())) return;  // already there

    // Resolve the parent: look up the real takeoff item to find its assemblyId.
    int parentAssemblyId = 0;
    if (m_project) {
        if (const TakeoffItem* it = m_project->findTakeoffItem(measurement.id())) {
            parentAssemblyId = it->assemblyId();
        }
    }
    QTreeWidgetItem* parent = findAssemblyNode(parentAssemblyId);
    if (!parent) {
        ensureUnassignedRoot();
        parent = m_unassignedRoot;
    }
    QTreeWidgetItem* node = makeItemNode(measurement);
    parent->addChild(node);
    parent->setExpanded(true);
    m_itemNodes.insert(measurement.id(), node);
}

void MeasurementPanel::updateMeasurement(const Measurement& measurement)
{
    QTreeWidgetItem* node = findItemNode(measurement.id());
    if (!node) {
        addMeasurement(measurement);
        return;
    }
    // Rebuild the node in place — also handles reparenting if the underlying
    // takeoff item's assemblyId changed.
    QTreeWidgetItem* parent = node->parent();
    int parentAssemblyId = 0;
    if (m_project) {
        if (const TakeoffItem* it = m_project->findTakeoffItem(measurement.id())) {
            parentAssemblyId = it->assemblyId();
        }
    }
    QTreeWidgetItem* expectedParent = findAssemblyNode(parentAssemblyId);
    if (parent != expectedParent && expectedParent) {
        const int idx = parent ? parent->indexOfChild(node) : -1;
        if (idx >= 0) parent->takeChild(idx);
        expectedParent->addChild(node);
        expectedParent->setExpanded(true);
    }
    // Refresh visuals.
    QTreeWidgetItem* fresh = makeItemNode(measurement);
    node->setText(0, fresh->text(0));
    node->setText(1, fresh->text(1));
    node->setFont(0, fresh->font(0));
    node->setForeground(0, fresh->foreground(0));
    delete fresh;
}

void MeasurementPanel::removeMeasurement(int measurementId)
{
    QTreeWidgetItem* node = findItemNode(measurementId);
    if (!node) return;

    // Block the tree's signals while we structurally remove the node. The node
    // being deleted is usually the current/selected row, so taking + deleting it
    // makes QTreeWidget emit itemSelectionChanged *in the middle of Qt's row
    // removal*. That fires onSelectionChanged -> the cross-view selection mirror
    // (this panel -> QuoteDock::setAssemblyFilter rebuilds the quote tree ->
    // quoteRowItemsSelected -> back into selectItemsById), which re-enters and
    // mutates THIS tree's selection before Qt has finished unwinding the removal.
    // That reentrancy corrupts the selection/anchor state and ends up selecting
    // every row after the deleted one. The multi-delete path (refreshTree)
    // already blocks signals for the same reason. The caller
    // (MainWindow::removeTakeoffItemInternal) explicitly clears the properties
    // panel, the selected-item id, the delete-action state, and refreshes the
    // quote summary after this returns, so suppressing the transient selection
    // signal here loses nothing.
    QSignalBlocker blocker(m_tree);
    if (QTreeWidgetItem* parent = node->parent()) {
        const int idx = parent->indexOfChild(node);
        if (idx >= 0) parent->takeChild(idx);
    }
    delete node;
    m_itemNodes.remove(measurementId);
}

void MeasurementPanel::clearMeasurements()
{
    refreshTree();
}

int MeasurementPanel::selectedMeasurementId() const
{
    const QList<int> ids = selectedMeasurementIds();
    return ids.isEmpty() ? -1 : ids.first();
}

QList<int> MeasurementPanel::selectedMeasurementIds() const
{
    QList<int> out;
    const QList<QTreeWidgetItem*> selected = m_tree->selectedItems();
    for (QTreeWidgetItem* it : selected) {
        if (it->data(0, RoleKind).toInt() != ItemNode) continue;
        const int id = it->data(0, RoleItemId).toInt();
        if (id > 0) out.append(id);
    }
    return out;
}

QSet<int> MeasurementPanel::selectedMeasurementIdSet() const
{
    QSet<int> out;
    const QList<QTreeWidgetItem*> selected = m_tree->selectedItems();
    for (QTreeWidgetItem* it : selected) {
        if (it->data(0, RoleKind).toInt() != ItemNode) continue;
        const int id = it->data(0, RoleItemId).toInt();
        if (id > 0) out.insert(id);
    }
    return out;
}

int MeasurementPanel::currentAssemblyId() const
{
    if (!m_tree) return -1;
    QTreeWidgetItem* node = m_tree->currentItem();
    if (!node) return -1;
    const int kind = node->data(0, RoleKind).toInt();
    if (kind == AssemblyNode) {
        return node->data(0, RoleAssemblyId).toInt();  // 0 = (No assembly)
    }
    // Leaf item: return the parent assembly's id (0 if under unassigned root).
    if (QTreeWidgetItem* parent = node->parent()) {
        if (parent->data(0, RoleKind).toInt() == AssemblyNode) {
            return parent->data(0, RoleAssemblyId).toInt();
        }
    }
    return -1;
}

void MeasurementPanel::selectItemsById(const QSet<int>& itemIds)
{
    if (!m_tree) return;
    if (m_syncingSelection) return;  // recursion guard (signal -> signal -> signal)
    m_syncingSelection = true;

    // Block signals on the tree so the chained itemSelectionChanged doesn't
    // re-emit our outbound signal back to the QuoteDock.
    QSignalBlocker blocker(m_tree);

    m_tree->clearSelection();
    QTreeWidgetItem* firstNode = nullptr;
    for (int id : itemIds) {
        QTreeWidgetItem* node = findItemNode(id);
        if (!node) continue;
        // Expand parent so the row is visible.
        if (QTreeWidgetItem* parent = node->parent()) {
            if (!parent->isExpanded()) parent->setExpanded(true);
        }
        node->setSelected(true);
        if (!firstNode) firstNode = node;
    }
    if (firstNode) {
        // setCurrentItem() collapses an ExtendedSelection down to just the
        // current row, so re-apply the full multi-selection afterwards — without
        // this, Ctrl+click on the drawing could never select more than one part.
        m_tree->setCurrentItem(firstNode);
        for (int id : itemIds) {
            if (QTreeWidgetItem* n = findItemNode(id)) n->setSelected(true);
        }
        m_tree->scrollToItem(firstNode);
    }
    m_syncingSelection = false;
}

void MeasurementPanel::selectMeasurement(int measurementId)
{
    QTreeWidgetItem* node = findItemNode(measurementId);
    if (!node) return;
    m_tree->clearSelection();
    m_tree->setCurrentItem(node);
    node->setSelected(true);
    m_tree->scrollToItem(node);
}

void MeasurementPanel::onSelectionChanged()
{
    if (m_syncingSelection) return;  // suppress while we're mirroring inbound
    emit measurementSelected(selectedMeasurementId());
    emit measurementSelectionChanged(selectedMeasurementIdSet());
}

void MeasurementPanel::onSearchTextChanged(const QString& text)
{
    applyFilter(text.trimmed());
}

void MeasurementPanel::applyFilter(const QString& filter)
{
    const QString needle = filter.toCaseFolded();
    for (int t = 0; t < m_tree->topLevelItemCount(); ++t) {
        QTreeWidgetItem* top = m_tree->topLevelItem(t);
        int visibleChildren = 0;
        for (int c = 0; c < top->childCount(); ++c) {
            QTreeWidgetItem* child = top->child(c);
            const bool match =
                needle.isEmpty()
                || child->text(0).toCaseFolded().contains(needle)
                || child->text(1).toCaseFolded().contains(needle);
            child->setHidden(!match);
            if (match) ++visibleChildren;
        }
        // Always show assembly headers (filter applies to children only) so
        // the user can see they exist even when nothing matches inside.
        const bool topMatch =
            needle.isEmpty() || top->text(0).toCaseFolded().contains(needle);
        top->setHidden(!needle.isEmpty() && !topMatch && visibleChildren == 0);
    }
}

void MeasurementPanel::onItemDoubleClicked(QTreeWidgetItem* /*item*/, int /*column*/)
{
    // Intentionally empty. We leave QTreeWidget's default double-click
    // behavior in place (toggles expand/collapse on folders). Rename is on
    // the right-click context menu and the F2 key path.
}

void MeasurementPanel::onContextMenuRequested(const QPoint& pos)
{
    QTreeWidgetItem* node = m_tree->itemAt(pos);
    if (!node) return;

    QMenu menu(this);
    const int kind = node->data(0, RoleKind).toInt();

    if (kind == AssemblyNode) {
        const int assemblyId = node->data(0, RoleAssemblyId).toInt();
        if (assemblyId == 0) {
            // Unassigned root — no actions of its own; offer "move all to..."
            // via the standard item-selection flow when items are selected.
            menu.addAction("(No actions on this group)")->setEnabled(false);
        } else {
            QAction* renameAct = menu.addAction("Rename...");
            QAction* qtyAct    = menu.addAction("Set quantity...");
            menu.addSeparator();
            QAction* setDesAllAct = menu.addAction("Set Designation for all items...");
            QAction* highlightAct = menu.addAction("Highlight on PDF");
            menu.addSeparator();
            QAction* deleteAct = menu.addAction("Delete assembly...");
            QAction* picked = menu.exec(m_tree->viewport()->mapToGlobal(pos));
            if (picked == renameAct)       emit renameAssemblyRequested(assemblyId);
            else if (picked == qtyAct)     emit setAssemblyQtyRequested(assemblyId);
            else if (picked == setDesAllAct) emit setDesignationForAssemblyRequested(assemblyId);
            else if (picked == highlightAct) emit highlightAssemblyOnPdfRequested(assemblyId);
            else if (picked == deleteAct)  emit deleteAssemblyRequested(assemblyId);
        }
    } else {
        // Item node
        const QList<int> ids = selectedMeasurementIds();
        if (ids.isEmpty()) return;

        // Jump to the right-clicked item's page + location on the drawing.
        const int thisItemId = node->data(0, RoleItemId).toInt();
        QAction* jumpAct = menu.addAction("Jump to page");
        menu.addSeparator();

        QAction* setAct = menu.addAction(
            ids.size() == 1
                ? QString("Set Designation...")
                : QString("Set Designation for %1 items...").arg(ids.size()));
        QAction* moveAct = menu.addAction(
            ids.size() == 1
                ? QString("Move to assembly...")
                : QString("Move %1 items to assembly...").arg(ids.size()));
        menu.addSeparator();
        QAction* delAct = menu.addAction(
            ids.size() == 1
                ? QString("Delete")
                : QString("Delete %1 items").arg(ids.size()));

        QAction* picked = menu.exec(m_tree->viewport()->mapToGlobal(pos));
        if (picked == jumpAct)      emit jumpToItemRequested(thisItemId);
        else if (picked == setAct)  emit setDesignationRequested(ids);
        else if (picked == moveAct) emit moveItemsToAssemblyRequested(ids);
        else if (picked == delAct)  emit deleteSelectedRequested(ids);
    }
}
