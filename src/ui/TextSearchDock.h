#ifndef TEXTSEARCHDOCK_H
#define TEXTSEARCHDOCK_H

#include <QDockWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QListWidget>
#include <QLabel>
#include <QRadioButton>
#include <QButtonGroup>
#include <QComboBox>
#include <QTimer>
#include <QRectF>

#include "../core/ProjectDatabase.h"

/**
 * @brief Dock widget for searching extracted PDF text.
 * 
 * Provides a search input and results list with navigation.
 * Features:
 * - Search scope: All Pages / Current Page
 * - Prev/Next navigation with keyboard shortcuts
 * - Color picker for highlights
 * - Result counter
 */
class TextSearchDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit TextSearchDock(QWidget* parent = nullptr);
    ~TextSearchDock() override = default;

    /**
     * @brief Set the database to search.
     * @param db Pointer to project database
     */
    void setDatabase(ProjectDatabase* db);

    /**
     * @brief Set the current page ID for "Current Page Only" searches.
     * @param pageId Current page ID
     */
    void setCurrentPageId(const QString& pageId);

    /**
     * @brief Clear search results.
     */
    void clearResults();

    /**
     * @brief Get the currently selected highlight color.
     * @return Color name (yellow, green, blue, pink, orange)
     */
    QString highlightColor() const;

signals:
    /**
     * @brief Emitted when user navigates to a search result.
     * @param pageId ID of the page to navigate to
     * @param searchQuery The search term to highlight
     * @param highlightColor Color to use for the highlight
     * @param localIndex The index of this result WITHIN the page (0-based)
     */
    void pageRequested(const QString& pageId, const QString& searchQuery,
                       const QString& highlightColor, int localIndex);

    /**
     * @brief Emitted when user wants to save/pin a highlight.
     * @param pageId Page ID
     * @param searchText The search text
     * @param color Highlight color
     */
    void saveHighlightRequested(const QString& pageId, const QString& searchText, const QString& color);

    /**
     * @brief Emitted to request actual rect counts from PDF (not database).
     * @param query The search query
     * @param pageIds List of page IDs to search
     */
    void rectCountsRequested(const QString& query, const QStringList& pageIds);

public slots:
    /**
     * @brief Navigate to next search result.
     */
    void navigateNext();

    /**
     * @brief Navigate to previous search result.
     */
    void navigatePrev();

    /**
     * @brief Receive actual rect counts from MainWindow (via findTextRects).
     * @param query The search query this is for
     * @param pageRectCounts Map of pageId -> number of actual occurrences
     * @param pageIndices Map of pageId -> PDF page index (for display)
     */
    void setPageRectCounts(const QString& query, 
                           const QMap<QString, int>& pageRectCounts,
                           const QMap<QString, int>& pageIndices);

private slots:
    void onSearchClicked();
    void onSearchTextChanged(const QString& text);
    void onResultClicked(QListWidgetItem* item);
    void onResultDoubleClicked(QListWidgetItem* item);
    void onPrevClicked();
    void onNextClicked();
    void onSaveClicked();
    void onScopeChanged();

private:
    void performSearch();
    void navigateToResult(int index);
    void updateNavigationState();

    ProjectDatabase* m_db;
    QString m_currentPageId;
    
    // Search UI
    QLineEdit* m_searchEdit;
    QPushButton* m_searchButton;
    
    // Scope selection
    QRadioButton* m_allPagesRadio;
    QRadioButton* m_currentPageRadio;
    QButtonGroup* m_scopeGroup;
    
    // Color picker
    QComboBox* m_colorCombo;
    
    // Navigation
    QLabel* m_resultCountLabel;
    QPushButton* m_prevButton;
    QPushButton* m_nextButton;
    QPushButton* m_saveButton;
    
    // Results
    QListWidget* m_resultsList;
    QLabel* m_statusLabel;
    
    // Result tracking
    struct SearchResult {
        QString pageId;
        int pageIndex;
        QString snippet;
        int localIndex;  // Index of this result WITHIN its page (for accurate highlighting)
    };
    QVector<SearchResult> m_results;
    QMap<QListWidgetItem*, int> m_itemToIndex;
    int m_currentResultIndex;
    QString m_currentSearchQuery;
    
    // Navigation cooldown to prevent rapid click spam
    bool m_isNavigating;
    QTimer* m_navigationCooldown;
};

#endif // TEXTSEARCHDOCK_H
