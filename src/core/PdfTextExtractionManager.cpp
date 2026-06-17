#include "PdfTextExtractionManager.h"
#include "../models/Page.h"
#include "ProjectDatabase.h"
#include "PdfiumTextExtractor.h"

#include <QRunnable>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>
#include <QMetaObject>
#include <QDebug>

/**
 * @brief Worker task for extracting text from a single PDF page.
 */
class ExtractionWorker : public QRunnable
{
public:
    ExtractionWorker(PdfTextExtractionManager* manager, const QString& dbPath, 
                     const QString& pageId, const QString& sourcePath, 
                     qint64 sourceMtime, int pageIndex)
        : m_manager(manager)
        , m_dbPath(dbPath)
        , m_pageId(pageId)
        , m_sourcePath(sourcePath)
        , m_sourceMtime(sourceMtime)
        , m_pageIndex(pageIndex)
    {
        setAutoDelete(true);
    }

    void run() override
    {
        // Create a separate database connection for this thread
        QString connectionName = QString("extraction_%1").arg(reinterpret_cast<quintptr>(this));
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        db.setDatabaseName(m_dbPath);
        
        // #region agent log H10
        { QFile f("c:\\Users\\User\\quoting\\.cursor\\debug.log"); if(f.open(QIODevice::Append|QIODevice::Text)) { QTextStream s(&f); s << "{\"hypothesisId\":\"H10\",\"location\":\"ExtractionWorker::run\",\"message\":\"db path\",\"data\":{\"dbPath\":\"" << m_dbPath << "\",\"pageIndex\":" << m_pageIndex << "},\"timestamp\":" << QDateTime::currentMSecsSinceEpoch() << "}\n"; f.close(); } }
        // #endregion
        
        if (!db.open()) {
            // SAFETY: Clean up connection name even when open fails
            QString errorText = db.lastError().text();
            db.close();
            QSqlDatabase::removeDatabase(connectionName);
            qWarning() << "Failed to open database for extraction at" << m_dbPath 
                      << "page" << m_pageIndex << ":" << errorText;
            QMetaObject::invokeMethod(m_manager, "onTaskCompleted", Qt::QueuedConnection,
                                      Q_ARG(QString, m_pageId));
            return;
        }

        // Check if full extraction is still needed (file might have changed)
        QSqlQuery checkTextQuery(db);
        checkTextQuery.prepare(R"(
            SELECT COUNT(*) FROM pdf_page_text 
            WHERE source_path = ? AND source_mtime = ? AND page_index = ?
        )");
        checkTextQuery.addBindValue(m_sourcePath);
        checkTextQuery.addBindValue(m_sourceMtime);
        checkTextQuery.addBindValue(m_pageIndex);
        
        bool hasPageText = checkTextQuery.exec() && checkTextQuery.next() && checkTextQuery.value(0).toInt() > 0;
        
        // Also check if word boxes exist
        QSqlQuery checkBoxQuery(db);
        checkBoxQuery.prepare(R"(
            SELECT COUNT(*) FROM pdf_word_boxes 
            WHERE source_path = ? AND source_mtime = ? AND page_index = ?
        )");
        checkBoxQuery.addBindValue(m_sourcePath);
        checkBoxQuery.addBindValue(m_sourceMtime);
        checkBoxQuery.addBindValue(m_pageIndex);
        
        bool hasWordBoxes = checkBoxQuery.exec() && checkBoxQuery.next() && checkBoxQuery.value(0).toInt() > 0;
        
        // #region agent log H2
        { QFile f("c:\\Users\\User\\quoting\\.cursor\\debug.log"); if(f.open(QIODevice::Append|QIODevice::Text)) { QTextStream s(&f); s << "{\"hypothesisId\":\"H2\",\"location\":\"ExtractionWorker::run\",\"message\":\"cache check\",\"data\":{\"pageIndex\":" << m_pageIndex << ",\"hasPageText\":" << hasPageText << ",\"hasWordBoxes\":" << hasWordBoxes << "},\"timestamp\":" << QDateTime::currentMSecsSinceEpoch() << "}\n"; f.close(); } }
        // #endregion
        
        if (hasPageText && hasWordBoxes) {
            // Both already extracted, skip
            db.close();
            QSqlDatabase::removeDatabase(connectionName);
            QMetaObject::invokeMethod(m_manager, "onTaskCompleted", Qt::QueuedConnection,
                                      Q_ARG(QString, m_pageId));
            return;
        }

        // Extract text (or reuse existing) using PDFium
        PdfiumTextExtractor extractor;
        QString text;
        bool needsOcr = false;
        
        if (!hasPageText) {
            // Need to extract page text using PDFium
            QVector<TextRun> runs;
            if (extractor.extractTextRuns(m_sourcePath, m_pageIndex, 150, runs)) {
                // Concatenate all text runs
                QStringList textParts;
                for (const TextRun& run : runs) {
                    textParts.append(run.text);
                }
                text = textParts.join(" ");
            }
            needsOcr = text.trimmed().isEmpty();

            // Store full page text in database
            QString snippet = text.left(200).simplified();
            if (text.length() > 200) {
                snippet += "...";
            }

            qint64 updatedAt = QDateTime::currentSecsSinceEpoch();

            QSqlQuery insertQuery(db);
            insertQuery.prepare(R"(
                INSERT OR REPLACE INTO pdf_page_text 
                    (page_id, source_path, source_mtime, page_index, text, snippet, needs_ocr, updated_at)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?)
            )");
            insertQuery.addBindValue(m_pageId);
            insertQuery.addBindValue(m_sourcePath);
            insertQuery.addBindValue(m_sourceMtime);
            insertQuery.addBindValue(m_pageIndex);
            insertQuery.addBindValue(text);
            insertQuery.addBindValue(snippet);
            insertQuery.addBindValue(needsOcr ? 1 : 0);
            insertQuery.addBindValue(updatedAt);

            if (!insertQuery.exec()) {
                qWarning() << "Failed to store extracted text:" << insertQuery.lastError().text();
            }
        } else {
            // Page text exists, check if it needs OCR
            QSqlQuery getTextQuery(db);
            getTextQuery.prepare("SELECT needs_ocr FROM pdf_page_text WHERE source_path = ? AND source_mtime = ? AND page_index = ?");
            getTextQuery.addBindValue(m_sourcePath);
            getTextQuery.addBindValue(m_sourceMtime);
            getTextQuery.addBindValue(m_pageIndex);
            if (getTextQuery.exec() && getTextQuery.next()) {
                needsOcr = getTextQuery.value(0).toInt() != 0;
            }
        }

        // If we have text and no word boxes yet, extract word boxes
        if (!needsOcr && !hasWordBoxes) {
            // #region agent log H2
            { QFile f("c:\\Users\\User\\quoting\\.cursor\\debug.log"); if(f.open(QIODevice::Append|QIODevice::Text)) { QTextStream s(&f); s << "{\"hypothesisId\":\"H2\",\"location\":\"ExtractionWorker::run:extractWordBoxes\",\"message\":\"starting word box extraction\",\"data\":{\"pageIndex\":" << m_pageIndex << "},\"timestamp\":" << QDateTime::currentMSecsSinceEpoch() << "}\n"; f.close(); } }
            // #endregion
            
            // First delete any existing word boxes for this page
            QSqlQuery deleteBoxes(db);
            deleteBoxes.prepare(R"(
                DELETE FROM pdf_word_boxes 
                WHERE source_path = ? AND source_mtime = ? AND page_index = ?
            )");
            deleteBoxes.addBindValue(m_sourcePath);
            deleteBoxes.addBindValue(m_sourceMtime);
            deleteBoxes.addBindValue(m_pageIndex);
            deleteBoxes.exec();

            // Extract text runs with PIXEL coordinates using PDFium
            QVector<TextRun> textRuns;
            extractor.extractTextRuns(m_sourcePath, m_pageIndex, 150, textRuns);
            
            qDebug() << "[EXTRACT] Page" << m_pageIndex << "extracted" << textRuns.size() << "text runs";
            
            if (!textRuns.isEmpty()) {
                db.transaction();
                
                QSqlQuery boxQuery(db);
                boxQuery.prepare(R"(
                    INSERT INTO pdf_word_boxes 
                        (source_path, source_mtime, page_index, word, x_px, y_px, w_px, h_px)
                    VALUES (:source_path, :source_mtime, :page_index, :word, :x_px, :y_px, :w_px, :h_px)
                )");
                
                int storedCount = 0;
                bool firstErrorLogged = false;
                QString firstErrorWord;
                QString firstErrorText;
                for (const TextRun& run : textRuns) {
                    boxQuery.bindValue(":source_path", m_sourcePath);
                    boxQuery.bindValue(":source_mtime", m_sourceMtime);
                    boxQuery.bindValue(":page_index", m_pageIndex);
                    boxQuery.bindValue(":word", run.text);
                    boxQuery.bindValue(":x_px", run.bboxPx.x());
                    boxQuery.bindValue(":y_px", run.bboxPx.y());
                    boxQuery.bindValue(":w_px", run.bboxPx.width());
                    boxQuery.bindValue(":h_px", run.bboxPx.height());
                    
                    if (boxQuery.exec()) {
                        storedCount++;
                    } else {
                        if (!firstErrorLogged) {
                            firstErrorLogged = true;
                            firstErrorWord = run.text;
                            firstErrorText = boxQuery.lastError().text();
                        }
                        qWarning() << "Failed to store word box:" << boxQuery.lastError().text();
                    }
                }
                
                if (firstErrorLogged) {
                    qWarning() << "[EXTRACT] First SQL error for word" << firstErrorWord << ":" << firstErrorText;
                }
                
                db.commit();
                qDebug() << "[EXTRACT] Stored" << storedCount << "word boxes for page" << m_pageIndex;
            }
        }

        db.close();
        QSqlDatabase::removeDatabase(connectionName);
        
        // Notify manager of completion
        QMetaObject::invokeMethod(m_manager, "onTaskCompleted", Qt::QueuedConnection,
                                  Q_ARG(QString, m_pageId));
    }

private:
    PdfTextExtractionManager* m_manager;
    QString m_dbPath;
    QString m_pageId;
    QString m_sourcePath;
    qint64 m_sourceMtime;
    int m_pageIndex;
};

PdfTextExtractionManager::PdfTextExtractionManager(QObject* parent)
    : QObject(parent)
    , m_threadPool(new QThreadPool(this))
    , m_totalQueued(0)
    , m_completedCount(0)
    , m_running(false)
{
    // Use 1 thread for extraction to reduce mutex contention with UI thread
    m_threadPool->setMaxThreadCount(1);
}

PdfTextExtractionManager::~PdfTextExtractionManager()
{
    cancel();
}

void PdfTextExtractionManager::ensureTextForProject(ProjectDatabase* db, const QVector<Page>& pages)
{
    if (!db || !db->isOpen()) {
        return;
    }

    QMutexLocker locker(&m_queueMutex);
    
    QString dbPath = db->filePath();
    m_currentDbPath = dbPath;
    QVector<ExtractionTask> tasksToQueue;

    for (const Page& page : pages) {
        if (page.type() != Page::Pdf) {
            continue;
        }

        QString sourcePath = page.sourcePath();
        qint64 mtime = getFileMtime(sourcePath);
        
        if (mtime == 0) {
            // File doesn't exist or can't be read
            continue;
        }

        // Check if extraction is needed
        if (!db->needsExtraction(sourcePath, mtime, page.pdfPageIndex())) {
            continue;
        }

        ExtractionTask task;
        task.pageId = page.id();
        task.sourcePath = sourcePath;
        task.sourceMtime = mtime;
        task.pageIndex = page.pdfPageIndex();
        task.dbPath = dbPath;
        tasksToQueue.append(task);
    }

    if (tasksToQueue.isEmpty()) {
        return;
    }

    // Add to queue
    for (const ExtractionTask& task : tasksToQueue) {
        m_taskQueue.enqueue(task);
    }

    m_totalQueued = m_taskQueue.size();
    m_completedCount = 0;
    m_running = true;

    locker.unlock();

    emit extractionStarted(m_totalQueued);

    // Process queue
    processQueue();
}

void PdfTextExtractionManager::ensureTextForPages(ProjectDatabase* db, const QVector<Page>& pages)
{
    if (!db || !db->isOpen()) {
        return;
    }

    QMutexLocker locker(&m_queueMutex);
    
    QString dbPath = db->filePath();
    m_currentDbPath = dbPath;
    QVector<ExtractionTask> tasksToQueue;

    for (const Page& page : pages) {
        if (page.type() != Page::Pdf) {
            continue;
        }

        QString sourcePath = page.sourcePath();
        qint64 mtime = getFileMtime(sourcePath);
        
        if (mtime == 0) {
            continue;
        }

        // Check if extraction is needed
        if (!db->needsExtraction(sourcePath, mtime, page.pdfPageIndex())) {
            continue;
        }

        ExtractionTask task;
        task.pageId = page.id();
        task.sourcePath = sourcePath;
        task.sourceMtime = mtime;
        task.pageIndex = page.pdfPageIndex();
        task.dbPath = dbPath;
        tasksToQueue.append(task);
    }

    if (tasksToQueue.isEmpty()) {
        return;
    }

    // Add to queue
    for (const ExtractionTask& task : tasksToQueue) {
        m_taskQueue.enqueue(task);
    }

    m_totalQueued = m_taskQueue.size();
    m_completedCount = 0;
    m_running = true;

    locker.unlock();

    emit extractionStarted(m_totalQueued);

    // Process queue
    processQueue();
}

void PdfTextExtractionManager::cancel()
{
    QMutexLocker locker(&m_queueMutex);
    m_taskQueue.clear();
    m_running = false;
    m_totalQueued = 0;
    m_completedCount = 0;
}

bool PdfTextExtractionManager::isRunning()
{
    QMutexLocker locker(&m_queueMutex);
    return m_running && !m_taskQueue.isEmpty();
}

void PdfTextExtractionManager::processQueue()
{
    QMutexLocker locker(&m_queueMutex);

    if (m_taskQueue.isEmpty()) {
        if (m_running) {
            m_running = false;
            locker.unlock();
            emit extractionFinished(m_completedCount);
        }
        return;
    }

    // Submit up to maxThreadCount tasks
    int maxConcurrent = m_threadPool->maxThreadCount();
    int activeCount = m_threadPool->activeThreadCount();
    int toSubmit = qMin(maxConcurrent - activeCount, m_taskQueue.size());

    for (int i = 0; i < toSubmit && !m_taskQueue.isEmpty(); ++i) {
        ExtractionTask task = m_taskQueue.dequeue();
        
        ExtractionWorker* worker = new ExtractionWorker(
            this, task.dbPath, task.pageId, task.sourcePath, 
            task.sourceMtime, task.pageIndex);
        
        m_threadPool->start(worker);
    }

    // If queue is empty and no active threads, we're done
    if (m_taskQueue.isEmpty() && m_threadPool->activeThreadCount() == 0) {
        m_running = false;
        locker.unlock();
        emit extractionFinished(m_completedCount);
    }
}

void PdfTextExtractionManager::onTaskCompleted(const QString& pageId)
{
    QMutexLocker locker(&m_queueMutex);
    
    m_completedCount++;
    
    int currentPage = m_completedCount;
    int totalPages = m_totalQueued;
    
    locker.unlock();
    
    emit pageExtracted(currentPage, totalPages, pageId);
    
    // Process next batch
    processQueue();
}

qint64 PdfTextExtractionManager::getFileMtime(const QString& filePath)
{
    QFileInfo info(filePath);
    if (!info.exists()) {
        return 0;
    }
    return info.lastModified().toSecsSinceEpoch();
}

