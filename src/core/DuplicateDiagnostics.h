#ifndef DUPLICATEDIAGNOSTICS_H
#define DUPLICATEDIAGNOSTICS_H

#include <QString>
#include <QFile>
#include <QTextStream>
#include <QStandardPaths>
#include <QDateTime>
#include <QMutex>
#include <QVector>
#include <QRectF>

/**
 * @brief Singleton for duplicate diagnostics logging
 * 
 * Logs detailed information about the text extraction and search pipeline
 * to help diagnose duplicate search results.
 */
class DuplicateDiagnostics
{
public:
    static DuplicateDiagnostics& instance() {
        static DuplicateDiagnostics inst;
        return inst;
    }
    
    void setEnabled(bool enabled) { m_enabled = enabled; }
    bool isEnabled() const { return m_enabled; }
    
    QString logFilePath() const {
        return QStandardPaths::writableLocation(QStandardPaths::TempLocation) 
               + "/blueprint_duplicates.log";
    }
    
    void clear() {
        QFile::remove(logFilePath());
    }
    
    void log(const QString& stage, const QString& message) {
        if (!m_enabled) return;
        
        QMutexLocker locker(&m_mutex);
        QFile file(logFilePath());
        if (file.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream stream(&file);
            stream << QDateTime::currentDateTime().toString("hh:mm:ss.zzz") 
                   << " [" << stage << "] " << message << "\n";
        }
    }
    
    // Log extraction results
    void logExtraction(int pageIndex, int rawCount, int afterDedup, 
                       const QString& searchWord, const QVector<QPair<double,double>>& positions) {
        if (!m_enabled) return;
        
        QString msg = QString("Page %1: Raw=%2 AfterDedup=%3 (removed %4)")
            .arg(pageIndex).arg(rawCount).arg(afterDedup).arg(rawCount - afterDedup);
        log("EXTRACT", msg);
        
        if (!searchWord.isEmpty() && !positions.isEmpty()) {
            msg = QString("  '%1' found at %2 positions:").arg(searchWord).arg(positions.size());
            log("EXTRACT", msg);
            for (int i = 0; i < qMin(positions.size(), 10); ++i) {
                msg = QString("    [%1] x=%2 y=%3")
                    .arg(i).arg(positions[i].first, 0, 'f', 1).arg(positions[i].second, 0, 'f', 1);
                log("EXTRACT", msg);
            }
            if (positions.size() > 10) {
                log("EXTRACT", QString("    ... and %1 more").arg(positions.size() - 10));
            }
        }
    }
    
    // Log search results
    void logSearch(const QString& query, int resultCount, 
                   const QVector<QPair<QString, QRectF>>& results) {
        if (!m_enabled) return;
        
        QString msg = QString("Query '%1' returned %2 results").arg(query).arg(resultCount);
        log("SEARCH", msg);
        
        // Check for duplicates (identical or very close coordinates)
        int dupeCount = 0;
        for (int i = 0; i < results.size(); ++i) {
            const QRectF& r1 = results[i].second;
            
            bool isDupe = false;
            for (int j = 0; j < i; ++j) {
                const QRectF& r2 = results[j].second;
                double dx = qAbs(r1.x() - r2.x());
                double dy = qAbs(r1.y() - r2.y());
                if (dx < 50 && dy < 50) {
                    isDupe = true;
                    dupeCount++;
                    break;
                }
            }
            
            QString marker = isDupe ? " <-- DUPLICATE!" : "";
            msg = QString("  [%1] page=%2 x=%3 y=%4 w=%5 h=%6%7")
                .arg(i)
                .arg(results[i].first)
                .arg(r1.x(), 0, 'f', 1)
                .arg(r1.y(), 0, 'f', 1)
                .arg(r1.width(), 0, 'f', 1)
                .arg(r1.height(), 0, 'f', 1)
                .arg(marker);
            log("SEARCH", msg);
        }
        
        if (dupeCount > 0) {
            log("SEARCH", QString("  *** FOUND %1 DUPLICATES ***").arg(dupeCount));
        }
    }
    
    // Log navigation
    void logNavigation(int resultIndex, int totalResults, const QRectF& rect) {
        if (!m_enabled) return;
        
        QString msg = QString("Navigate to result %1 of %2 -> x=%3 y=%4")
            .arg(resultIndex + 1).arg(totalResults)
            .arg(rect.x(), 0, 'f', 1).arg(rect.y(), 0, 'f', 1);
        log("NAV", msg);
    }
    
private:
    DuplicateDiagnostics() : m_enabled(false) {}
    
    bool m_enabled;
    QMutex m_mutex;
};

#define DIAG_LOG(stage, msg) DuplicateDiagnostics::instance().log(stage, msg)

#endif // DUPLICATEDIAGNOSTICS_H











