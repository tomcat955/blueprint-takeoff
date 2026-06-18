#ifndef MEASUREMENTPANEL_H
#define MEASUREMENTPANEL_H

#include <QWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QMap>
#include <QSet>
#include <QDropEvent>

#include "Measurement.h"
#include "../models/Assembly.h"
#include "../models/Project.h"

/**
 * @brief Tiny QTreeWidget subclass that fires afterDrop() once the default
 *        drop handling has reparented the items. MeasurementPanel uses the
 *        signal to walk the tree, compare each item's new parent against its
 *        stored assemblyId, and emit reparent requests for the changed ones.
 */
class AssemblyTreeWidget : public QTreeWidget
{
    Q_OBJECT
public:
    using QTreeWidget::QTreeWidget;
signals:
    void afterDrop();
protected:
    void dropEvent(QDropEvent* event) override {
        QTreeWidget::dropEvent(event);
        emit afterDrop();
    }
};

/**
 * @brief Tree-view panel for measurements organized into assembly "folders".
 *
 * The widget is a QTreeWidget with two columns:
 *   - col 0: Mark / item display string
 *   - col 1: Qty / length
 *
 * Top-level nodes are assemblies (file-explorer folders). A special
 * "(No assembly)" folder sits at the bottom and holds every standalone
 * item.
 *
 * External API contract (preserved from the prior list widget):
 *   - addMeasurement / updateMeasurement / removeMeasurement / clearMeasurements
 *   - selectedMeasurementId / selectedMeasurementIds / selectMeasurement
 *   - measurementSelected(int)
 *
 * New API for assemblies:
 *   - setProject(Project*)  ... so the panel can query assemblies + items
 *   - refreshTree()         ... rebuild from project (call after page switch)
 *   - activeAssemblyId() / setActiveAssemblyId(int)
 *   - signals for context-menu requests (handled by MainWindow)
 */
class MeasurementPanel : public QWidget
{
    Q_OBJECT

public:
    enum NodeKind { AssemblyNode, ItemNode };

    explicit MeasurementPanel(QWidget* parent = nullptr);
    ~MeasurementPanel();

    void setProject(Project* project);

    // Tree population: full rebuild from project state.
    void refreshTree();

    // Active assembly is the assembly newly drawn items will attach to.
    // 0 = standalone.
    int activeAssemblyId() const { return m_activeAssemblyId; }
    void setActiveAssemblyId(int id);

    // Make the given assembly the *current* tree node (selected + focused), so
    // currentAssemblyId() resolves to it and new measurements route into it.
    // Used right after creating an assembly so "make panel #2" actually draws
    // into panel #2.
    void setCurrentAssembly(int assemblyId);

    // Active shape is the designation new lines auto-tag with. Empty = no
    // auto-apply (user must set designation manually after drawing).
    QString activeShape() const;
    void setActiveShape(const QString& designation);

    // Refresh the autocomplete model for the shape picker. Called whenever
    // Project loads new shapes.
    void setAvailableDesignations(const QStringList& designations);

    // ----- legacy compatibility (kept stable so MainWindow callsites work) ---
    void addMeasurement(const Measurement& measurement);
    void updateMeasurement(const Measurement& measurement);
    void removeMeasurement(int measurementId);
    void clearMeasurements();
    int selectedMeasurementId() const;
    QList<int> selectedMeasurementIds() const;
    QSet<int> selectedMeasurementIdSet() const;
    void selectMeasurement(int measurementId);

    // Task 2 (mirror): programmatic selection from external sources (e.g. the
    // QuoteDock). Selects every ItemNode whose id is in the set, clears prior
    // selection, expands parent assembly folders so the rows are visible.
    void selectItemsById(const QSet<int>& itemIds);

    // Task 3: assembly id currently selected in the TREE (NOT the dropdown).
    // Returns the selected assembly node's id if a folder is selected, or the
    // parent assembly's id if a leaf item is selected. Returns -1 if nothing
    // useful is selected. Returns 0 for the "(No assembly)" standalone root.
    int currentAssemblyId() const;

signals:
    void measurementSelected(int measurementId);
    // Task 2: full multi-select set. Fired alongside measurementSelected.
    void measurementSelectionChanged(const QSet<int>& itemIds);
    void setDesignationRequested(const QList<int>& itemIds);
    void deleteSelectedRequested(const QList<int>& itemIds);
    // "Jump to page": navigate to the item's page and center the view on it.
    void jumpToItemRequested(int itemId);

    // Active-assembly control
    void activeAssemblyChanged(int assemblyId);
    void newAssemblyRequested();   // user clicked "+ New" in the active bar

    // Active-shape control
    void activeShapeChanged(const QString& designation);

    // Emitted after a drag-drop reparented items. Each pair is
    // {takeoffItemId, newAssemblyId}.
    void itemsReparentedViaDrop(const QList<QPair<int, int>>& changes);

    // Assembly node actions
    void renameAssemblyRequested(int assemblyId);
    void setAssemblyQtyRequested(int assemblyId);
    void deleteAssemblyRequested(int assemblyId);
    void setDesignationForAssemblyRequested(int assemblyId);
    void highlightAssemblyOnPdfRequested(int assemblyId);

    // Item node actions
    void moveItemsToAssemblyRequested(const QList<int>& itemIds);

private slots:
    void onSelectionChanged();
    void onSearchTextChanged(const QString& text);
    void onContextMenuRequested(const QPoint& pos);
    void onActiveAssemblyComboChanged(int comboIndex);
    void onActiveShapeComboChanged(const QString& text);
    void onItemDoubleClicked(QTreeWidgetItem* item, int column);
    void onAfterTreeDrop();

private:
    void setupUi();
    void rebuildActiveAssemblyCombo();
    void applyFilter(const QString& filter);

    // userData roles stashed on each QTreeWidgetItem
    static constexpr int RoleKind       = Qt::UserRole + 1;   // NodeKind
    static constexpr int RoleAssemblyId = Qt::UserRole + 2;   // int
    static constexpr int RoleItemId     = Qt::UserRole + 3;   // int

    QTreeWidgetItem* findItemNode(int takeoffItemId) const;
    QTreeWidgetItem* findAssemblyNode(int assemblyId) const;
    QTreeWidgetItem* makeAssemblyNode(const Assembly& a);
    QTreeWidgetItem* makeItemNode(const Measurement& m);
    QTreeWidgetItem* unassignedRootNode();
    void ensureUnassignedRoot();

    Project* m_project = nullptr;
    int m_activeAssemblyId = 0;

    // Top bar
    QComboBox* m_activeAssemblyCombo = nullptr;
    QPushButton* m_newAssemblyBtn = nullptr;
    QComboBox* m_activeShapeCombo = nullptr;

    // Filter
    QLineEdit* m_searchEdit = nullptr;

    // Tree (custom subclass so we can hook drop events)
    AssemblyTreeWidget* m_tree = nullptr;
    QTreeWidgetItem* m_unassignedRoot = nullptr;

    // Quick lookup map: itemId -> tree node (only items, not assembly folders)
    QMap<int, QTreeWidgetItem*> m_itemNodes;
    QMap<int, QTreeWidgetItem*> m_assemblyNodes;

    // Guard for programmatic combo updates
    bool m_updatingCombo = false;
    bool m_updatingShapeCombo = false;

    // Task 2 recursion guard for mirror selection
    bool m_syncingSelection = false;
};

#endif // MEASUREMENTPANEL_H
