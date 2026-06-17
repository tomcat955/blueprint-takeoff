#ifndef TRADELENSENGINE_H
#define TRADELENSENGINE_H

#include <QObject>
#include <QString>
#include <QVector>
#include <atomic>

#include "TradeLensModels.h"

/**
 * @brief Simple keyword search engine for PDFs.
 * 
 * Searches PDF pages for keywords from a KeywordList.
 * Uses findTextRects() (same as text search) for accurate results.
 * 
 * Simple pipeline:
 * 1. For each page
 * 2. For each keyword in the list
 * 3. Search PDF and collect matches
 * 4. Return flat list of KeywordMatch results
 */
class TradeLensEngine : public QObject
{
    Q_OBJECT
    
public:
    explicit TradeLensEngine(QObject* parent = nullptr);
    ~TradeLensEngine() override;
    
    /**
     * @brief Load a keyword list from JSON file.
     * @param path Path to JSON file
     * @return Loaded list, or empty list on error
     */
    static KeywordList loadKeywordList(const QString& path);
    
    /**
     * @brief Save a keyword list to JSON file.
     * @param list List to save
     * @param path Path to JSON file
     * @return true if successful
     */
    static bool saveKeywordList(const KeywordList& list, const QString& path);
    
    /**
     * @brief Get the user's custom keyword lists directory.
     */
    static QString userKeywordListsPath();
    
    /**
     * @brief Start an asynchronous search.
     * @param pdfPath Path to PDF file
     * @param pageCount Number of pages
     * @param keywords Keyword list to search for
     * @param options Search options
     */
    void searchAsync(const QString& pdfPath, int pageCount,
                     const KeywordList& keywords,
                     const TradeLensScanOptions& options = TradeLensScanOptions());
    
    /**
     * @brief Perform a synchronous search (for testing).
     */
    QVector<KeywordMatch> searchSync(const QString& pdfPath, int pageCount,
                                      const KeywordList& keywords,
                                      const TradeLensScanOptions& options = TradeLensScanOptions());
    
    /**
     * @brief Cancel a running search.
     */
    void cancelSearch();
    
    /**
     * @brief Check if a search is currently running.
     */
    bool isSearching() const { return m_isSearching.load(); }
    
    // Legacy aliases for compatibility
    void scanAsync(const QString& pdfPath, int pageCount,
                   const KeywordList& keywords, const QString& dbPath,
                   const TradeLensScanOptions& options = TradeLensScanOptions()) {
        Q_UNUSED(dbPath)  // No longer needed - we search PDF directly
        searchAsync(pdfPath, pageCount, keywords, options);
    }
    
    void cancelScan() { cancelSearch(); }
    bool isScanning() const { return isSearching(); }
    
signals:
    /**
     * @brief Emitted during search with progress updates.
     * @param current Current page being processed
     * @param total Total number of pages
     */
    void progressChanged(int current, int total);
    
    /**
     * @brief Emitted when search completes successfully.
     * @param matches Vector of keyword matches
     */
    void searchComplete(QVector<KeywordMatch> matches);
    
    // Legacy signal for compatibility
    void scanComplete(QVector<KeywordMatch> matches);
    
    /**
     * @brief Emitted when search fails.
     * @param error Error message
     */
    void searchError(QString error);
    
    // Legacy signal for compatibility  
    void scanError(QString error);
    
private:
    // Perform the actual search
    QVector<KeywordMatch> performSearch(const QString& pdfPath, int pageCount,
                                         const KeywordList& keywords,
                                         const TradeLensScanOptions& options);
    
    std::atomic<bool> m_isSearching{false};
    std::atomic<bool> m_cancelRequested{false};
};

// Legacy type aliases
using LensTemplate = KeywordList;
using TradeLensFinding = KeywordMatch;
struct LensPatch { bool isEmpty() const { return true; } };

#endif // TRADELENSENGINE_H
