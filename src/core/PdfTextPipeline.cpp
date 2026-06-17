#include "PdfTextPipeline.h"
#include "PdfiumTextExtractor.h"
#include "TextValidator.h"
#include "ProjectDatabase.h"
#include "DuplicateDiagnostics.h"

#include <QRunnable>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QFileInfo>
#include <QDebug>
#include <QSet>
#include <QtMath>

// ============================================================================
// Pipeline Worker (runs in thread pool)
// ============================================================================

class PipelineWorker : public QRunnable
{
public:
    PipelineWorker(PdfTextPipeline* pipeline, const PipelineTask& task)
        : m_pipeline(pipeline)
        , m_task(task)
    {
        setAutoDelete(true);
    }

    void run() override
    {
        QString status = "FAILED";
        QString method = "NONE";

        // Create separate database connection for this thread
        QString connectionName = QString("pipeline_%1_%2")
            .arg(reinterpret_cast<quintptr>(this))
            .arg(m_task.pageIndex);
        
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
            db.setDatabaseName(m_task.dbPath);
            
            if (!db.open()) {
                // SAFETY: Clean up connection name even when open fails
                QString errorText = db.lastError().text();
                db.close();
                QSqlDatabase::removeDatabase(connectionName);
                qWarning() << "PipelineWorker: Failed to open database at" << m_task.dbPath 
                          << "for page" << m_task.pageIndex << ":" << errorText;
                if (!m_pipeline->isShuttingDown()) {
                    QMetaObject::invokeMethod(m_pipeline, "onTaskCompleted", Qt::QueuedConnection,
                                              Q_ARG(QString, m_task.pageId),
                                              Q_ARG(QString, status),
                                              Q_ARG(QString, method));
                }
                return;
            }

            // Extract text using PDFium
            PdfiumTextExtractor extractor;
            QVector<TextRun> runs;
            QString fullText;
            bool success = false;
            
            if (extractor.extractTextRuns(m_task.sourcePath, m_task.pageIndex, m_task.dpi, runs)) {
                // Concatenate all text runs
                QStringList textParts;
                for (const TextRun& run : runs) {
                    textParts.append(run.text);
                }
                fullText = textParts.join(" ");
                success = !fullText.isEmpty();
            }
            
            method = "PDFIUM";
            
            // Validate the extracted text
            ValidationResult validation = TextValidator::validate(fullText);

            // Determine status based on validation
            if (success && validation.isUsable) {
                status = "TEXT_OK";
            } else if (!fullText.isEmpty()) {
                status = "NEEDS_OCR";
            } else {
                status = "FAILED";
            }

            // Store results in database
            QSqlQuery query(db);
            
            // Store text status
            qint64 updatedAt = QDateTime::currentSecsSinceEpoch();
            query.prepare(R"(
                INSERT OR REPLACE INTO page_text_status 
                    (source_path, source_mtime, page_index, dpi, text_status, text_method,
                     char_count, word_count, garbage_ratio, updated_at)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            )");
            query.addBindValue(m_task.sourcePath);
            query.addBindValue(m_task.sourceMtime);
            query.addBindValue(m_task.pageIndex);
            query.addBindValue(m_task.dpi);
            query.addBindValue(status);
            query.addBindValue(method);
            query.addBindValue(validation.charCount);
            query.addBindValue(validation.wordCount);
            query.addBindValue(validation.garbageRatio);
            query.addBindValue(updatedAt);
            
            if (!query.exec()) {
                qWarning() << "PipelineWorker: Failed to store text status:" << query.lastError().text();
            }

            // Store full text
            if (!fullText.isEmpty()) {
                query.prepare(R"(
                    INSERT OR REPLACE INTO page_full_text 
                        (source_path, source_mtime, page_index, dpi, backend, full_text)
                    VALUES (?, ?, ?, ?, ?, ?)
                )");
                query.addBindValue(m_task.sourcePath);
                query.addBindValue(m_task.sourceMtime);
                query.addBindValue(m_task.pageIndex);
                query.addBindValue(m_task.dpi);
                query.addBindValue("PDFIUM");
                query.addBindValue(fullText);
                
                if (!query.exec()) {
                    qWarning() << "PipelineWorker: Failed to store full text:" << query.lastError().text();
                }
            }

            // Store text boxes (using TextRun from PDFium)
            if (!runs.isEmpty()) {
                int rawBoxCount = runs.size();
                
                // First delete existing boxes for this page
                query.prepare(R"(
                    DELETE FROM text_boxes 
                    WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
                )");
                query.addBindValue(m_task.sourcePath);
                query.addBindValue(m_task.sourceMtime);
                query.addBindValue(m_task.pageIndex);
                query.addBindValue(m_task.dpi);
                query.exec();
                int deleted = query.numRowsAffected();
                
                DIAG_LOG("STORAGE", QString("Page %1: deleted %2 old boxes")
                         .arg(m_task.pageIndex).arg(deleted));

                // Deduplicate runs before inserting
                // Key: word + position with 100px tolerance
                QSet<QString> seenBoxes;
                QVector<TextRun> uniqueRuns;
                int storageDupes = 0;
                for (const TextRun& run : runs) {
                    QString key = QString("%1|%2|%3")
                        .arg(run.text.toLower())
                        .arg(qRound(run.bboxPx.x() / 100))
                        .arg(qRound(run.bboxPx.y() / 100));
                    if (!seenBoxes.contains(key)) {
                        seenBoxes.insert(key);
                        uniqueRuns.append(run);
                    } else {
                        storageDupes++;
                    }
                }
                
                DIAG_LOG("STORAGE", QString("Page %1: pipeline dedup removed %2 (from %3 to %4)")
                         .arg(m_task.pageIndex).arg(storageDupes).arg(rawBoxCount).arg(uniqueRuns.size()));

                // Insert unique runs only
                db.transaction();
                query.prepare(R"(
                    INSERT OR IGNORE INTO text_boxes 
                        (source_path, source_mtime, page_index, dpi, backend, text, x_px, y_px, w_px, h_px, confidence)
                    VALUES (:path, :mtime, :page, :dpi, :backend, :text, :x, :y, :w, :h, :conf)
                )");

                int inserted = 0;
                for (const TextRun& run : uniqueRuns) {
                    query.bindValue(":path", m_task.sourcePath);
                    query.bindValue(":mtime", m_task.sourceMtime);
                    query.bindValue(":page", m_task.pageIndex);
                    query.bindValue(":dpi", m_task.dpi);
                    query.bindValue(":backend", "PDFIUM");
                    query.bindValue(":text", run.text);
                    query.bindValue(":x", run.bboxPx.x());
                    query.bindValue(":y", run.bboxPx.y());
                    query.bindValue(":w", run.bboxPx.width());
                    query.bindValue(":h", run.bboxPx.height());
                    query.bindValue(":conf", QVariant());  // No confidence for embedded text

                    if (query.exec()) {
                        if (query.numRowsAffected() > 0) {
                            inserted++;
                        }
                    } else {
                        qWarning() << "PipelineWorker: Failed to store text box:" << query.lastError().text();
                    }
                }
                db.commit();
                
                DIAG_LOG("STORAGE", QString("Page %1: inserted %2 boxes (attempted %3)")
                         .arg(m_task.pageIndex).arg(inserted).arg(uniqueRuns.size()));
                
                // Verify by counting what's actually in the DB now
                query.prepare(R"(
                    SELECT COUNT(*) FROM text_boxes 
                    WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
                )");
                query.addBindValue(m_task.sourcePath);
                query.addBindValue(m_task.sourceMtime);
                query.addBindValue(m_task.pageIndex);
                query.addBindValue(m_task.dpi);
                if (query.exec() && query.next()) {
                    int actualCount = query.value(0).toInt();
                    DIAG_LOG("STORAGE", QString("Page %1: DB now has %2 boxes (expected %3)")
                             .arg(m_task.pageIndex).arg(actualCount).arg(uniqueRuns.size()));
                    if (actualCount != uniqueRuns.size()) {
                        DIAG_LOG("STORAGE", QString("  *** MISMATCH! DB constraint may have rejected duplicates ***"));
                    }
                }
            }

            db.close();
        }
        
        QSqlDatabase::removeDatabase(connectionName);

        // Notify pipeline of completion - but only if not shutting down
        // This prevents crashes from signals being delivered after destruction
        if (!m_pipeline->isShuttingDown()) {
            QMetaObject::invokeMethod(m_pipeline, "onTaskCompleted", Qt::QueuedConnection,
                                      Q_ARG(QString, m_task.pageId),
                                      Q_ARG(QString, status),
                                      Q_ARG(QString, method));
        }
    }

private:
    PdfTextPipeline* m_pipeline;
    PipelineTask m_task;
};

// ============================================================================
// PdfTextPipeline Implementation
// ============================================================================

PdfTextPipeline::PdfTextPipeline(QObject* parent)
    : QObject(parent)
    , m_shuttingDown(0)
{
    m_threadPool.setMaxThreadCount(1);  // Serialize extractions to reduce mutex contention
}

PdfTextPipeline::~PdfTextPipeline()
{
    stop();
    m_threadPool.waitForDone(5000);
}

void PdfTextPipeline::stop()
{
    m_shuttingDown.storeRelease(1);  // Thread-safe flag
    cancel();
}

bool PdfTextPipeline::isShuttingDown() const
{
    return m_shuttingDown.loadAcquire() != 0;
}

void PdfTextPipeline::processProject(ProjectDatabase* db, const QVector<Page>& pages)
{
    if (!db || !db->isOpen()) {
        emit error("Database not open");
        return;
    }

    queueTasks(db, pages);
}

void PdfTextPipeline::processPages(ProjectDatabase* db, const QVector<Page>& pages)
{
    processProject(db, pages);
}

void PdfTextPipeline::cancel()
{
    QMutexLocker locker(&m_mutex);
    m_cancelled = true;
    m_taskQueue.clear();
    m_threadPool.clear();
}

bool PdfTextPipeline::isProcessing() const
{
    QMutexLocker locker(&m_mutex);
    return m_completedTasks < m_totalTasks && !m_cancelled;
}

QPair<int, int> PdfTextPipeline::progress() const
{
    QMutexLocker locker(&m_mutex);
    return {m_completedTasks, m_totalTasks};
}

void PdfTextPipeline::queueTasks(ProjectDatabase* db, const QVector<Page>& pages)
{
    QMutexLocker locker(&m_mutex);
    
    m_currentDbPath = db->filePath();
    m_cancelled = false;
    m_completedTasks = 0;
    m_successCount = 0;
    m_needsOcrCount = 0;
    m_failedCount = 0;
    m_taskQueue.clear();

    const int dpi = 150;  // Standard render DPI

    for (const Page& page : pages) {
        if (page.type() != Page::Pdf) {
            continue;  // Only process PDF pages
        }

        QString sourcePath = page.sourcePath();
        qint64 mtime = getFileMtime(sourcePath);
        
        if (mtime == 0) {
            continue;  // File doesn't exist
        }

        // Check if extraction is needed
        if (!db->needsTextExtraction(sourcePath, mtime, page.pdfPageIndex(), dpi)) {
            continue;  // Already extracted
        }

        PipelineTask task;
        task.pageId = page.id();
        task.sourcePath = sourcePath;
        task.sourceMtime = mtime;
        task.pageIndex = page.pdfPageIndex();
        task.dpi = dpi;
        task.dbPath = m_currentDbPath;
        
        m_taskQueue.append(task);
    }

    m_totalTasks = m_taskQueue.size();
    
    DIAG_LOG("STORAGE", QString("Pipeline queued %1 tasks for processing").arg(m_totalTasks));
    
    if (m_totalTasks == 0) {
        emit finished(0, 0, 0);
        return;
    }

    emit started(m_totalTasks);
    
    locker.unlock();
    startNextBatch();
}

void PdfTextPipeline::startNextBatch()
{
    QMutexLocker locker(&m_mutex);
    
    if (m_cancelled || m_taskQueue.isEmpty()) {
        return;
    }

    // Start workers for queued tasks
    while (!m_taskQueue.isEmpty() && m_threadPool.activeThreadCount() < m_threadPool.maxThreadCount()) {
        PipelineTask task = m_taskQueue.takeFirst();
        PipelineWorker* worker = new PipelineWorker(this, task);
        m_threadPool.start(worker);
    }
}

void PdfTextPipeline::onTaskCompleted(const QString& pageId, const QString& status, const QString& method)
{
    // Don't process if we're shutting down
    if (isShuttingDown()) {
        return;
    }
    
    QMutexLocker locker(&m_mutex);
    
    m_completedTasks++;
    
    if (status == "TEXT_OK") {
        m_successCount++;
    } else if (status == "NEEDS_OCR") {
        m_needsOcrCount++;
    } else {
        m_failedCount++;
    }

    // Only emit signals if not shutting down
    if (!isShuttingDown()) {
        emit pageProcessed(pageId, status, method);
        emit progressUpdated(m_completedTasks, m_totalTasks,
                             QString("Processing page %1/%2").arg(m_completedTasks).arg(m_totalTasks));

        if (m_completedTasks >= m_totalTasks) {
            emit finished(m_successCount, m_needsOcrCount, m_failedCount);
        } else if (!m_taskQueue.isEmpty()) {
            locker.unlock();
            startNextBatch();
        }
    }
}

qint64 PdfTextPipeline::getFileMtime(const QString& path) const
{
    QFileInfo info(path);
    if (!info.exists()) {
        return 0;
    }
    return info.lastModified().toSecsSinceEpoch();
}

