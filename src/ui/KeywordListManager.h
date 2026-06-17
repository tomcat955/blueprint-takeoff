#ifndef KEYWORDLISTMANAGER_H
#define KEYWORDLISTMANAGER_H

#include <QDialog>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>
#include <QVector>

#include "../core/TradeLensModels.h"

/**
 * @brief Dialog for managing keyword lists.
 * 
 * Provides UI to:
 * - View all keyword lists (built-in + custom)
 * - Create new custom lists
 * - Edit keywords in lists
 * - Delete custom lists
 * - Import/Export lists as JSON
 */
class KeywordListManager : public QDialog
{
    Q_OBJECT

public:
    explicit KeywordListManager(QWidget* parent = nullptr);
    ~KeywordListManager() override;

    /**
     * @brief Get all keyword lists (built-in + custom).
     */
    QVector<KeywordList> allLists() const { return m_lists; }

signals:
    /**
     * @brief Emitted when lists are modified (added, edited, deleted).
     */
    void listsChanged();

private slots:
    void onListSelected(int row);
    void onNewList();
    void onDeleteList();
    void onAddKeyword();
    void onRemoveKeyword();
    void onImport();
    void onExport();

private:
    void setupUi();
    void loadLists();
    void saveLists();
    void refreshListsWidget();
    void refreshKeywordsWidget();
    bool isBuiltIn(const QString& listId) const;

    // UI components
    QListWidget* m_listsWidget;
    QListWidget* m_keywordsWidget;
    QLabel* m_keywordsLabel;
    QPushButton* m_newButton;
    QPushButton* m_deleteButton;
    QPushButton* m_addKeywordButton;
    QPushButton* m_removeKeywordButton;
    QPushButton* m_importButton;
    QPushButton* m_exportButton;
    QPushButton* m_closeButton;

    // Data
    QVector<KeywordList> m_lists;
    int m_selectedIndex = -1;
    
    // Built-in list IDs (cannot be deleted)
    QStringList m_builtInIds;
};

#endif // KEYWORDLISTMANAGER_H











