#ifndef PDFTEXTEXTRACTIONMANAGER_H
#define PDFTEXTEXTRACTIONMANAGER_H

#include <QObject>
#include <QString>
#include <QVector>
#include <QThreadPool>
#include <QMutex>
#include <QQueue>
#include <QFileInfo>

class Page;
class ProjectDatabase;

/**
 * @brief Manages background PDF text extraction.
 * 
 * Extracts text from PDF pages in a worker thread without blocking the UI.
 * Uses fingerprinting to avoid re-extracting unchanged files.
 */
class PdfTextExtractionManager : public QObject
{
    Q_OBJECT

public:
    explicit PdfTextExtractionManager(QObject* parent = nullptr);
    ~PdfTextExtractionManager();

    /**
     * @brief Ensure text is extracted for all PDF pages in a project.
     * @param db Database connection (must be valid)
     * @param pages List of all pages in the project
     */
    void ensureTextForProject(ProjectDatabase* db, const QVector<Page>& pages);

    /**
     * @brief Ensure text is extracted for specific pages.
     * @param db Database connection (must be valid)
     * @param pages List of pages to extract
     */
    void ensureTextForPages(ProjectDatabase* db, const QVector<Page>& pages);

    /**
     * @brief Cancel all pending extractions.
     */
    void cancel();

    /**
     * @brief Check if extraction is currently running.
     */
    bool isRunning();

signals:
    /**
     * @brief Emitted when extraction starts.
     * @param totalPages Total number of pages to extract
     */
    void extractionStarted(int totalPages);

    /**
     * @brief Emitted when a page finishes extraction.
     * @param currentPage Current page number (1-based)
     * @param totalPages Total pages
     * @param pageId ID of the page that finished
     */
    void pageExtracted(int currentPage, int totalPages, const QString& pageId);

    /**
     * @brief Emitted when all extraction is complete.
     * @param totalExtracted Number of pages extracted
     */
    void extractionFinished(int totalExtracted);

    /**
     * @brief Emitted on error.
     * @param errorMessage Error description
     */
    void extractionError(const QString& errorMessage);

private slots:
    void onTaskCompleted(const QString& pageId);

private:
    struct ExtractionTask {
        QString pageId;
        QString sourcePath;
        qint64 sourceMtime;
        int pageIndex;
        QString dbPath;
    };

    void processQueue();
    static qint64 getFileMtime(const QString& filePath);

    QThreadPool* m_threadPool;
    QQueue<ExtractionTask> m_taskQueue;
    QMutex m_queueMutex;
    int m_totalQueued;
    int m_completedCount;
    bool m_running;
    QString m_currentDbPath;
};

#endif // PDFTEXTEXTRACTIONMANAGER_H

