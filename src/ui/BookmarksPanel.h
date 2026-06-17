#ifndef BOOKMARKSPANEL_H
#define BOOKMARKSPANEL_H

#include <QWidget>
#include <QTreeWidget>
#include <QComboBox>
#include <QPushButton>
#include <QMap>

#include "../core/ProjectDatabase.h"

/**
 * @brief Panel for displaying and managing saved bookmarks/highlights.
 * 
 * Shows bookmarks organized by category in a tree view.
 * Supports filtering, navigation, and editing.
 */
class BookmarksPanel : public QWidget
{
    Q_OBJECT

public:
    explicit BookmarksPanel(QWidget* parent = nullptr);
    ~BookmarksPanel();

    /**
     * @brief Set the project database to use.
     */
    void setDatabase(ProjectDatabase* db);

    /**
     * @brief Refresh the bookmarks list from the database.
     */
    void refresh();

    /**
     * @brief Clear all bookmarks from the view.
     */
    void clear();

signals:
    /**
     * @brief Emitted when a bookmark is clicked to navigate to it.
     * @param pageId The page ID to navigate to
     * @param rect The rectangle to highlight and center on
     * @param color The highlight color
     */
    void bookmarkClicked(const QString& pageId, const QRectF& rect, const QString& color);

    /**
     * @brief Emitted when a bookmark needs to be saved (from Add button).
     */
    void addBookmarkRequested();

    /**
     * @brief Emitted when bookmarks data has changed.
     */
    void bookmarksChanged();

private slots:
    void onItemClicked(QTreeWidgetItem* item, int column);
    void onItemDoubleClicked(QTreeWidgetItem* item, int column);
    void onContextMenu(const QPoint& pos);
    void onFilterChanged(int index);
    void onAddClicked();
    void onDeleteBookmark();
    void onEditBookmark();
    void onToggleTodo();

private:
    void setupUi();
    void populateTree();
    QTreeWidgetItem* getCategoryItem(const QString& category);
    QTreeWidgetItem* createBookmarkItem(const ProjectDatabase::SavedHighlight& bookmark);
    QString getPageDisplayName(const QString& pageId) const;

    ProjectDatabase* m_db;
    
    // UI
    QComboBox* m_filterCombo;
    QPushButton* m_addButton;
    QTreeWidget* m_tree;
    
    // Category -> tree item mapping
    QMap<QString, QTreeWidgetItem*> m_categoryItems;
    
    // Item data role for storing bookmark ID
    static const int BookmarkIdRole = Qt::UserRole + 1;
    static const int PageIdRole = Qt::UserRole + 2;
    static const int RectRole = Qt::UserRole + 3;
    static const int ColorRole = Qt::UserRole + 4;
    static const int IsTodoRole = Qt::UserRole + 5;
};

#endif // BOOKMARKSPANEL_H











