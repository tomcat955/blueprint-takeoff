#include "TradeLensEngine.h"
#include "PdfBackend.h"
#include "CrashHandler.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QDir>
#include <QFileInfo>
#include <QtConcurrent>
#include <QThread>
#include <QDebug>

// ============================================================================
// TradeLensEngine Implementation - Simple Keyword Search
// ============================================================================

TradeLensEngine::TradeLensEngine(QObject* parent)
    : QObject(parent)
{
}

TradeLensEngine::~TradeLensEngine()
{
    cancelSearch();
}

KeywordList TradeLensEngine::loadKeywordList(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "TradeLensEngine: Failed to open keyword list:" << path;
        return KeywordList();
    }
    
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError) {
        qWarning() << "TradeLensEngine: JSON parse error:" << error.errorString();
        return KeywordList();
    }
    
    return KeywordList::fromJson(doc.object());
}

bool TradeLensEngine::saveKeywordList(const KeywordList& list, const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "TradeLensEngine: Failed to open file for writing:" << path;
        return false;
    }
    
    QJsonDocument doc(list.toJson());
    file.write(doc.toJson(QJsonDocument::Indented));
    return true;
}

QString TradeLensEngine::userKeywordListsPath()
{
    QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir dir(appData);
    dir.mkpath("keyword_lists");
    return dir.filePath("keyword_lists");
}

void TradeLensEngine::searchAsync(const QString& pdfPath, int pageCount,
                                   const KeywordList& keywords,
                                   const TradeLensScanOptions& options)
{
    // Prevent concurrent searches
    if (m_isSearching.load()) {
        qWarning() << "[TradeLens] Search already in progress, ignoring request";
        return;
    }
    
    m_isSearching.store(true);
    m_cancelRequested.store(false);
    
    qDebug() << "[TradeLens] Starting search for" << keywords.keywords.size() 
             << "keywords across" << pageCount << "pages";
    
    // Run search in background thread
    QtConcurrent::run([this, pdfPath, pageCount, keywords, options]() {
        CrashHandler::setLastAction("TradeLensEngine::searchAsync - background start");
        
        QVector<KeywordMatch> matches = performSearch(pdfPath, pageCount, keywords, options);
        
        m_isSearching.store(false);
        
        if (m_cancelRequested.load()) {
            qDebug() << "[TradeLens] Search cancelled";
            emit searchError("Search cancelled");
            emit scanError("Search cancelled");
        } else {
            qDebug() << "[TradeLens] Search complete, found" << matches.size() << "matches";
            emit searchComplete(matches);
            emit scanComplete(matches);  // Legacy signal
        }
        
        CrashHandler::setLastAction("TradeLensEngine::searchAsync - background complete");
    });
}

QVector<KeywordMatch> TradeLensEngine::searchSync(const QString& pdfPath, int pageCount,
                                                   const KeywordList& keywords,
                                                   const TradeLensScanOptions& options)
{
    m_isSearching.store(true);
    m_cancelRequested.store(false);
    
    QVector<KeywordMatch> results = performSearch(pdfPath, pageCount, keywords, options);
    
    m_isSearching.store(false);
    return results;
}

void TradeLensEngine::cancelSearch()
{
    m_cancelRequested.store(true);
}

QVector<KeywordMatch> TradeLensEngine::performSearch(const QString& pdfPath, int pageCount,
                                                      const KeywordList& keywords,
                                                      const TradeLensScanOptions& options)
{
    CrashHandler::setLastAction("TradeLensEngine::performSearch - entry");
    qDebug() << "[TradeLens] performSearch() starting";
    
    QVector<KeywordMatch> allMatches;
    
    if (pdfPath.isEmpty() || pageCount <= 0 || keywords.keywords.isEmpty()) {
        qWarning() << "[TradeLens] Invalid parameters!";
        return allMatches;
    }
    
    // Use PdfBackend (PDFium) for searching PDF directly
    PdfBackend& backend = PdfBackend::instance();
    if (!backend.isOpen() || backend.currentPath() != pdfPath) {
        if (!backend.openPdf(pdfPath)) {
            qWarning() << "[TradeLens] Failed to open PDF:" << pdfPath;
            return allMatches;
        }
    }
    
    // Search each page
    for (int page = 0; page < pageCount; ++page) {
        if (m_cancelRequested.load()) {
            qDebug() << "[TradeLens] Cancel requested at page" << page;
            break;
        }
        
        emit progressChanged(page + 1, pageCount);
        
        // Search for each keyword on this page
        for (const QString& keyword : keywords.keywords) {
            if (m_cancelRequested.load()) break;
            if (keyword.isEmpty()) continue;
            
            // Use findText - same method as the working text search
            QVector<QRectF> rects = backend.findText(page, keyword);
            
            // Create a match for each location found
            for (const QRectF& rect : rects) {
                if (!rect.isValid() || rect.isEmpty()) continue;
                
                KeywordMatch match;
                match.page = page;
                match.keyword = keyword;
                match.bbox = rect;
                allMatches.append(match);
            }
        }
    }
    
    // Sort by page, then by Y position (top to bottom)
    std::sort(allMatches.begin(), allMatches.end(),
              [](const KeywordMatch& a, const KeywordMatch& b) {
                  if (a.page != b.page) return a.page < b.page;
                  return a.bbox.y() < b.bbox.y();
              });
    
    // Limit results
    if (allMatches.size() > options.maxFindings) {
        allMatches.resize(options.maxFindings);
    }
    
    qDebug() << "[TradeLens] performSearch() complete, found" << allMatches.size() << "matches";
    CrashHandler::setLastAction("TradeLensEngine::performSearch - complete");
    
    return allMatches;
}
