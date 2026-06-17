#ifndef TRADELENSDOCK_H
#define TRADELENSDOCK_H

#include <QDockWidget>
#include <QComboBox>
#include <QPushButton>
#include <QTableWidget>
#include <QProgressBar>
#include <QLabel>
#include <QVector>

#include "../core/TradeLensModels.h"
#include "../core/TradeLensEngine.h"

class ProjectDatabase;

/**
 * @brief Dock widget for keyword list search.
 * 
 * Simple interface:
 * - Dropdown to select keyword list (Railings, Structural Steel, etc.)
 * - Search button
 * - Flat list of results: Page X - KEYWORD (click to go there)
 */
class TradeLensDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit TradeLensDock(QWidget* parent = nullptr);
    ~TradeLensDock() override;

    /**
     * @brief Set the database (legacy, no longer needed).
     */
    void setDatabase(ProjectDatabase* db) { Q_UNUSED(db) }

    /**
     * @brief Set the current PDF file path and page count.
     */
    void setPdfInfo(const QString& pdfPath, int pageCount);

    /**
     * @brief Clear all results and reset state.
     */
    void clear();

    /**
     * @brief Get the currently selected keyword list.
     */
    KeywordList currentKeywordList() const;
    
    // Legacy alias
    KeywordList currentLens() const { return currentKeywordList(); }

    /**
     * @brief Get the current matches.
     */
    QVector<KeywordMatch> matches() const { return m_matches; }
    
    // Legacy alias
    QVector<KeywordMatch> findings() const { return m_matches; }

    /**
     * @brief Refresh keyword lists from storage.
     * Call this after lists are modified in KeywordListManager.
     */
    void refreshKeywordLists();

signals:
    /**
     * @brief Emitted when user clicks on a match to navigate.
     * @param pageIndex Page to navigate to
     * @param bbox Bounding box to highlight
     * @param keywords The keyword that was matched (as QStringList for compatibility)
     */
    void findingSelected(int pageIndex, QRectF bbox, QStringList keywords);

    /**
     * @brief Emitted when keyword list is modified via editor.
     */
    void keywordListModified();
    
    // Legacy alias
    void lensModified();

public slots:
    /**
     * @brief Start a search operation.
     */
    void startSearch();
    
    // Legacy alias
    void startScan() { startSearch(); }
    
    /**
     * @brief Check if a scan is currently in progress.
     */
    bool isScanning() const { return m_isScanning; }

private slots:
    void onKeywordListChanged(int index);
    void onSearchClicked();
    void onMatchClicked(int row, int column);
    void onProgressChanged(int current, int total);
    void onSearchComplete(QVector<KeywordMatch> matches);
    void onSearchError(QString error);

private:
    void setupUi();
    void loadKeywordLists();
    void populateResultsTable();

    // UI components
    QComboBox* m_listCombo;
    QPushButton* m_searchButton;
    QProgressBar* m_progressBar;
    QLabel* m_statusLabel;
    QTableWidget* m_resultsTable;

    // Data
    QString m_pdfPath;
    int m_pageCount = 0;
    QVector<KeywordList> m_keywordLists;
    QVector<KeywordMatch> m_matches;
    bool m_isScanning = false;

    // Engine
    TradeLensEngine* m_engine;
};

#endif // TRADELENSDOCK_H
