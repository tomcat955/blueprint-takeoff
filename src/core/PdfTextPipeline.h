#ifndef PDFTEXTPIPELINE_H
#define PDFTEXTPIPELINE_H

#include <QObject>
#include <QVector>
#include <QMutex>
#include <QThreadPool>
#include <QAtomicInt>
#include "../models/Page.h"
#include "ProjectDatabase.h"

class ProjectDatabase;

/**
 * @brief Task for the text extraction pipeline.
 */
struct PipelineTask {
    QString pageId;
    QString sourcePath;
    qint64 sourceMtime = 0;
    int pageIndex = 0;
    int dpi = 150;
    QString dbPath;
};

/**
 * @brief Manages background PDF text extraction pipeline.
 * 
 * Automatically extracts embedded text from PDF pages using multiple
 * strategies (Qt, PDFium), validates results, and stores in database.
 * Pages that fail validation are marked NEEDS_OCR.
 */
class PdfTextPipeline : public QObject
{
    Q_OBJECT

public:
    explicit PdfTextPipeline(QObject* parent = nullptr);
    ~PdfTextPipeline();

    /**
     * @brief Process all pages from a project that need text extraction.
     * @param db ProjectDatabase to use for checking/storing
     * @param pages Vector of pages to process
     */
    void processProject(ProjectDatabase* db, const QVector<Page>& pages);

    /**
     * @brief Process specific pages.
     * @param db ProjectDatabase to use
     * @param pages Pages to process
     */
    void processPages(ProjectDatabase* db, const QVector<Page>& pages);

    /**
     * @brief Cancel all pending tasks.
     */
    void cancel();

    /**
     * @brief Stop the pipeline and mark as shutting down.
     * Workers will not emit signals after this is called.
     */
    void stop();

    /**
     * @brief Check if the pipeline is shutting down.
     * @return true if stop() was called
     */
    bool isShuttingDown() const;

    /**
     * @brief Check if pipeline is currently processing.
     */
    bool isProcessing() const;

    /**
     * @brief Get current progress.
     * @return Pair of (completed, total)
     */
    QPair<int, int> progress() const;

signals:
    /**
     * @brief Emitted when processing starts.
     * @param totalPages Number of pages to process
     */
    void started(int totalPages);

    /**
     * @brief Emitted when a page is processed.
     * @param pageId Page ID
     * @param status Result status (TEXT_OK, NEEDS_OCR, FAILED)
     * @param method Method used (QT, PDFIUM, NONE)
     */
    void pageProcessed(const QString& pageId, const QString& status, const QString& method);

    /**
     * @brief Emitted when all processing is complete.
     * @param successCount Number of pages with usable text
     * @param needsOcrCount Number of pages needing OCR
     * @param failedCount Number of failed pages
     */
    void finished(int successCount, int needsOcrCount, int failedCount);

    /**
     * @brief Emitted on error.
     * @param message Error description
     */
    void error(const QString& message);

    /**
     * @brief Emitted for progress updates.
     * @param current Current page being processed
     * @param total Total pages to process
     * @param message Status message
     */
    void progressUpdated(int current, int total, const QString& message);

public slots:
    void onTaskCompleted(const QString& pageId, const QString& status, const QString& method);

private:
    void queueTasks(ProjectDatabase* db, const QVector<Page>& pages);
    void startNextBatch();
    qint64 getFileMtime(const QString& path) const;

    QThreadPool m_threadPool;
    QVector<PipelineTask> m_taskQueue;
    mutable QMutex m_mutex;
    
    QString m_currentDbPath;
    int m_totalTasks = 0;
    int m_completedTasks = 0;
    int m_successCount = 0;
    int m_needsOcrCount = 0;
    int m_failedCount = 0;
    bool m_cancelled = false;
    QAtomicInt m_shuttingDown;  // Thread-safe shutdown flag
};

#endif // PDFTEXTPIPELINE_H

