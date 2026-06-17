#include "BookmarksPanel.h"
#include "../models/Page.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QMessageBox>
#include <QInputDialog>

BookmarksPanel::BookmarksPanel(QWidget* parent)
    : QWidget(parent)
    , m_db(nullptr)
    , m_filterCombo(nullptr)
    , m_addButton(nullptr)
    , m_tree(nullptr)
{
    setupUi();
}

BookmarksPanel::~BookmarksPanel()
{
}

void BookmarksPanel::setupUi()
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    // Toolbar row
    QHBoxLayout* toolbarLayout = new QHBoxLayout();
    toolbarLayout->setSpacing(4);

    m_addButton = new QPushButton("+", this);
    m_addButton->setFixedWidth(30);
    m_addButton->setToolTip("Add bookmark from current selection");
    toolbarLayout->addWidget(m_addButton);

    m_filterCombo = new QComboBox(this);
    m_filterCombo->addItem("All");
    m_filterCombo->addItem("To-Do Only");
    m_filterCombo->setToolTip("Filter bookmarks");
    toolbarLayout->addWidget(m_filterCombo, 1);

    layout->addLayout(toolbarLayout);

    // Tree widget
    m_tree = new QTreeWidget(this);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setIndentation(16);
    layout->addWidget(m_tree, 1);

    // Connections
    connect(m_addButton, &QPushButton::clicked, this, &BookmarksPanel::onAddClicked);
    connect(m_filterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), 
            this, &BookmarksPanel::onFilterChanged);
    connect(m_tree, &QTreeWidget::itemClicked, this, &BookmarksPanel::onItemClicked);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, &BookmarksPanel::onItemDoubleClicked);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &BookmarksPanel::onContextMenu);
}

void BookmarksPanel::setDatabase(ProjectDatabase* db)
{
    m_db = db;
    refresh();
}

void BookmarksPanel::refresh()
{
    populateTree();
}

void BookmarksPanel::clear()
{
    m_tree->clear();
    m_categoryItems.clear();
}

void BookmarksPanel::populateTree()
{
    m_tree->clear();
    m_categoryItems.clear();

    if (!m_db) return;

    // Get bookmarks based on filter
    QVector<ProjectDatabase::SavedHighlight> bookmarks;
    bool todoOnly = (m_filterCombo->currentIndex() == 1);
    
    if (todoOnly) {
        bookmarks = m_db->getTodoHighlights();
    } else {
        bookmarks = m_db->getAllSavedHighlights();
    }

    // Group by category
    for (const auto& bookmark : bookmarks) {
        QTreeWidgetItem* categoryItem = getCategoryItem(bookmark.category);
        QTreeWidgetItem* bookmarkItem = createBookmarkItem(bookmark);
        categoryItem->addChild(bookmarkItem);
    }

    // Expand all categories
    m_tree->expandAll();
}

QTreeWidgetItem* BookmarksPanel::getCategoryItem(const QString& category)
{
    if (m_categoryItems.contains(category)) {
        return m_categoryItems[category];
    }

    QTreeWidgetItem* item = new QTreeWidgetItem(m_tree);
    item->setText(0, category);
    item->setFlags(item->flags() & ~Qt::ItemIsSelectable);  // Category not selectable
    
    // Bold font for categories
    QFont font = item->font(0);
    font.setBold(true);
    item->setFont(0, font);
    
    m_categoryItems[category] = item;
    return item;
}

QTreeWidgetItem* BookmarksPanel::createBookmarkItem(const ProjectDatabase::SavedHighlight& bookmark)
{
    QTreeWidgetItem* item = new QTreeWidgetItem();
    
    // Display text with page info
    QString pageName = getPageDisplayName(bookmark.pageId);
    QString displayText = bookmark.name;
    if (!pageName.isEmpty()) {
        displayText += QString(" (%1)").arg(pageName);
    }
    if (bookmark.isTodo) {
        displayText += " [TODO]";
    }
    item->setText(0, displayText);
    
    // Tooltip with notes
    if (!bookmark.notes.isEmpty()) {
        item->setToolTip(0, bookmark.notes);
    }
    
    // Store data in item
    item->setData(0, BookmarkIdRole, bookmark.id);
    item->setData(0, PageIdRole, bookmark.pageId);
    item->setData(0, RectRole, QRectF(bookmark.x, bookmark.y, bookmark.w, bookmark.h));
    item->setData(0, ColorRole, bookmark.color);
    item->setData(0, IsTodoRole, bookmark.isTodo);
    
    // Color indicator
    if (bookmark.color == "green") {
        item->setForeground(0, QColor(0, 150, 0));
    } else if (bookmark.color == "blue") {
        item->setForeground(0, QColor(0, 100, 200));
    } else if (bookmark.color == "pink") {
        item->setForeground(0, QColor(200, 100, 150));
    } else if (bookmark.color == "orange") {
        item->setForeground(0, QColor(200, 120, 0));
    }
    
    return item;
}

QString BookmarksPanel::getPageDisplayName(const QString& pageId) const
{
    if (!m_db) return QString();
    
    Page page = m_db->getPage(pageId);
    if (page.id().isEmpty()) return QString();  // Empty ID means invalid page
    
    return page.displayName();
}

void BookmarksPanel::onItemClicked(QTreeWidgetItem* item, int column)
{
    Q_UNUSED(column);
    
    // Only handle bookmark items (not category headers)
    if (!item->data(0, BookmarkIdRole).isValid()) {
        return;
    }
    
    QString pageId = item->data(0, PageIdRole).toString();
    QRectF rect = item->data(0, RectRole).toRectF();
    QString color = item->data(0, ColorRole).toString();
    
    emit bookmarkClicked(pageId, rect, color);
}

void BookmarksPanel::onItemDoubleClicked(QTreeWidgetItem* item, int column)
{
    Q_UNUSED(column);
    
    // Only handle bookmark items
    if (!item->data(0, BookmarkIdRole).isValid()) {
        return;
    }
    
    onEditBookmark();
}

void BookmarksPanel::onContextMenu(const QPoint& pos)
{
    QTreeWidgetItem* item = m_tree->itemAt(pos);
    if (!item) return;
    
    // Only show menu for bookmark items
    if (!item->data(0, BookmarkIdRole).isValid()) {
        return;
    }
    
    QMenu menu(this);
    
    QAction* editAction = menu.addAction("Edit...");
    connect(editAction, &QAction::triggered, this, &BookmarksPanel::onEditBookmark);
    
    bool isTodo = item->data(0, IsTodoRole).toBool();
    QAction* todoAction = menu.addAction(isTodo ? "Unmark as To-Do" : "Mark as To-Do");
    connect(todoAction, &QAction::triggered, this, &BookmarksPanel::onToggleTodo);
    
    menu.addSeparator();
    
    QAction* deleteAction = menu.addAction("Delete");
    connect(deleteAction, &QAction::triggered, this, &BookmarksPanel::onDeleteBookmark);
    
    menu.exec(m_tree->mapToGlobal(pos));
}

void BookmarksPanel::onFilterChanged(int index)
{
    Q_UNUSED(index);
    refresh();
}

void BookmarksPanel::onAddClicked()
{
    emit addBookmarkRequested();
}

void BookmarksPanel::onDeleteBookmark()
{
    QTreeWidgetItem* item = m_tree->currentItem();
    if (!item || !item->data(0, BookmarkIdRole).isValid()) return;
    
    int bookmarkId = item->data(0, BookmarkIdRole).toInt();
    QString name = item->text(0);
    
    if (QMessageBox::question(this, "Delete Bookmark",
            QString("Delete bookmark \"%1\"?").arg(name),
            QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
        if (m_db && m_db->deleteHighlight(bookmarkId)) {
            refresh();
            emit bookmarksChanged();
        }
    }
}

void BookmarksPanel::onEditBookmark()
{
    QTreeWidgetItem* item = m_tree->currentItem();
    if (!item || !item->data(0, BookmarkIdRole).isValid()) return;
    
    int bookmarkId = item->data(0, BookmarkIdRole).toInt();
    
    // Get current bookmark data
    if (!m_db) return;
    
    auto allBookmarks = m_db->getAllSavedHighlights();
    ProjectDatabase::SavedHighlight bookmark;
    for (const auto& b : allBookmarks) {
        if (b.id == bookmarkId) {
            bookmark = b;
            break;
        }
    }
    
    if (bookmark.id == -1) return;
    
    // Simple edit dialog - just name for now
    bool ok;
    QString newName = QInputDialog::getText(this, "Edit Bookmark",
                                            "Name:", QLineEdit::Normal,
                                            bookmark.name, &ok);
    if (ok && !newName.isEmpty()) {
        bookmark.name = newName;
        if (m_db->updateHighlight(bookmark)) {
            refresh();
            emit bookmarksChanged();
        }
    }
}

void BookmarksPanel::onToggleTodo()
{
    QTreeWidgetItem* item = m_tree->currentItem();
    if (!item || !item->data(0, BookmarkIdRole).isValid()) return;
    
    int bookmarkId = item->data(0, BookmarkIdRole).toInt();
    bool isTodo = item->data(0, IsTodoRole).toBool();
    
    if (!m_db) return;
    
    auto allBookmarks = m_db->getAllSavedHighlights();
    for (auto bookmark : allBookmarks) {
        if (bookmark.id == bookmarkId) {
            bookmark.isTodo = !isTodo;
            if (m_db->updateHighlight(bookmark)) {
                refresh();
                emit bookmarksChanged();
            }
            break;
        }
    }
}

