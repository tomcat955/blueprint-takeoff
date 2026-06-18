#include "ProjectDatabase.h"
#include "DuplicateDiagnostics.h"
#include "../models/TakeoffItem.h"
#include "../models/Page.h"
#include "../models/Assembly.h"
#include "../models/TextAnnotation.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QTextStream>
#include <QUuid>
#include <QDateTime>
#include <QDebug>
#include <QBuffer>

#include <algorithm>

ProjectDatabase::ProjectDatabase()
    : m_isOpen(false)
{
    // Generate unique connection name for this instance
    m_connectionName = QString("ProjectDB_%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
}

ProjectDatabase::~ProjectDatabase()
{
    close();
}

bool ProjectDatabase::create(const QString& path)
{
    close();

    // Remove existing file if present
    if (QFile::exists(path)) {
        QFile::remove(path);
    }

    m_db = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
    m_db.setDatabaseName(path);

    if (!m_db.open()) {
        m_lastError = m_db.lastError().text();
        return false;
    }

    m_filePath = path;
    m_isOpen = true;

    createSchema();

    // Set default project settings
    setProjectSetting("created_at", QDateTime::currentDateTime().toString(Qt::ISODate));
    setMaterialPricePerLb(0.50);  // Default $/lb

    return true;
}

bool ProjectDatabase::open(const QString& path)
{
    close();

    if (!QFile::exists(path)) {
        m_lastError = "File does not exist: " + path;
        return false;
    }

    m_db = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
    m_db.setDatabaseName(path);

    if (!m_db.open()) {
        m_lastError = m_db.lastError().text();
        return false;
    }

    m_filePath = path;
    m_isOpen = true;

    // Ensure schema exists (for older files)
    createSchema();
    
    // Clear ALL text boxes to force re-extraction with new deduplication logic
    // This is a one-time migration for the duplicate fix
    QSqlQuery cleanupQuery(m_db);
    cleanupQuery.exec("DELETE FROM text_boxes");
    cleanupQuery.exec("DELETE FROM page_text_status");
    cleanupQuery.exec("DELETE FROM page_full_text");
    int deleted = cleanupQuery.numRowsAffected();
    qDebug() << "[DB] Cleared text extraction data - will re-extract on next use";

    return true;
}

void ProjectDatabase::close()
{
    if (m_isOpen) {
        m_db.close();
        m_isOpen = false;
        m_filePath.clear();
    }
    
    if (QSqlDatabase::contains(m_connectionName)) {
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

bool ProjectDatabase::isOpen() const
{
    return m_isOpen;
}

QString ProjectDatabase::filePath() const
{
    return m_filePath;
}

bool ProjectDatabase::checkpointWal()
{
    if (!m_isOpen) return false;
    QSqlQuery query(m_db);
    // TRUNCATE = fully fold the WAL into the main file and clear the journal.
    // Cheaper modes (PASSIVE) wouldn't give us a self-contained .db on disk.
    if (!query.exec("PRAGMA wal_checkpoint(TRUNCATE)")) {
        qWarning() << "[ProjectDatabase] WAL checkpoint failed:" << query.lastError().text();
        return false;
    }
    return true;
}

void ProjectDatabase::createSchema()
{
    QSqlQuery query(m_db);

    // Project settings table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS project (
            key TEXT PRIMARY KEY,
            value TEXT
        )
    )");

    // Pages table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS pages (
            id TEXT PRIMARY KEY,
            type TEXT,
            source_path TEXT,
            pdf_page_index INTEGER,
            pdf_total_pages INTEGER,
            display_name TEXT,
            calibration_ppi REAL,
            calib_pt1_x REAL,
            calib_pt1_y REAL,
            calib_pt2_x REAL,
            calib_pt2_y REAL
        )
    )");

    // Shapes table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS shapes (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            designation TEXT UNIQUE,
            shape_type TEXT,
            w_lb_per_ft REAL
        )
    )");

    // Takeoff items table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS takeoff_items (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            page_id TEXT REFERENCES pages(id),
            kind TEXT,
            points TEXT,
            length_in REAL,
            qty INTEGER DEFAULT 1,
            shape_id INTEGER REFERENCES shapes(id),
            designation TEXT,
            notes TEXT,
            is_deduction INTEGER NOT NULL DEFAULT 0
        )
    )");

    // Text annotations table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS text_annotations (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            page_id TEXT REFERENCES pages(id),
            x REAL,
            y REAL,
            text TEXT,
            font_family TEXT DEFAULT 'Arial',
            font_size INTEGER DEFAULT 14,
            color TEXT DEFAULT '#000000',
            bold INTEGER DEFAULT 0,
            italic INTEGER DEFAULT 0
        )
    )");

    // Create indexes for shapes and takeoff items
    query.exec("CREATE INDEX IF NOT EXISTS idx_shapes_type ON shapes(shape_type)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_shapes_designation ON shapes(designation)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_text_annotations_page ON text_annotations(page_id)");
    
    // Migration: Add intended_length columns if they don't exist
    query.exec("ALTER TABLE takeoff_items ADD COLUMN intended_length_in REAL DEFAULT -1");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN intended_length_source TEXT DEFAULT ''");
    query.exec("CREATE INDEX IF NOT EXISTS idx_items_page ON takeoff_items(page_id)");
    
    // Migration: Add OCR dimension length fields
    query.exec("ALTER TABLE takeoff_items ADD COLUMN measured_length_in REAL DEFAULT 0");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN ocr_length_in REAL DEFAULT -1");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN ocr_length_text TEXT DEFAULT ''");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN ocr_bbox_x REAL DEFAULT 0");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN ocr_bbox_y REAL DEFAULT 0");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN ocr_bbox_w REAL DEFAULT 0");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN ocr_bbox_h REAL DEFAULT 0");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN ocr_confidence REAL DEFAULT 0");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN length_source INTEGER DEFAULT 0");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN detection_backend TEXT DEFAULT ''");

    // Migration: area deduction / cutout flag (1 = subtracts from net SF).
    // Fails harmlessly on DBs that already have the column.
    query.exec("ALTER TABLE takeoff_items ADD COLUMN is_deduction INTEGER NOT NULL DEFAULT 0");

    // Migration: assemblies grouping
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS assemblies (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            page_id TEXT,
            name TEXT NOT NULL,
            mark TEXT NOT NULL UNIQUE,
            qty INTEGER NOT NULL DEFAULT 1,
            notes TEXT
        )
    )");
    query.exec("ALTER TABLE takeoff_items ADD COLUMN assembly_id INTEGER DEFAULT NULL");
    query.exec("CREATE INDEX IF NOT EXISTS idx_items_assembly ON takeoff_items(assembly_id)");

    // Migration: area-priced materials (mesh + plate). Mesh shapes use
    // rate_per_sqft directly; plate shapes use w_lb_per_ft as lb/sqft.
    query.exec("ALTER TABLE shapes ADD COLUMN rate_per_sqft REAL DEFAULT 0");

    // =======================================================================
    // NEW UNIFIED TEXT PIPELINE SCHEMA
    // =======================================================================

    // Page text status table - tracks extraction status per page
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS page_text_status (
            source_path TEXT NOT NULL,
            source_mtime INTEGER NOT NULL,
            page_index INTEGER NOT NULL,
            dpi INTEGER NOT NULL,
            text_status TEXT NOT NULL,
            text_method TEXT NOT NULL,
            char_count INTEGER DEFAULT 0,
            word_count INTEGER DEFAULT 0,
            garbage_ratio REAL DEFAULT 0.0,
            updated_at INTEGER,
            PRIMARY KEY(source_path, source_mtime, page_index, dpi)
        )
    )");

    // Text boxes table - unified storage for embedded text OR OCR boxes
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS text_boxes (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            source_path TEXT NOT NULL,
            source_mtime INTEGER NOT NULL,
            page_index INTEGER NOT NULL,
            dpi INTEGER NOT NULL,
            backend TEXT NOT NULL,
            text TEXT NOT NULL,
            x_px REAL NOT NULL,
            y_px REAL NOT NULL,
            w_px REAL NOT NULL,
            h_px REAL NOT NULL,
            confidence REAL
        )
    )");
    query.exec("CREATE INDEX IF NOT EXISTS idx_text_boxes_page ON text_boxes(source_path, source_mtime, page_index, dpi)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_text_boxes_text ON text_boxes(text)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_text_boxes_backend ON text_boxes(backend)");
    
    // Clean up any existing duplicates (migration for existing databases)
    // Keep only the first (oldest) entry for each unique combination
    // Use 100-pixel tolerance to group entries at essentially the same position
    query.exec(R"(
        DELETE FROM text_boxes 
        WHERE id NOT IN (
            SELECT MIN(id) 
            FROM text_boxes 
            GROUP BY source_path, source_mtime, page_index, dpi, text, 
                     ROUND(x_px / 100, 0), ROUND(y_px / 100, 0)
        )
    )");

    // Page full text table - stores full extracted text for FTS
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS page_full_text (
            source_path TEXT NOT NULL,
            source_mtime INTEGER NOT NULL,
            page_index INTEGER NOT NULL,
            dpi INTEGER NOT NULL,
            backend TEXT NOT NULL,
            full_text TEXT,
            PRIMARY KEY(source_path, source_mtime, page_index, dpi)
        )
    )");
    query.exec("CREATE INDEX IF NOT EXISTS idx_full_text_backend ON page_full_text(backend)");

    // Saved highlights / bookmarks table
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS saved_highlights (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            page_id TEXT NOT NULL,
            category TEXT DEFAULT 'General',
            name TEXT NOT NULL,
            notes TEXT,
            x REAL,
            y REAL,
            w REAL,
            h REAL,
            color TEXT DEFAULT 'yellow',
            is_todo INTEGER DEFAULT 0,
            created_at INTEGER,
            FOREIGN KEY(page_id) REFERENCES pages(id) ON DELETE CASCADE
        )
    )");
    query.exec("CREATE INDEX IF NOT EXISTS idx_saved_highlights_page ON saved_highlights(page_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_saved_highlights_category ON saved_highlights(category)");
    
    // Migration: add new columns if they don't exist (for existing databases)
    query.exec("ALTER TABLE saved_highlights ADD COLUMN category TEXT DEFAULT 'General'");
    query.exec("ALTER TABLE saved_highlights ADD COLUMN name TEXT");
    query.exec("ALTER TABLE saved_highlights ADD COLUMN notes TEXT");
    query.exec("ALTER TABLE saved_highlights ADD COLUMN is_todo INTEGER DEFAULT 0");

    // =======================================================================
    // EMBEDDED TEXT RUNS - PDFium extraction with punctuation preserved
    // =======================================================================

    // Embedded text status - tracks PDFium extraction status per page
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS embedded_text_status (
            source_path TEXT NOT NULL,
            source_mtime INTEGER NOT NULL,
            page_index INTEGER NOT NULL,
            dpi INTEGER NOT NULL,
            embedded_status TEXT NOT NULL,
            updated_at INTEGER,
            PRIMARY KEY(source_path, source_mtime, page_index, dpi)
        )
    )");

    // Embedded text runs - stores PDFium-extracted runs with punctuation preserved
    // Unlike text_boxes which may lose punctuation during tokenization,
    // this table preserves ALL characters including ', ", -, primes
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS embedded_text_runs (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            source_path TEXT NOT NULL,
            source_mtime INTEGER NOT NULL,
            page_index INTEGER NOT NULL,
            dpi INTEGER NOT NULL,
            text TEXT NOT NULL,
            raw_text TEXT,
            x REAL NOT NULL,
            y REAL NOT NULL,
            w REAL NOT NULL,
            h REAL NOT NULL,
            angle REAL DEFAULT 0
        )
    )");
    
    // Migration: Add angle column if it doesn't exist (for existing databases)
    // SQLite doesn't support IF NOT EXISTS for ALTER TABLE, so we check first
    QSqlQuery checkCol(m_db);
    checkCol.prepare("PRAGMA table_info(embedded_text_runs)");
    bool hasAngleColumn = false;
    if (checkCol.exec()) {
        while (checkCol.next()) {
            if (checkCol.value(1).toString() == "angle") {
                hasAngleColumn = true;
                break;
            }
        }
    }
    if (!hasAngleColumn) {
        query.exec("ALTER TABLE embedded_text_runs ADD COLUMN angle REAL DEFAULT 0");
    }
    query.exec("CREATE INDEX IF NOT EXISTS idx_embedded_runs_page ON embedded_text_runs(source_path, source_mtime, page_index, dpi)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_embedded_runs_text ON embedded_text_runs(text)");

    // =======================================================================
    // CACHED DIMENSIONS - Pre-extracted dimension positions for fast lookup
    // =======================================================================
    
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS cached_dimensions (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            source_path TEXT NOT NULL,
            page_index INTEGER NOT NULL,
            text TEXT NOT NULL,
            feet INTEGER NOT NULL,
            inches INTEGER NOT NULL,
            total_inches REAL NOT NULL,
            x REAL NOT NULL,
            y REAL NOT NULL,
            w REAL NOT NULL,
            h REAL NOT NULL
        )
    )");
    query.exec("CREATE INDEX IF NOT EXISTS idx_cached_dims ON cached_dimensions(source_path, page_index)");

    // =======================================================================
    // TRADE LENS - Cached scan findings for trade-relevant regions
    // =======================================================================
    
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS tradelens_findings (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            source_path TEXT NOT NULL,
            lens_id TEXT NOT NULL,
            page_index INTEGER NOT NULL,
            title TEXT,
            score REAL,
            confidence REAL,
            x REAL NOT NULL,
            y REAL NOT NULL,
            w REAL NOT NULL,
            h REAL NOT NULL,
            top_terms TEXT,
            hit_count INTEGER
        )
    )");
    query.exec("CREATE INDEX IF NOT EXISTS idx_tl_findings ON tradelens_findings(source_path, lens_id)");

    // =======================================================================
    // PAGE CACHE - Rendered images and detected lines for instant loading
    // =======================================================================

    // Rendered page images (PNG compressed for storage)
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS page_cache (
            page_id TEXT PRIMARY KEY,
            image_data BLOB,
            width INTEGER,
            height INTEGER,
            cached_at INTEGER
        )
    )");

    // Detected lines for snapping
    query.exec(R"(
        CREATE TABLE IF NOT EXISTS page_lines (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            page_id TEXT NOT NULL,
            x1 REAL NOT NULL,
            y1 REAL NOT NULL,
            x2 REAL NOT NULL,
            y2 REAL NOT NULL,
            is_horizontal INTEGER NOT NULL
        )
    )");
    query.exec("CREATE INDEX IF NOT EXISTS idx_page_lines ON page_lines(page_id)");

    // =======================================================================
    // OCR CORRECTIONS - Training/debugging data for OCR dimension detection
    // =======================================================================

    query.exec(R"(
        CREATE TABLE IF NOT EXISTS ocr_corrections (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            timestamp INTEGER NOT NULL,
            measurement_id INTEGER,
            page_source TEXT,
            
            -- Input context
            measured_length_in REAL,
            search_region_x REAL,
            search_region_y REAL,
            search_region_w REAL,
            search_region_h REAL,
            
            -- System decision
            system_inches REAL,
            system_text TEXT,
            system_confidence REAL,
            all_candidates_json TEXT,
            
            -- User correction
            correct_inches REAL,
            correct_text TEXT,
            error_type TEXT,
            user_notes TEXT
        )
    )");
}

void ProjectDatabase::migrateToNewTextSchema()
{
    if (!m_isOpen) return;

    QSqlQuery query(m_db);

    // Drop old tables if they exist
    query.exec("DROP TABLE IF EXISTS pdf_page_text");
    query.exec("DROP TABLE IF EXISTS pdf_text_items");
    query.exec("DROP TABLE IF EXISTS pdf_word_boxes");

    // Drop old indexes
    query.exec("DROP INDEX IF EXISTS idx_page_text_page");
    query.exec("DROP INDEX IF EXISTS idx_page_text_fingerprint");
    query.exec("DROP INDEX IF EXISTS idx_text_items_page");
    query.exec("DROP INDEX IF EXISTS idx_text_items_text");
    query.exec("DROP INDEX IF EXISTS idx_word_boxes_page");
    query.exec("DROP INDEX IF EXISTS idx_word_boxes_word");

    // Recreate new schema
    createSchema();
}

// =========================================================================
// Project Settings
// =========================================================================

QString ProjectDatabase::getProjectSetting(const QString& key, const QString& defaultValue) const
{
    if (!m_isOpen) return defaultValue;

    QSqlQuery query(m_db);
    query.prepare("SELECT value FROM project WHERE key = ?");
    query.addBindValue(key);
    
    if (query.exec() && query.next()) {
        return query.value(0).toString();
    }
    return defaultValue;
}

void ProjectDatabase::setProjectSetting(const QString& key, const QString& value)
{
    if (!m_isOpen) return;

    QSqlQuery query(m_db);
    query.prepare("INSERT OR REPLACE INTO project (key, value) VALUES (?, ?)");
    query.addBindValue(key);
    query.addBindValue(value);
    query.exec();
}

double ProjectDatabase::getMaterialPricePerLb() const
{
    QString val = getProjectSetting("material_price_per_lb", "0.50");
    return val.toDouble();
}

void ProjectDatabase::setMaterialPricePerLb(double pricePerLb)
{
    setProjectSetting("material_price_per_lb", QString::number(pricePerLb, 'f', 4));
}

QString ProjectDatabase::getProjectName() const
{
    return getProjectSetting("name", "Untitled Project");
}

void ProjectDatabase::setProjectName(const QString& name)
{
    setProjectSetting("name", name);
}

// =========================================================================
// Pages
// =========================================================================

bool ProjectDatabase::insertPage(const Page& page)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO pages (id, type, source_path, pdf_page_index, pdf_total_pages, 
                           display_name, calibration_ppi, calib_pt1_x, calib_pt1_y, 
                           calib_pt2_x, calib_pt2_y)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");
    
    query.addBindValue(page.id());
    query.addBindValue(page.type() == Page::Image ? "image" : "pdf");
    query.addBindValue(page.sourcePath());
    query.addBindValue(page.pdfPageIndex());
    query.addBindValue(page.pdfTotalPages());
    query.addBindValue(page.displayName());
    query.addBindValue(page.calibration().pixelsPerInch());
    query.addBindValue(page.calibration().calibrationPoint1().x());
    query.addBindValue(page.calibration().calibrationPoint1().y());
    query.addBindValue(page.calibration().calibrationPoint2().x());
    query.addBindValue(page.calibration().calibrationPoint2().y());

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool ProjectDatabase::updatePage(const Page& page)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        UPDATE pages SET type = ?, source_path = ?, pdf_page_index = ?, 
                         pdf_total_pages = ?, display_name = ?, calibration_ppi = ?,
                         calib_pt1_x = ?, calib_pt1_y = ?, calib_pt2_x = ?, calib_pt2_y = ?
        WHERE id = ?
    )");
    
    query.addBindValue(page.type() == Page::Image ? "image" : "pdf");
    query.addBindValue(page.sourcePath());
    query.addBindValue(page.pdfPageIndex());
    query.addBindValue(page.pdfTotalPages());
    query.addBindValue(page.displayName());
    query.addBindValue(page.calibration().pixelsPerInch());
    query.addBindValue(page.calibration().calibrationPoint1().x());
    query.addBindValue(page.calibration().calibrationPoint1().y());
    query.addBindValue(page.calibration().calibrationPoint2().x());
    query.addBindValue(page.calibration().calibrationPoint2().y());
    query.addBindValue(page.id());

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool ProjectDatabase::deletePage(const QString& pageId)
{
    if (!m_isOpen) return false;

    // First delete all takeoff items for this page
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM takeoff_items WHERE page_id = ?");
    query.addBindValue(pageId);
    query.exec();

    // Then delete the page
    query.prepare("DELETE FROM pages WHERE id = ?");
    query.addBindValue(pageId);
    
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

Page ProjectDatabase::getPage(const QString& pageId) const
{
    Page page;
    if (!m_isOpen) return page;

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM pages WHERE id = ?");
    query.addBindValue(pageId);
    
    if (query.exec() && query.next()) {
        page.setId(query.value("id").toString());
        page.setType(query.value("type").toString() == "image" ? Page::Image : Page::Pdf);
        page.setSourcePath(query.value("source_path").toString());
        page.setPdfPageIndex(query.value("pdf_page_index").toInt());
        page.setPdfTotalPages(query.value("pdf_total_pages").toInt());
        page.setDisplayName(query.value("display_name").toString());
        
        // Restore calibration
        Calibration cal;
        cal.setPixelsPerInch(query.value("calibration_ppi").toDouble());
        cal.setCalibrationPoints(
            QPointF(query.value("calib_pt1_x").toDouble(), query.value("calib_pt1_y").toDouble()),
            QPointF(query.value("calib_pt2_x").toDouble(), query.value("calib_pt2_y").toDouble())
        );
        page.setCalibration(cal);
    }
    return page;
}

QVector<Page> ProjectDatabase::getAllPages() const
{
    QVector<Page> pages;
    if (!m_isOpen) return pages;

    QSqlQuery query(m_db);
    query.exec("SELECT * FROM pages ORDER BY rowid");
    
    while (query.next()) {
        Page page;
        page.setId(query.value("id").toString());
        page.setType(query.value("type").toString() == "image" ? Page::Image : Page::Pdf);
        page.setSourcePath(query.value("source_path").toString());
        page.setPdfPageIndex(query.value("pdf_page_index").toInt());
        page.setPdfTotalPages(query.value("pdf_total_pages").toInt());
        page.setDisplayName(query.value("display_name").toString());
        
        // Restore calibration
        Calibration cal;
        cal.setPixelsPerInch(query.value("calibration_ppi").toDouble());
        cal.setCalibrationPoints(
            QPointF(query.value("calib_pt1_x").toDouble(), query.value("calib_pt1_y").toDouble()),
            QPointF(query.value("calib_pt2_x").toDouble(), query.value("calib_pt2_y").toDouble())
        );
        page.setCalibration(cal);
        
        pages.append(page);
    }
    return pages;
}

// =========================================================================
// Takeoff Items
// =========================================================================

QString ProjectDatabase::serializePoints(const QVector<QPointF>& points) const
{
    QJsonArray arr;
    for (const QPointF& pt : points) {
        QJsonObject obj;
        obj["x"] = pt.x();
        obj["y"] = pt.y();
        arr.append(obj);
    }
    return QJsonDocument(arr).toJson(QJsonDocument::Compact);
}

QVector<QPointF> ProjectDatabase::deserializePoints(const QString& json) const
{
    QVector<QPointF> points;
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (doc.isArray()) {
        QJsonArray arr = doc.array();
        for (const QJsonValue& val : arr) {
            QJsonObject obj = val.toObject();
            points.append(QPointF(obj["x"].toDouble(), obj["y"].toDouble()));
        }
    }
    return points;
}

int ProjectDatabase::insertTakeoffItem(const TakeoffItem& item)
{
    if (!m_isOpen) return -1;

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO takeoff_items (page_id, kind, points, length_in, qty, shape_id, designation, notes,
                                    intended_length_in, intended_length_source,
                                    measured_length_in, ocr_length_in, ocr_length_text,
                                    ocr_bbox_x, ocr_bbox_y, ocr_bbox_w, ocr_bbox_h,
                                    ocr_confidence, length_source, detection_backend,
                                    assembly_id, is_deduction)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");

    query.addBindValue(item.pageId());
    query.addBindValue(item.kind() == TakeoffItem::Line ? "Line"
        : item.kind() == TakeoffItem::Area ? "Area"
        : item.kind() == TakeoffItem::Count ? "Count"
        : "Polyline");
    query.addBindValue(serializePoints(item.points()));
    query.addBindValue(item.lengthInches());
    query.addBindValue(item.qty());
    query.addBindValue(item.shapeId() > 0 ? item.shapeId() : QVariant());
    query.addBindValue(item.designation());
    query.addBindValue(item.notes());
    query.addBindValue(item.intendedLengthIn());
    query.addBindValue(item.intendedLengthSource());
    // OCR/Embedded detection fields
    query.addBindValue(item.measuredLengthIn());
    query.addBindValue(item.ocrLengthIn());
    query.addBindValue(item.ocrLengthText());
    QRectF bbox = item.ocrLengthBboxPx();
    query.addBindValue(bbox.x());
    query.addBindValue(bbox.y());
    query.addBindValue(bbox.width());
    query.addBindValue(bbox.height());
    query.addBindValue(item.ocrConfidence());
    query.addBindValue(static_cast<int>(item.lengthSource()));
    query.addBindValue(item.detectionBackend());
    query.addBindValue(item.assemblyId() > 0 ? item.assemblyId() : QVariant());
    query.addBindValue(item.isDeduction() ? 1 : 0);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }

    return query.lastInsertId().toInt();
}

bool ProjectDatabase::updateTakeoffItem(const TakeoffItem& item)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        UPDATE takeoff_items SET page_id = ?, kind = ?, points = ?, length_in = ?,
                                  qty = ?, shape_id = ?, designation = ?, notes = ?,
                                  intended_length_in = ?, intended_length_source = ?,
                                  measured_length_in = ?, ocr_length_in = ?, ocr_length_text = ?,
                                  ocr_bbox_x = ?, ocr_bbox_y = ?, ocr_bbox_w = ?, ocr_bbox_h = ?,
                                  ocr_confidence = ?, length_source = ?, detection_backend = ?,
                                  assembly_id = ?, is_deduction = ?
        WHERE id = ?
    )");

    query.addBindValue(item.pageId());
    query.addBindValue(item.kind() == TakeoffItem::Line ? "Line"
        : item.kind() == TakeoffItem::Area ? "Area"
        : item.kind() == TakeoffItem::Count ? "Count"
        : "Polyline");
    query.addBindValue(serializePoints(item.points()));
    query.addBindValue(item.lengthInches());
    query.addBindValue(item.qty());
    query.addBindValue(item.shapeId() > 0 ? item.shapeId() : QVariant());
    query.addBindValue(item.designation());
    query.addBindValue(item.notes());
    query.addBindValue(item.intendedLengthIn());
    query.addBindValue(item.intendedLengthSource());
    // OCR/Embedded detection fields
    query.addBindValue(item.measuredLengthIn());
    query.addBindValue(item.ocrLengthIn());
    query.addBindValue(item.ocrLengthText());
    QRectF bbox = item.ocrLengthBboxPx();
    query.addBindValue(bbox.x());
    query.addBindValue(bbox.y());
    query.addBindValue(bbox.width());
    query.addBindValue(bbox.height());
    query.addBindValue(item.ocrConfidence());
    query.addBindValue(static_cast<int>(item.lengthSource()));
    query.addBindValue(item.detectionBackend());
    query.addBindValue(item.assemblyId() > 0 ? item.assemblyId() : QVariant());
    query.addBindValue(item.isDeduction() ? 1 : 0);
    query.addBindValue(item.id());

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool ProjectDatabase::deleteTakeoffItem(int itemId)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM takeoff_items WHERE id = ?");
    query.addBindValue(itemId);
    
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

TakeoffItem ProjectDatabase::getTakeoffItem(int itemId) const
{
    TakeoffItem item;
    if (!m_isOpen) return item;

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM takeoff_items WHERE id = ?");
    query.addBindValue(itemId);
    
    if (query.exec() && query.next()) {
        item.setId(query.value("id").toInt());
        item.setPageId(query.value("page_id").toString());
        {
            const QString kindStr = query.value("kind").toString();
            item.setKind(kindStr == "Line" ? TakeoffItem::Line
                : kindStr == "Area" ? TakeoffItem::Area
                : kindStr == "Count" ? TakeoffItem::Count
                : TakeoffItem::Polyline);
        }
        item.setPoints(deserializePoints(query.value("points").toString()));
        item.setLengthInches(query.value("length_in").toDouble());
        item.setQty(query.value("qty").toInt());
        item.setShapeId(query.value("shape_id").toInt());
        item.setDesignation(query.value("designation").toString());
        item.setNotes(query.value("notes").toString());
        item.setIntendedLengthIn(query.value("intended_length_in").toDouble());
        item.setIntendedLengthSource(query.value("intended_length_source").toString());
        // OCR/Embedded detection fields
        item.setMeasuredLengthIn(query.value("measured_length_in").toDouble());
        item.setOcrLengthIn(query.value("ocr_length_in").toDouble());
        item.setOcrLengthText(query.value("ocr_length_text").toString());
        item.setOcrLengthBboxPx(QRectF(
            query.value("ocr_bbox_x").toDouble(),
            query.value("ocr_bbox_y").toDouble(),
            query.value("ocr_bbox_w").toDouble(),
            query.value("ocr_bbox_h").toDouble()
        ));
        item.setOcrConfidence(query.value("ocr_confidence").toDouble());
        item.setLengthSource(static_cast<LengthSource>(query.value("length_source").toInt()));
        item.setDetectionBackend(query.value("detection_backend").toString());
        {
            const QVariant a = query.value("assembly_id");
            item.setAssemblyId(a.isNull() ? 0 : a.toInt());
            item.setIsDeduction(query.value("is_deduction").toInt() != 0);
        }
    }
    return item;
}

QVector<TakeoffItem> ProjectDatabase::getTakeoffItemsForPage(const QString& pageId) const
{
    QVector<TakeoffItem> items;
    if (!m_isOpen) return items;

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM takeoff_items WHERE page_id = ? ORDER BY id");
    query.addBindValue(pageId);
    
    if (query.exec()) {
        while (query.next()) {
            TakeoffItem item;
            item.setId(query.value("id").toInt());
            item.setPageId(query.value("page_id").toString());
            {
            const QString kindStr = query.value("kind").toString();
            item.setKind(kindStr == "Line" ? TakeoffItem::Line
                : kindStr == "Area" ? TakeoffItem::Area
                : kindStr == "Count" ? TakeoffItem::Count
                : TakeoffItem::Polyline);
        }
            item.setPoints(deserializePoints(query.value("points").toString()));
            item.setLengthInches(query.value("length_in").toDouble());
            item.setQty(query.value("qty").toInt());
            item.setShapeId(query.value("shape_id").toInt());
            item.setDesignation(query.value("designation").toString());
            item.setNotes(query.value("notes").toString());
            item.setIntendedLengthIn(query.value("intended_length_in").toDouble());
            item.setIntendedLengthSource(query.value("intended_length_source").toString());
            // OCR/Embedded detection fields
            item.setMeasuredLengthIn(query.value("measured_length_in").toDouble());
            item.setOcrLengthIn(query.value("ocr_length_in").toDouble());
            item.setOcrLengthText(query.value("ocr_length_text").toString());
            item.setOcrLengthBboxPx(QRectF(
                query.value("ocr_bbox_x").toDouble(),
                query.value("ocr_bbox_y").toDouble(),
                query.value("ocr_bbox_w").toDouble(),
                query.value("ocr_bbox_h").toDouble()
            ));
            item.setOcrConfidence(query.value("ocr_confidence").toDouble());
            item.setLengthSource(static_cast<LengthSource>(query.value("length_source").toInt()));
            item.setDetectionBackend(query.value("detection_backend").toString());
        {
            const QVariant a = query.value("assembly_id");
            item.setAssemblyId(a.isNull() ? 0 : a.toInt());
            item.setIsDeduction(query.value("is_deduction").toInt() != 0);
        }
            items.append(item);
        }
    }
    return items;
}

QVector<TakeoffItem> ProjectDatabase::getAllTakeoffItems() const
{
    QVector<TakeoffItem> items;
    if (!m_isOpen) return items;

    QSqlQuery query(m_db);
    query.exec("SELECT * FROM takeoff_items ORDER BY id");
    
    while (query.next()) {
        TakeoffItem item;
        item.setId(query.value("id").toInt());
        item.setPageId(query.value("page_id").toString());
        {
            const QString kindStr = query.value("kind").toString();
            item.setKind(kindStr == "Line" ? TakeoffItem::Line
                : kindStr == "Area" ? TakeoffItem::Area
                : kindStr == "Count" ? TakeoffItem::Count
                : TakeoffItem::Polyline);
        }
        item.setPoints(deserializePoints(query.value("points").toString()));
        item.setLengthInches(query.value("length_in").toDouble());
        item.setQty(query.value("qty").toInt());
        item.setShapeId(query.value("shape_id").toInt());
        item.setDesignation(query.value("designation").toString());
        item.setNotes(query.value("notes").toString());
        item.setIntendedLengthIn(query.value("intended_length_in").toDouble());
        item.setIntendedLengthSource(query.value("intended_length_source").toString());
        // OCR/Embedded detection fields
        item.setMeasuredLengthIn(query.value("measured_length_in").toDouble());
        item.setOcrLengthIn(query.value("ocr_length_in").toDouble());
        item.setOcrLengthText(query.value("ocr_length_text").toString());
        item.setOcrLengthBboxPx(QRectF(
            query.value("ocr_bbox_x").toDouble(),
            query.value("ocr_bbox_y").toDouble(),
            query.value("ocr_bbox_w").toDouble(),
            query.value("ocr_bbox_h").toDouble()
        ));
        item.setOcrConfidence(query.value("ocr_confidence").toDouble());
        item.setLengthSource(static_cast<LengthSource>(query.value("length_source").toInt()));
        item.setDetectionBackend(query.value("detection_backend").toString());
        {
            const QVariant a = query.value("assembly_id");
            item.setAssemblyId(a.isNull() ? 0 : a.toInt());
            item.setIsDeduction(query.value("is_deduction").toInt() != 0);
        }
        items.append(item);
    }
    return items;
}

// =========================================================================
// Assemblies
// =========================================================================

int ProjectDatabase::insertAssembly(const Assembly& a)
{
    if (!m_isOpen) return -1;
    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO assemblies (page_id, name, mark, qty, notes)
        VALUES (?, ?, ?, ?, ?)
    )");
    query.addBindValue(a.pageId().isEmpty() ? QVariant() : a.pageId());
    query.addBindValue(a.name());
    query.addBindValue(a.mark());
    query.addBindValue(a.qty());
    query.addBindValue(a.notes());
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

bool ProjectDatabase::updateAssembly(const Assembly& a)
{
    if (!m_isOpen) return false;
    QSqlQuery query(m_db);
    query.prepare(R"(
        UPDATE assemblies SET page_id = ?, name = ?, mark = ?, qty = ?, notes = ?
        WHERE id = ?
    )");
    query.addBindValue(a.pageId().isEmpty() ? QVariant() : a.pageId());
    query.addBindValue(a.name());
    query.addBindValue(a.mark());
    query.addBindValue(a.qty());
    query.addBindValue(a.notes());
    query.addBindValue(a.id());
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool ProjectDatabase::deleteAssembly(int assemblyId)
{
    if (!m_isOpen) return false;
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM assemblies WHERE id = ?");
    query.addBindValue(assemblyId);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

Assembly ProjectDatabase::getAssembly(int assemblyId) const
{
    Assembly a;
    if (!m_isOpen) return a;
    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM assemblies WHERE id = ?");
    query.addBindValue(assemblyId);
    if (query.exec() && query.next()) {
        a.setId(query.value("id").toInt());
        a.setPageId(query.value("page_id").toString());
        a.setName(query.value("name").toString());
        a.setMark(query.value("mark").toString());
        a.setQty(query.value("qty").toInt());
        a.setNotes(query.value("notes").toString());
    }
    return a;
}

QVector<Assembly> ProjectDatabase::getAllAssemblies() const
{
    QVector<Assembly> out;
    if (!m_isOpen) return out;
    QSqlQuery query(m_db);
    query.exec("SELECT * FROM assemblies ORDER BY id");
    while (query.next()) {
        Assembly a;
        a.setId(query.value("id").toInt());
        a.setPageId(query.value("page_id").toString());
        a.setName(query.value("name").toString());
        a.setMark(query.value("mark").toString());
        a.setQty(query.value("qty").toInt());
        a.setNotes(query.value("notes").toString());
        out.append(a);
    }
    return out;
}

bool ProjectDatabase::detachItemsFromAssembly(int assemblyId)
{
    if (!m_isOpen) return false;
    QSqlQuery query(m_db);
    query.prepare("UPDATE takeoff_items SET assembly_id = NULL WHERE assembly_id = ?");
    query.addBindValue(assemblyId);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

// =========================================================================
// Text Annotations
// =========================================================================

int ProjectDatabase::insertTextAnnotation(const TextAnnotation& annotation)
{
    if (!m_isOpen) return -1;

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO text_annotations (page_id, x, y, text, font_family, font_size, color, bold, italic)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");
    
    query.addBindValue(annotation.pageId());
    query.addBindValue(annotation.x());
    query.addBindValue(annotation.y());
    query.addBindValue(annotation.text());
    query.addBindValue(annotation.fontFamily());
    query.addBindValue(annotation.fontSize());
    query.addBindValue(annotation.color().name());
    query.addBindValue(annotation.bold() ? 1 : 0);
    query.addBindValue(annotation.italic() ? 1 : 0);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

bool ProjectDatabase::updateTextAnnotation(const TextAnnotation& annotation)
{
    if (!m_isOpen || annotation.id() < 0) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        UPDATE text_annotations 
        SET page_id = ?, x = ?, y = ?, text = ?, font_family = ?, font_size = ?, color = ?, bold = ?, italic = ?
        WHERE id = ?
    )");
    
    query.addBindValue(annotation.pageId());
    query.addBindValue(annotation.x());
    query.addBindValue(annotation.y());
    query.addBindValue(annotation.text());
    query.addBindValue(annotation.fontFamily());
    query.addBindValue(annotation.fontSize());
    query.addBindValue(annotation.color().name());
    query.addBindValue(annotation.bold() ? 1 : 0);
    query.addBindValue(annotation.italic() ? 1 : 0);
    query.addBindValue(annotation.id());

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool ProjectDatabase::deleteTextAnnotation(int annotationId)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM text_annotations WHERE id = ?");
    query.addBindValue(annotationId);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

TextAnnotation ProjectDatabase::getTextAnnotation(int annotationId) const
{
    TextAnnotation annotation;
    if (!m_isOpen) return annotation;

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM text_annotations WHERE id = ?");
    query.addBindValue(annotationId);

    if (query.exec() && query.next()) {
        annotation.setId(query.value("id").toInt());
        annotation.setPageId(query.value("page_id").toString());
        annotation.setPosition(QPointF(query.value("x").toDouble(), query.value("y").toDouble()));
        annotation.setText(query.value("text").toString());
        annotation.setFontFamily(query.value("font_family").toString());
        annotation.setFontSize(query.value("font_size").toInt());
        annotation.setColor(QColor(query.value("color").toString()));
        annotation.setBold(query.value("bold").toInt() != 0);
        annotation.setItalic(query.value("italic").toInt() != 0);
    }
    return annotation;
}

QVector<TextAnnotation> ProjectDatabase::getTextAnnotationsForPage(const QString& pageId) const
{
    QVector<TextAnnotation> annotations;
    if (!m_isOpen) return annotations;

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM text_annotations WHERE page_id = ? ORDER BY id");
    query.addBindValue(pageId);

    if (!query.exec()) return annotations;

    while (query.next()) {
        TextAnnotation annotation;
        annotation.setId(query.value("id").toInt());
        annotation.setPageId(query.value("page_id").toString());
        annotation.setPosition(QPointF(query.value("x").toDouble(), query.value("y").toDouble()));
        annotation.setText(query.value("text").toString());
        annotation.setFontFamily(query.value("font_family").toString());
        annotation.setFontSize(query.value("font_size").toInt());
        annotation.setColor(QColor(query.value("color").toString()));
        annotation.setBold(query.value("bold").toInt() != 0);
        annotation.setItalic(query.value("italic").toInt() != 0);
        annotations.append(annotation);
    }
    return annotations;
}

QVector<TextAnnotation> ProjectDatabase::getAllTextAnnotations() const
{
    QVector<TextAnnotation> annotations;
    if (!m_isOpen) return annotations;

    QSqlQuery query(m_db);
    query.exec("SELECT * FROM text_annotations ORDER BY id");

    while (query.next()) {
        TextAnnotation annotation;
        annotation.setId(query.value("id").toInt());
        annotation.setPageId(query.value("page_id").toString());
        annotation.setPosition(QPointF(query.value("x").toDouble(), query.value("y").toDouble()));
        annotation.setText(query.value("text").toString());
        annotation.setFontFamily(query.value("font_family").toString());
        annotation.setFontSize(query.value("font_size").toInt());
        annotation.setColor(QColor(query.value("color").toString()));
        annotation.setBold(query.value("bold").toInt() != 0);
        annotation.setItalic(query.value("italic").toInt() != 0);
        annotations.append(annotation);
    }
    return annotations;
}

// =========================================================================
// Shapes
// =========================================================================

int ProjectDatabase::insertShape(const QString& designation, const QString& shapeType, double wLbPerFt)
{
    if (!m_isOpen) return -1;

    QSqlQuery query(m_db);
    query.prepare("INSERT OR REPLACE INTO shapes (designation, shape_type, w_lb_per_ft, rate_per_sqft) "
                  "VALUES (?, ?, ?, 0)");
    query.addBindValue(designation);
    query.addBindValue(shapeType);
    query.addBindValue(wLbPerFt);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

int ProjectDatabase::insertAreaShape(const QString& designation,
                                     const QString& shapeType,
                                     double lbPerSqft,
                                     double ratePerSqft)
{
    if (!m_isOpen) return -1;
    QSqlQuery query(m_db);
    query.prepare("INSERT OR REPLACE INTO shapes (designation, shape_type, w_lb_per_ft, rate_per_sqft) "
                  "VALUES (?, ?, ?, ?)");
    query.addBindValue(designation);
    query.addBindValue(shapeType);
    query.addBindValue(lbPerSqft);
    query.addBindValue(ratePerSqft);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

bool ProjectDatabase::updateShape(int shapeId, const QString& designation, const QString& shapeType, double wLbPerFt)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare("UPDATE shapes SET designation = ?, shape_type = ?, w_lb_per_ft = ? WHERE id = ?");
    query.addBindValue(designation);
    query.addBindValue(shapeType);
    query.addBindValue(wLbPerFt);
    query.addBindValue(shapeId);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool ProjectDatabase::deleteShape(int shapeId)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM shapes WHERE id = ?");
    query.addBindValue(shapeId);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

ProjectDatabase::Shape ProjectDatabase::getShape(int shapeId) const
{
    Shape shape;
    if (!m_isOpen || shapeId <= 0) return shape;

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM shapes WHERE id = ?");
    query.addBindValue(shapeId);
    
    if (query.exec() && query.next()) {
        shape.id = query.value("id").toInt();
        shape.designation = query.value("designation").toString();
        shape.shapeType = query.value("shape_type").toString();
        shape.wLbPerFt = query.value("w_lb_per_ft").toDouble();
    }
    return shape;
}

ProjectDatabase::Shape ProjectDatabase::getShapeByDesignation(const QString& designation) const
{
    Shape shape;
    if (!m_isOpen || designation.isEmpty()) return shape;

    QSqlQuery query(m_db);
    query.prepare("SELECT * FROM shapes WHERE designation = ?");
    query.addBindValue(designation);
    
    if (query.exec() && query.next()) {
        shape.id = query.value("id").toInt();
        shape.designation = query.value("designation").toString();
        shape.shapeType = query.value("shape_type").toString();
        shape.wLbPerFt = query.value("w_lb_per_ft").toDouble();
    }
    return shape;
}

QVector<ProjectDatabase::Shape> ProjectDatabase::getAllShapes() const
{
    QVector<Shape> shapes;
    if (!m_isOpen) return shapes;

    QSqlQuery query(m_db);
    query.exec("SELECT * FROM shapes ORDER BY designation");
    
    while (query.next()) {
        Shape shape;
        shape.id = query.value("id").toInt();
        shape.designation = query.value("designation").toString();
        shape.shapeType = query.value("shape_type").toString();
        shape.wLbPerFt = query.value("w_lb_per_ft").toDouble();
        shape.ratePerSqft = query.value("rate_per_sqft").toDouble();
        shapes.append(shape);
    }
    return shapes;
}

namespace {

// --- Designation relevance ranking -----------------------------------------
// AISC designations are short structured tokens (L2X2X1/4, HSS2X2X1/4, W12X26,
// 2L2X2X1/4=double angle). We rank so the CLOSEST match comes first:
//   exact > prefix > group-token prefix > boundary substring > substring > fuzzy
// Tiers are spaced 1,000,000 apart; tie-breaks (match position, then shorter
// designation, then tighter fuzzy span) are all far smaller, so they never
// cross a tier. This makes "L2X2" rank single angle L2X2X1/4 (prefix) above the
// double angle 2L2X2X1/4 (substring at pos 1) automatically.

QString normDesig(const QString& s)
{
    QString r = s.toUpper();
    r.remove(' ');
    r.replace('*', 'X');   // some shops type 2*2*1/4
    return r;
}

bool desigBoundary(const QString& s, int i)
{
    if (i <= 0) return true;
    const QChar a = s[i - 1], b = s[i];
    if (a == 'X') return true;                    // after the X separator
    if (a.isDigit() != b.isDigit()) return true;  // digit<->letter transition
    return false;
}

int desigGroupTokenLen(const QString& s)
{
    int i = 0;
    if (i < s.size() && s[i] == '2') ++i;                 // leading 2 of a double angle
    while (i < s.size() && s[i].isLetter()) ++i;          // L, HSS, W, PIPE, ...
    return i;
}

// Subsequence test: returns (lastIdx - firstIdx) span, or -1 if not a subsequence.
int desigSubseqSpan(const QString& cand, const QString& q, int& firstIdx)
{
    int qi = 0; firstIdx = -1; int lastIdx = -1;
    for (int i = 0; i < cand.size() && qi < q.size(); ++i) {
        if (cand[i] == q[qi]) {
            if (firstIdx < 0) firstIdx = i;
            lastIdx = i; ++qi;
        }
    }
    return (qi == q.size()) ? (lastIdx - firstIdx) : -1;
}

// Higher = better. Returns -1 for "no match" (valid scores are always positive).
long long desigScore(const QString& candRaw, const QString& q /*already normalized*/)
{
    const QString cand = normDesig(candRaw);
    const long long TIER = 1000000LL;
    long long base, pos = 0, span = 0;

    if (cand == q)               { base = 6 * TIER; pos = 0; }
    else if (cand.startsWith(q)) { base = 5 * TIER; pos = 0; }
    else {
        const int sub = cand.indexOf(q);
        const int gtl = desigGroupTokenLen(cand);
        if (sub > 0 && sub == gtl)                       { base = 4 * TIER; pos = sub; }
        else if (sub >= 0 && desigBoundary(cand, sub))   { base = 3 * TIER; pos = sub; }
        else if (sub >= 0)                               { base = 2 * TIER; pos = sub; }
        else {
            int first; const int sp = desigSubseqSpan(cand, q, first);
            if (sp >= 0) { base = 1 * TIER; pos = first; span = sp; }
            else return -1;   // no match
        }
    }
    const long long lenDelta   = static_cast<long long>(cand.size()) - q.size();
    const long long posPenalty = qMin<long long>(pos, 50) * 1000;  // earlier match wins
    return base - posPenalty - lenDelta * 10 - span;               // then shorter, then tighter
}

} // namespace

QVector<ProjectDatabase::Shape> ProjectDatabase::searchShapes(const QString& searchText, const QString& typeFilter, int limit) const
{
    QVector<Shape> shapes;
    if (!m_isOpen) return shapes;

    const QString q = normDesig(searchText);

    auto readShape = [](QSqlQuery& query) {
        Shape s;
        s.id = query.value("id").toInt();
        s.designation = query.value("designation").toString();
        s.shapeType = query.value("shape_type").toString();
        s.wLbPerFt = query.value("w_lb_per_ft").toDouble();
        return s;
    };

    // Empty query: simple alphabetical list (optionally type-filtered).
    if (q.isEmpty()) {
        QString sql = "SELECT * FROM shapes WHERE 1=1";
        if (!typeFilter.isEmpty()) sql += " AND shape_type = ?";
        sql += " ORDER BY designation LIMIT ?";
        QSqlQuery query(m_db);
        query.prepare(sql);
        if (!typeFilter.isEmpty()) query.addBindValue(typeFilter);
        query.addBindValue(limit);
        if (query.exec()) {
            while (query.next()) shapes.append(readShape(query));
        }
        return shapes;
    }

    // Non-empty: fetch ALL candidates (type-filtered only), rank in C++, then
    // truncate. The AISC table is small (~2k rows) so scoring everything is
    // microseconds, and — unlike a LIKE '%term%' prefilter — it lets fuzzy /
    // subsequence matches through. CRITICAL: rank BEFORE applying the limit, or
    // the best match could be cut by the truncation.
    QString sql = "SELECT * FROM shapes WHERE 1=1";
    if (!typeFilter.isEmpty()) sql += " AND shape_type = ?";
    QSqlQuery query(m_db);
    query.prepare(sql);
    if (!typeFilter.isEmpty()) query.addBindValue(typeFilter);
    if (!query.exec()) return shapes;

    struct Scored { long long score; Shape shape; };
    QVector<Scored> scored;
    while (query.next()) {
        Shape s = readShape(query);
        const long long sc = desigScore(s.designation, q);
        if (sc < 0) continue;                 // not a match
        scored.append({ sc, s });
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const Scored& a, const Scored& b) { return a.score > b.score; });

    const int n = (limit > 0) ? qMin(limit, static_cast<int>(scored.size())) : scored.size();
    shapes.reserve(n);
    for (int i = 0; i < n; ++i) shapes.append(scored[i].shape);
    return shapes;
}

QStringList ProjectDatabase::getAllDesignations() const
{
    QStringList designations;
    if (!m_isOpen) return designations;

    QSqlQuery query(m_db);
    query.exec("SELECT designation FROM shapes ORDER BY designation");
    
    while (query.next()) {
        designations.append(query.value(0).toString());
    }
    return designations;
}

QStringList ProjectDatabase::getShapeTypes() const
{
    QStringList types;
    if (!m_isOpen) return types;

    QSqlQuery query(m_db);
    query.exec("SELECT DISTINCT shape_type FROM shapes ORDER BY shape_type");
    
    while (query.next()) {
        types.append(query.value(0).toString());
    }
    return types;
}

int ProjectDatabase::getShapeCount() const
{
    if (!m_isOpen) return 0;

    QSqlQuery query(m_db);
    query.exec("SELECT COUNT(*) FROM shapes");
    if (query.next()) {
        return query.value(0).toInt();
    }
    return 0;
}

bool ProjectDatabase::hasShapes() const
{
    return getShapeCount() > 0;
}

void ProjectDatabase::clearShapes()
{
    if (!m_isOpen) return;
    QSqlQuery query(m_db);
    query.exec("DELETE FROM shapes");
}

int ProjectDatabase::importShapesFromCsv(const QString& filePath)
{
    if (!m_isOpen) return -1;

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_lastError = "Could not open file: " + filePath;
        return -1;
    }

    QTextStream in(&file);
    QString headerLine = in.readLine();
    if (headerLine.isEmpty()) {
        m_lastError = "Empty CSV file";
        return -1;
    }

    // Parse header to find column indices
    QStringList headers = headerLine.split(',');
    int desigCol = -1, typeCol = -1, weightCol = -1;

    for (int i = 0; i < headers.size(); ++i) {
        QString h = headers[i].trimmed().toUpper();
        if (h.contains("AISC") && h.contains("LABEL")) desigCol = i;
        else if (h == "TYPE" || h == "SHAPE_TYPE") typeCol = i;
        else if (h == "W" || h == "W(LB/FT)" || h.contains("WEIGHT") || h.contains("LB/FT")) weightCol = i;
        // Fallback: first column is often the designation
        if (desigCol == -1 && i == 0) desigCol = i;
    }

    if (desigCol == -1) {
        m_lastError = "Could not find designation column";
        return -1;
    }

    // Start transaction for performance
    m_db.transaction();

    int imported = 0;
    while (!in.atEnd()) {
        QString line = in.readLine();
        if (line.trimmed().isEmpty()) continue;

        QStringList fields = line.split(',');
        if (fields.size() <= desigCol) continue;

        QString designation = fields[desigCol].trimmed();
        if (designation.isEmpty()) continue;

        QString shapeType;
        if (typeCol >= 0 && typeCol < fields.size()) {
            shapeType = fields[typeCol].trimmed();
        } else {
            // Derive type from designation prefix
            if (designation.startsWith("W")) shapeType = "W";
            else if (designation.startsWith("HSS")) shapeType = "HSS";
            else if (designation.startsWith("C")) shapeType = "C";
            else if (designation.startsWith("L")) shapeType = "L";
            else if (designation.startsWith("WT")) shapeType = "WT";
            else if (designation.startsWith("MC")) shapeType = "MC";
            else if (designation.startsWith("PIPE")) shapeType = "PIPE";
            else if (designation.startsWith("ST")) shapeType = "ST";
            else if (designation.startsWith("HP")) shapeType = "HP";
            else shapeType = "OTHER";
        }

        double weight = 0.0;
        if (weightCol >= 0 && weightCol < fields.size()) {
            weight = fields[weightCol].trimmed().toDouble();
        }

        if (insertShape(designation, shapeType, weight) > 0) {
            imported++;
        }
    }

    m_db.commit();
    file.close();

    return imported;
}

// =========================================================================
// Unified PDF Text Pipeline
// =========================================================================

// Helper to convert TextStatus enum to string
static QString textStatusToString(ProjectDatabase::TextStatus status) {
    switch (status) {
        case ProjectDatabase::TextStatus::TextOk: return "TEXT_OK";
        case ProjectDatabase::TextStatus::NeedsOcr: return "NEEDS_OCR";
        case ProjectDatabase::TextStatus::OcrOk: return "OCR_OK";
        case ProjectDatabase::TextStatus::Failed: return "FAILED";
        default: return "UNKNOWN";
    }
}

// Helper to convert string to TextStatus enum
static ProjectDatabase::TextStatus stringToTextStatus(const QString& s) {
    if (s == "TEXT_OK") return ProjectDatabase::TextStatus::TextOk;
    if (s == "NEEDS_OCR") return ProjectDatabase::TextStatus::NeedsOcr;
    if (s == "OCR_OK") return ProjectDatabase::TextStatus::OcrOk;
    if (s == "FAILED") return ProjectDatabase::TextStatus::Failed;
    return ProjectDatabase::TextStatus::Unknown;
}

// Helper to convert TextMethod enum to string
static QString textMethodToString(ProjectDatabase::TextMethod method) {
    switch (method) {
        case ProjectDatabase::TextMethod::Qt: return "QT";
        case ProjectDatabase::TextMethod::Pdfium: return "PDFIUM";
        case ProjectDatabase::TextMethod::Ocr: return "OCR";
        default: return "NONE";
    }
}

// Helper to convert string to TextMethod enum  
static ProjectDatabase::TextMethod stringToTextMethod(const QString& s) {
    if (s == "QT") return ProjectDatabase::TextMethod::Qt;
    if (s == "PDFIUM") return ProjectDatabase::TextMethod::Pdfium;
    if (s == "OCR") return ProjectDatabase::TextMethod::Ocr;
    return ProjectDatabase::TextMethod::None;
}

bool ProjectDatabase::storeTextStatus(const QString& sourcePath, qint64 sourceMtime, 
                                       int pageIndex, int dpi,
                                       TextStatus status, TextMethod method,
                                       int charCount, int wordCount, double garbageRatio)
{
    if (!m_isOpen) return false;

    qint64 updatedAt = QDateTime::currentSecsSinceEpoch();

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT OR REPLACE INTO page_text_status 
            (source_path, source_mtime, page_index, dpi, text_status, text_method,
             char_count, word_count, garbage_ratio, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);
    query.addBindValue(textStatusToString(status));
    query.addBindValue(textMethodToString(method));
    query.addBindValue(charCount);
    query.addBindValue(wordCount);
    query.addBindValue(garbageRatio);
    query.addBindValue(updatedAt);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

ProjectDatabase::PageTextStatus ProjectDatabase::getTextStatus(
    const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi) const
{
    PageTextStatus result;
    if (!m_isOpen) return result;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT text_status, text_method, char_count, word_count, garbage_ratio, updated_at
        FROM page_text_status 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (query.exec() && query.next()) {
        result.sourcePath = sourcePath;
        result.sourceMtime = sourceMtime;
        result.pageIndex = pageIndex;
        result.dpi = dpi;
        result.status = stringToTextStatus(query.value("text_status").toString());
        result.method = stringToTextMethod(query.value("text_method").toString());
        result.charCount = query.value("char_count").toInt();
        result.wordCount = query.value("word_count").toInt();
        result.garbageRatio = query.value("garbage_ratio").toDouble();
        result.updatedAt = query.value("updated_at").toLongLong();
    }

    return result;
}

bool ProjectDatabase::needsTextExtraction(const QString& sourcePath, qint64 sourceMtime, 
                                           int pageIndex, int dpi) const
{
    if (!m_isOpen) return true;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT text_status FROM page_text_status 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (query.exec() && query.next()) {
        QString status = query.value(0).toString();
        // No extraction needed if already TEXT_OK or OCR_OK
        return !(status == "TEXT_OK" || status == "OCR_OK");
    }
    return true;  // No record = needs extraction
}

bool ProjectDatabase::storeTextBoxes(const QString& sourcePath, qint64 sourceMtime, 
                                      int pageIndex, int dpi,
                                      const QString& backend, const QVector<TextBox>& boxes)
{
    if (!m_isOpen || boxes.isEmpty()) return true;

    m_db.transaction();

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT OR IGNORE INTO text_boxes 
            (source_path, source_mtime, page_index, dpi, backend, text, x_px, y_px, w_px, h_px, confidence)
        VALUES (:path, :mtime, :page, :dpi, :backend, :text, :x, :y, :w, :h, :conf)
    )");

    for (const TextBox& box : boxes) {
        query.bindValue(":path", sourcePath);
        query.bindValue(":mtime", sourceMtime);
        query.bindValue(":page", pageIndex);
        query.bindValue(":dpi", dpi);
        query.bindValue(":backend", backend);
        query.bindValue(":text", box.text);
        query.bindValue(":x", box.x_px);
        query.bindValue(":y", box.y_px);
        query.bindValue(":w", box.w_px);
        query.bindValue(":h", box.h_px);
        query.bindValue(":conf", box.confidence < 0 ? QVariant() : box.confidence);

        if (!query.exec()) {
            m_lastError = query.lastError().text();
            m_db.rollback();
            return false;
        }
    }

    m_db.commit();
    return true;
}

QVector<ProjectDatabase::TextBox> ProjectDatabase::getTextBoxes(
    const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi) const
{
    QVector<TextBox> boxes;
    if (!m_isOpen) return boxes;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, text, x_px, y_px, w_px, h_px, confidence, backend
        FROM text_boxes
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
        ORDER BY y_px, x_px
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return boxes;
    }

    while (query.next()) {
        TextBox box;
        box.id = query.value("id").toInt();
        box.text = query.value("text").toString();
        box.x_px = query.value("x_px").toDouble();
        box.y_px = query.value("y_px").toDouble();
        box.w_px = query.value("w_px").toDouble();
        box.h_px = query.value("h_px").toDouble();
        box.confidence = query.value("confidence").isNull() ? -1 : query.value("confidence").toDouble();
        box.backend = query.value("backend").toString();
        boxes.append(box);
    }

    return boxes;
}

QVector<ProjectDatabase::TextBox> ProjectDatabase::getTextBoxesInRegion(
    const QString& sourcePath, int pageIndex, int dpi,
    double x, double y, double w, double h) const
{
    QVector<TextBox> boxes;
    if (!m_isOpen) return boxes;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, text, x_px, y_px, w_px, h_px, confidence, backend
        FROM text_boxes
        WHERE source_path = ? AND page_index = ? AND dpi = ?
          AND NOT (x_px + w_px < ? OR x_px > ? OR y_px + h_px < ? OR y_px > ?)
        ORDER BY y_px, x_px
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);
    query.addBindValue(x);
    query.addBindValue(x + w);
    query.addBindValue(y);
    query.addBindValue(y + h);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return boxes;
    }

    while (query.next()) {
        TextBox box;
        box.id = query.value("id").toInt();
        box.text = query.value("text").toString();
        box.x_px = query.value("x_px").toDouble();
        box.y_px = query.value("y_px").toDouble();
        box.w_px = query.value("w_px").toDouble();
        box.h_px = query.value("h_px").toDouble();
        box.confidence = query.value("confidence").isNull() ? -1 : query.value("confidence").toDouble();
        box.backend = query.value("backend").toString();
        boxes.append(box);
    }

    return boxes;
}

QVector<ProjectDatabase::TextSearchResult> ProjectDatabase::searchTextBoxes(
    const QString& searchQuery, int limit) const
{
    QVector<TextSearchResult> results;
    if (!m_isOpen || searchQuery.trimmed().isEmpty()) return results;

    QString pattern = "%" + searchQuery + "%";
    
    DIAG_LOG("SEARCH", QString("Searching for '%1' (limit %2)").arg(searchQuery).arg(limit));
    
    // Search text_boxes table, prioritize EMBEDDED backend
    // Filter by DPI=150 to match rendered image coordinates
    // Use GROUP BY to deduplicate entries (same text at same position)
    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT tb.source_path, tb.page_index, tb.text, 
               tb.x_px, tb.y_px, tb.w_px, tb.h_px,
               tb.backend, p.id as page_id
        FROM text_boxes tb
        LEFT JOIN pages p ON p.source_path = tb.source_path AND p.pdf_page_index = tb.page_index
        WHERE tb.text LIKE ? AND tb.dpi = 150
        GROUP BY tb.source_path, tb.page_index, LOWER(tb.text), 
                 ROUND(tb.x_px / 100, 0), ROUND(tb.y_px / 100, 0)
        ORDER BY 
            CASE tb.backend WHEN 'EMBEDDED' THEN 0 ELSE 1 END,
            tb.page_index, tb.y_px, tb.x_px
        LIMIT ?
    )");
    query.addBindValue(pattern);
    query.addBindValue(limit);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        DIAG_LOG("SEARCH", QString("Query FAILED: %1").arg(m_lastError));
        return results;
    }

    // Collect results and track for duplicate detection
    QVector<QPair<QString, QRectF>> diagResults;
    
    while (query.next()) {
        TextSearchResult result;
        result.pageId = query.value("page_id").toString();
        result.pageIndex = query.value("page_index").toInt();
        result.snippet = query.value("text").toString();
        result.needsOcr = (query.value("backend").toString() == "OCR");
        result.x = query.value("x_px").toDouble();
        result.y = query.value("y_px").toDouble();
        result.w = query.value("w_px").toDouble();
        result.h = query.value("h_px").toDouble();
        
        // Fallback pageId lookup if JOIN didn't find it
        if (result.pageId.isEmpty()) {
            QString sourcePath = query.value("source_path").toString();
            QSqlQuery pageQuery(m_db);
            pageQuery.prepare("SELECT id FROM pages WHERE source_path = ? AND pdf_page_index = ?");
            pageQuery.addBindValue(sourcePath);
            pageQuery.addBindValue(result.pageIndex);
            if (pageQuery.exec() && pageQuery.next()) {
                result.pageId = pageQuery.value(0).toString();
            }
        }
        
        results.append(result);
        
        // Track for diagnostics
        diagResults.append(qMakePair(result.pageId, 
                                     QRectF(result.x, result.y, result.w, result.h)));
    }

    // Log search results with duplicate detection
    DuplicateDiagnostics::instance().logSearch(searchQuery, results.size(), diagResults);

    return results;
}

bool ProjectDatabase::deleteTextBoxes(const QString& sourcePath, qint64 sourceMtime, 
                                       int pageIndex, int dpi)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        DELETE FROM text_boxes 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

// =============================================================================
// Embedded Text Runs (PDFium extraction with punctuation preserved)
// =============================================================================

// Helper to convert EmbeddedStatus enum to string
static QString embeddedStatusToString(ProjectDatabase::EmbeddedStatus status) {
    switch (status) {
        case ProjectDatabase::EmbeddedStatus::Ok: return "OK";
        case ProjectDatabase::EmbeddedStatus::Empty: return "EMPTY";
        case ProjectDatabase::EmbeddedStatus::Failed: return "FAILED";
        default: return "UNKNOWN";
    }
}

// Helper to convert string to EmbeddedStatus enum
static ProjectDatabase::EmbeddedStatus stringToEmbeddedStatus(const QString& s) {
    if (s == "OK") return ProjectDatabase::EmbeddedStatus::Ok;
    if (s == "EMPTY") return ProjectDatabase::EmbeddedStatus::Empty;
    if (s == "FAILED") return ProjectDatabase::EmbeddedStatus::Failed;
    return ProjectDatabase::EmbeddedStatus::Unknown;
}

bool ProjectDatabase::storeEmbeddedStatus(const QString& sourcePath, qint64 sourceMtime, 
                                           int pageIndex, int dpi, EmbeddedStatus status)
{
    if (!m_isOpen) return false;

    qint64 updatedAt = QDateTime::currentSecsSinceEpoch();

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT OR REPLACE INTO embedded_text_status 
            (source_path, source_mtime, page_index, dpi, embedded_status, updated_at)
        VALUES (?, ?, ?, ?, ?, ?)
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);
    query.addBindValue(embeddedStatusToString(status));
    query.addBindValue(updatedAt);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

ProjectDatabase::EmbeddedStatus ProjectDatabase::getEmbeddedStatus(
    const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi) const
{
    if (!m_isOpen) return EmbeddedStatus::Unknown;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT embedded_status FROM embedded_text_status 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (query.exec() && query.next()) {
        return stringToEmbeddedStatus(query.value(0).toString());
    }
    return EmbeddedStatus::Unknown;
}

bool ProjectDatabase::needsEmbeddedExtraction(const QString& sourcePath, qint64 sourceMtime, 
                                               int pageIndex, int dpi) const
{
    if (!m_isOpen) return true;

    EmbeddedStatus status = getEmbeddedStatus(sourcePath, sourceMtime, pageIndex, dpi);
    // Need extraction if status is Unknown (never extracted)
    return status == EmbeddedStatus::Unknown;
}

bool ProjectDatabase::storeEmbeddedRuns(const QString& sourcePath, qint64 sourceMtime, 
                                         int pageIndex, int dpi,
                                         const QVector<EmbeddedTextRun>& runs)
{
    if (!m_isOpen) return false;

    m_db.transaction();

    // Delete existing runs for this page first
    QSqlQuery deleteQuery(m_db);
    deleteQuery.prepare(R"(
        DELETE FROM embedded_text_runs 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    deleteQuery.addBindValue(sourcePath);
    deleteQuery.addBindValue(sourceMtime);
    deleteQuery.addBindValue(pageIndex);
    deleteQuery.addBindValue(dpi);
    
    if (!deleteQuery.exec()) {
        m_lastError = deleteQuery.lastError().text();
        m_db.rollback();
        return false;
    }

    // Insert new runs
    QSqlQuery insertQuery(m_db);
    insertQuery.prepare(R"(
        INSERT INTO embedded_text_runs 
            (source_path, source_mtime, page_index, dpi, text, raw_text, x, y, w, h, angle)
        VALUES (:path, :mtime, :page, :dpi, :text, :raw, :x, :y, :w, :h, :angle)
    )");

    for (const EmbeddedTextRun& run : runs) {
        insertQuery.bindValue(":path", sourcePath);
        insertQuery.bindValue(":mtime", sourceMtime);
        insertQuery.bindValue(":page", pageIndex);
        insertQuery.bindValue(":dpi", dpi);
        insertQuery.bindValue(":text", run.text);
        insertQuery.bindValue(":raw", run.rawText);
        insertQuery.bindValue(":x", run.x_px);
        insertQuery.bindValue(":y", run.y_px);
        insertQuery.bindValue(":w", run.w_px);
        insertQuery.bindValue(":h", run.h_px);
        insertQuery.bindValue(":angle", run.angle);

        if (!insertQuery.exec()) {
            m_lastError = insertQuery.lastError().text();
            m_db.rollback();
            return false;
        }
    }

    m_db.commit();
    qDebug() << "[DB] Stored" << runs.size() << "embedded text runs for page" << pageIndex;
    return true;
}

QVector<ProjectDatabase::EmbeddedTextRun> ProjectDatabase::getEmbeddedRuns(
    const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi) const
{
    QVector<EmbeddedTextRun> runs;
    if (!m_isOpen) return runs;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, text, raw_text, x, y, w, h, angle
        FROM embedded_text_runs
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
        ORDER BY y, x
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return runs;
    }

    while (query.next()) {
        EmbeddedTextRun run;
        run.id = query.value("id").toInt();
        run.text = query.value("text").toString();
        run.rawText = query.value("raw_text").toString();
        run.x_px = query.value("x").toDouble();
        run.y_px = query.value("y").toDouble();
        run.w_px = query.value("w").toDouble();
        run.h_px = query.value("h").toDouble();
        run.angle = query.value("angle").toFloat();
        runs.append(run);
    }

    return runs;
}

QVector<ProjectDatabase::EmbeddedTextRun> ProjectDatabase::getEmbeddedRunsInRegion(
    const QString& sourcePath, int pageIndex, int dpi,
    double x, double y, double w, double h) const
{
    QVector<EmbeddedTextRun> runs;
    if (!m_isOpen) return runs;

    // Query runs that intersect the region (don't require exact mtime match for region queries)
    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, text, raw_text, x, y, w, h, angle
        FROM embedded_text_runs
        WHERE source_path = ? AND page_index = ? AND dpi = ?
          AND NOT (x + w < ? OR x > ? OR y + h < ? OR y > ?)
        ORDER BY y, x
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);
    // Bounding box intersection check: NOT (right < left OR left > right OR bottom < top OR top > bottom)
    query.addBindValue(x);           // region left
    query.addBindValue(x + w);       // region right
    query.addBindValue(y);           // region top
    query.addBindValue(y + h);       // region bottom

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return runs;
    }

    while (query.next()) {
        EmbeddedTextRun run;
        run.id = query.value("id").toInt();
        run.text = query.value("text").toString();
        run.rawText = query.value("raw_text").toString();
        run.x_px = query.value("x").toDouble();
        run.y_px = query.value("y").toDouble();
        run.w_px = query.value("w").toDouble();
        run.h_px = query.value("h").toDouble();
        run.angle = query.value("angle").toFloat();
        runs.append(run);
    }

    return runs;
}

bool ProjectDatabase::deleteEmbeddedRuns(const QString& sourcePath, qint64 sourceMtime, 
                                          int pageIndex, int dpi)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        DELETE FROM embedded_text_runs 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }

    // Also delete status
    QSqlQuery statusQuery(m_db);
    statusQuery.prepare(R"(
        DELETE FROM embedded_text_status 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    statusQuery.addBindValue(sourcePath);
    statusQuery.addBindValue(sourceMtime);
    statusQuery.addBindValue(pageIndex);
    statusQuery.addBindValue(dpi);
    statusQuery.exec();

    return true;
}

// =============================================================================
// Cached Dimensions Methods
// =============================================================================

bool ProjectDatabase::storeCachedDimensions(const QString& sourcePath, int pageIndex,
                                            const QVector<CachedDimension>& dims)
{
    if (!m_isOpen) return false;

    // Clear existing cache for this page first
    clearCachedDimensions(sourcePath, pageIndex);

    if (dims.isEmpty()) return true;

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO cached_dimensions 
            (source_path, page_index, text, feet, inches, total_inches, x, y, w, h)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");

    for (const CachedDimension& dim : dims) {
        query.addBindValue(sourcePath);
        query.addBindValue(pageIndex);
        query.addBindValue(dim.text);
        query.addBindValue(dim.feet);
        query.addBindValue(dim.inches);
        query.addBindValue(dim.totalInches);
        query.addBindValue(dim.x_px);
        query.addBindValue(dim.y_px);
        query.addBindValue(dim.w_px);
        query.addBindValue(dim.h_px);

        if (!query.exec()) {
            m_lastError = query.lastError().text();
            qWarning() << "Failed to store cached dimension:" << m_lastError;
        }
    }

    return true;
}

QVector<ProjectDatabase::CachedDimension> ProjectDatabase::getCachedDimensions(
    const QString& sourcePath, int pageIndex) const
{
    QVector<CachedDimension> dims;
    if (!m_isOpen) return dims;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, text, feet, inches, total_inches, x, y, w, h
        FROM cached_dimensions
        WHERE source_path = ? AND page_index = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(pageIndex);

    if (query.exec()) {
        while (query.next()) {
            CachedDimension dim;
            dim.id = query.value(0).toInt();
            dim.text = query.value(1).toString();
            dim.feet = query.value(2).toInt();
            dim.inches = query.value(3).toInt();
            dim.totalInches = query.value(4).toDouble();
            dim.x_px = query.value(5).toDouble();
            dim.y_px = query.value(6).toDouble();
            dim.w_px = query.value(7).toDouble();
            dim.h_px = query.value(8).toDouble();
            dims.append(dim);
        }
    }

    return dims;
}

bool ProjectDatabase::hasCachedDimensions(const QString& sourcePath, int pageIndex) const
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT COUNT(*) FROM cached_dimensions
        WHERE source_path = ? AND page_index = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(pageIndex);

    if (query.exec() && query.next()) {
        return query.value(0).toInt() > 0;
    }
    return false;
}

bool ProjectDatabase::clearCachedDimensions(const QString& sourcePath, int pageIndex)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        DELETE FROM cached_dimensions 
        WHERE source_path = ? AND page_index = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(pageIndex);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

// =============================================================================
// Trade Lens Findings Methods
// =============================================================================

bool ProjectDatabase::storeTradeLensFindings(const QString& sourcePath, const QString& lensId,
                                              const QVector<TradeLensFindingRow>& findings)
{
    if (!m_isOpen) return false;

    // Clear existing findings for this source/lens first
    clearTradeLensFindings(sourcePath, lensId);

    if (findings.isEmpty()) return true;

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO tradelens_findings 
            (source_path, lens_id, page_index, title, score, confidence, x, y, w, h, top_terms, hit_count)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");

    for (const TradeLensFindingRow& f : findings) {
        query.addBindValue(sourcePath);
        query.addBindValue(lensId);
        query.addBindValue(f.pageIndex);
        query.addBindValue(f.title);
        query.addBindValue(f.score);
        query.addBindValue(f.confidence);
        query.addBindValue(f.x_px);
        query.addBindValue(f.y_px);
        query.addBindValue(f.w_px);
        query.addBindValue(f.h_px);
        query.addBindValue(f.topTermsJson);
        query.addBindValue(f.hitCount);

        if (!query.exec()) {
            m_lastError = query.lastError().text();
            qWarning() << "Failed to store Trade Lens finding:" << m_lastError;
        }
    }

    return true;
}

QVector<ProjectDatabase::TradeLensFindingRow> ProjectDatabase::getTradeLensFindings(
    const QString& sourcePath, const QString& lensId) const
{
    QVector<TradeLensFindingRow> findings;
    if (!m_isOpen) return findings;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, page_index, title, score, confidence, x, y, w, h, top_terms, hit_count
        FROM tradelens_findings
        WHERE source_path = ? AND lens_id = ?
        ORDER BY score DESC
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(lensId);

    if (query.exec()) {
        while (query.next()) {
            TradeLensFindingRow f;
            f.id = query.value(0).toInt();
            f.lensId = lensId;
            f.pageIndex = query.value(1).toInt();
            f.title = query.value(2).toString();
            f.score = query.value(3).toDouble();
            f.confidence = query.value(4).toDouble();
            f.x_px = query.value(5).toDouble();
            f.y_px = query.value(6).toDouble();
            f.w_px = query.value(7).toDouble();
            f.h_px = query.value(8).toDouble();
            f.topTermsJson = query.value(9).toString();
            f.hitCount = query.value(10).toInt();
            findings.append(f);
        }
    }

    return findings;
}

bool ProjectDatabase::hasTradeLensFindings(const QString& sourcePath, const QString& lensId) const
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT COUNT(*) FROM tradelens_findings
        WHERE source_path = ? AND lens_id = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(lensId);

    if (query.exec() && query.next()) {
        return query.value(0).toInt() > 0;
    }
    return false;
}

bool ProjectDatabase::clearTradeLensFindings(const QString& sourcePath, const QString& lensId)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    
    if (lensId.isEmpty()) {
        // Clear all findings for this source
        query.prepare("DELETE FROM tradelens_findings WHERE source_path = ?");
        query.addBindValue(sourcePath);
    } else {
        // Clear findings for specific source/lens
        query.prepare("DELETE FROM tradelens_findings WHERE source_path = ? AND lens_id = ?");
        query.addBindValue(sourcePath);
        query.addBindValue(lensId);
    }

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool ProjectDatabase::storeFullText(const QString& sourcePath, qint64 sourceMtime, 
                                     int pageIndex, int dpi,
                                     const QString& backend, const QString& fullText)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT OR REPLACE INTO page_full_text 
            (source_path, source_mtime, page_index, dpi, backend, full_text)
        VALUES (?, ?, ?, ?, ?, ?)
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);
    query.addBindValue(backend);
    query.addBindValue(fullText);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

QString ProjectDatabase::getFullText(const QString& sourcePath, qint64 sourceMtime, 
                                      int pageIndex, int dpi) const
{
    if (!m_isOpen) return QString();

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT full_text FROM page_full_text 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (query.exec() && query.next()) {
        return query.value(0).toString();
    }
    return QString();
}

QVector<ProjectDatabase::TextSearchResult> ProjectDatabase::searchFullText(
    const QString& searchQuery, int limit) const
{
    QVector<TextSearchResult> results;
    if (!m_isOpen || searchQuery.trimmed().isEmpty()) return results;

    QString pattern = "%" + searchQuery + "%";
    
    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT pft.source_path, pft.page_index, pft.full_text, pft.backend, p.id as page_id
        FROM page_full_text pft
        LEFT JOIN pages p ON p.source_path = pft.source_path AND p.pdf_page_index = pft.page_index
        WHERE pft.full_text LIKE ?
        ORDER BY pft.page_index
        LIMIT ?
    )");
    query.addBindValue(pattern);
    query.addBindValue(limit);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return results;
    }

    while (query.next()) {
        TextSearchResult result;
        result.pageId = query.value("page_id").toString();
        result.pageIndex = query.value("page_index").toInt();
        result.needsOcr = (query.value("backend").toString() == "OCR");
        
        // Generate snippet around the match
        QString fullText = query.value("full_text").toString();
        int matchPos = fullText.toLower().indexOf(searchQuery.toLower());
        
        if (matchPos >= 0) {
            int snippetStart = qMax(0, matchPos - 40);
            int snippetEnd = qMin(fullText.length(), matchPos + searchQuery.length() + 40);
            result.snippet = fullText.mid(snippetStart, snippetEnd - snippetStart).simplified();
            if (snippetStart > 0) result.snippet = "..." + result.snippet;
            if (snippetEnd < fullText.length()) result.snippet += "...";
        } else {
            result.snippet = fullText.left(80).simplified();
            if (fullText.length() > 80) result.snippet += "...";
        }
        
        results.append(result);
    }

    return results;
}

bool ProjectDatabase::deleteFullText(const QString& sourcePath, qint64 sourceMtime, 
                                      int pageIndex, int dpi)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        DELETE FROM page_full_text 
        WHERE source_path = ? AND source_mtime = ? AND page_index = ? AND dpi = ?
    )");
    query.addBindValue(sourcePath);
    query.addBindValue(sourceMtime);
    query.addBindValue(pageIndex);
    query.addBindValue(dpi);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

// =============================================================================
// Saved Highlights / Bookmarks
// =============================================================================

int ProjectDatabase::saveHighlight(const SavedHighlight& highlight)
{
    if (!m_isOpen) return -1;

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO saved_highlights (page_id, category, name, notes, x, y, w, h, color, is_todo, created_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");
    query.addBindValue(highlight.pageId);
    query.addBindValue(highlight.category);
    query.addBindValue(highlight.name);
    query.addBindValue(highlight.notes);
    query.addBindValue(highlight.x);
    query.addBindValue(highlight.y);
    query.addBindValue(highlight.w);
    query.addBindValue(highlight.h);
    query.addBindValue(highlight.color);
    query.addBindValue(highlight.isTodo ? 1 : 0);
    query.addBindValue(QDateTime::currentSecsSinceEpoch());

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

bool ProjectDatabase::updateHighlight(const SavedHighlight& highlight)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare(R"(
        UPDATE saved_highlights 
        SET category = ?, name = ?, notes = ?, color = ?, is_todo = ?
        WHERE id = ?
    )");
    query.addBindValue(highlight.category);
    query.addBindValue(highlight.name);
    query.addBindValue(highlight.notes);
    query.addBindValue(highlight.color);
    query.addBindValue(highlight.isTodo ? 1 : 0);
    query.addBindValue(highlight.id);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return query.numRowsAffected() > 0;
}

static ProjectDatabase::SavedHighlight readHighlightFromQuery(QSqlQuery& query)
{
    ProjectDatabase::SavedHighlight h;
    h.id = query.value(0).toInt();
    h.pageId = query.value(1).toString();
    h.category = query.value(2).toString();
    h.name = query.value(3).toString();
    h.notes = query.value(4).toString();
    h.x = query.value(5).toDouble();
    h.y = query.value(6).toDouble();
    h.w = query.value(7).toDouble();
    h.h = query.value(8).toDouble();
    h.color = query.value(9).toString();
    h.isTodo = query.value(10).toInt() != 0;
    h.createdAt = query.value(11).toLongLong();
    return h;
}

QVector<ProjectDatabase::SavedHighlight> ProjectDatabase::getSavedHighlights(const QString& pageId) const
{
    QVector<SavedHighlight> highlights;
    if (!m_isOpen) return highlights;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, page_id, category, name, notes, x, y, w, h, color, is_todo, created_at
        FROM saved_highlights
        WHERE page_id = ?
        ORDER BY category, created_at DESC
    )");
    query.addBindValue(pageId);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return highlights;
    }

    while (query.next()) {
        highlights.append(readHighlightFromQuery(query));
    }
    return highlights;
}

QVector<ProjectDatabase::SavedHighlight> ProjectDatabase::getAllSavedHighlights() const
{
    QVector<SavedHighlight> highlights;
    if (!m_isOpen) return highlights;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, page_id, category, name, notes, x, y, w, h, color, is_todo, created_at
        FROM saved_highlights
        ORDER BY category, created_at DESC
    )");

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return highlights;
    }

    while (query.next()) {
        highlights.append(readHighlightFromQuery(query));
    }
    return highlights;
}

QStringList ProjectDatabase::getHighlightCategories() const
{
    QStringList categories;
    if (!m_isOpen) return categories;

    QSqlQuery query(m_db);
    query.prepare("SELECT DISTINCT category FROM saved_highlights ORDER BY category");

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return categories;
    }

    while (query.next()) {
        categories.append(query.value(0).toString());
    }
    return categories;
}

QVector<ProjectDatabase::SavedHighlight> ProjectDatabase::getHighlightsByCategory(const QString& category) const
{
    QVector<SavedHighlight> highlights;
    if (!m_isOpen) return highlights;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, page_id, category, name, notes, x, y, w, h, color, is_todo, created_at
        FROM saved_highlights
        WHERE category = ?
        ORDER BY created_at DESC
    )");
    query.addBindValue(category);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return highlights;
    }

    while (query.next()) {
        highlights.append(readHighlightFromQuery(query));
    }
    return highlights;
}

QVector<ProjectDatabase::SavedHighlight> ProjectDatabase::getTodoHighlights() const
{
    QVector<SavedHighlight> highlights;
    if (!m_isOpen) return highlights;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, page_id, category, name, notes, x, y, w, h, color, is_todo, created_at
        FROM saved_highlights
        WHERE is_todo = 1
        ORDER BY category, created_at DESC
    )");

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return highlights;
    }

    while (query.next()) {
        highlights.append(readHighlightFromQuery(query));
    }
    return highlights;
}

bool ProjectDatabase::deleteHighlight(int highlightId)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM saved_highlights WHERE id = ?");
    query.addBindValue(highlightId);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return query.numRowsAffected() > 0;
}

bool ProjectDatabase::deleteHighlightsForPage(const QString& pageId)
{
    if (!m_isOpen) return false;

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM saved_highlights WHERE page_id = ?");
    query.addBindValue(pageId);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

// =========================================================================
// OCR Corrections / Training Data
// =========================================================================

int ProjectDatabase::saveOcrCorrection(const OcrCorrection& correction)
{
    if (!m_isOpen) return -1;

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT INTO ocr_corrections (
            timestamp, measurement_id, page_source,
            measured_length_in, search_region_x, search_region_y, search_region_w, search_region_h,
            system_inches, system_text, system_confidence, all_candidates_json,
            correct_inches, correct_text, error_type, user_notes
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");
    
    query.addBindValue(correction.timestamp);
    query.addBindValue(correction.measurementId);
    query.addBindValue(correction.pageSource);
    query.addBindValue(correction.measuredLengthIn);
    query.addBindValue(correction.searchRegionX);
    query.addBindValue(correction.searchRegionY);
    query.addBindValue(correction.searchRegionW);
    query.addBindValue(correction.searchRegionH);
    query.addBindValue(correction.systemInches);
    query.addBindValue(correction.systemText);
    query.addBindValue(correction.systemConfidence);
    query.addBindValue(correction.allCandidatesJson);
    query.addBindValue(correction.correctInches);
    query.addBindValue(correction.correctText);
    query.addBindValue(correction.errorType);
    query.addBindValue(correction.userNotes);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        qWarning() << "saveOcrCorrection failed:" << m_lastError;
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<ProjectDatabase::OcrCorrection> ProjectDatabase::getAllOcrCorrections() const
{
    QVector<OcrCorrection> corrections;
    if (!m_isOpen) return corrections;

    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT id, timestamp, measurement_id, page_source,
               measured_length_in, search_region_x, search_region_y, search_region_w, search_region_h,
               system_inches, system_text, system_confidence, all_candidates_json,
               correct_inches, correct_text, error_type, user_notes
        FROM ocr_corrections
        ORDER BY timestamp DESC
    )");

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return corrections;
    }

    while (query.next()) {
        OcrCorrection c;
        c.id = query.value("id").toInt();
        c.timestamp = query.value("timestamp").toLongLong();
        c.measurementId = query.value("measurement_id").toInt();
        c.pageSource = query.value("page_source").toString();
        c.measuredLengthIn = query.value("measured_length_in").toDouble();
        c.searchRegionX = query.value("search_region_x").toDouble();
        c.searchRegionY = query.value("search_region_y").toDouble();
        c.searchRegionW = query.value("search_region_w").toDouble();
        c.searchRegionH = query.value("search_region_h").toDouble();
        c.systemInches = query.value("system_inches").toDouble();
        c.systemText = query.value("system_text").toString();
        c.systemConfidence = query.value("system_confidence").toDouble();
        c.allCandidatesJson = query.value("all_candidates_json").toString();
        c.correctInches = query.value("correct_inches").toDouble();
        c.correctText = query.value("correct_text").toString();
        c.errorType = query.value("error_type").toString();
        c.userNotes = query.value("user_notes").toString();
        corrections.append(c);
    }
    return corrections;
}

bool ProjectDatabase::exportOcrCorrections(const QString& filePath) const
{
    QVector<OcrCorrection> corrections = getAllOcrCorrections();
    if (corrections.isEmpty()) return false;

    QJsonArray jsonArray;
    for (const OcrCorrection& c : corrections) {
        QJsonObject obj;
        obj["id"] = c.id;
        obj["timestamp"] = c.timestamp;
        obj["measurement_id"] = c.measurementId;
        obj["page_source"] = c.pageSource;
        obj["measured_length_in"] = c.measuredLengthIn;
        obj["search_region"] = QJsonObject{
            {"x", c.searchRegionX}, {"y", c.searchRegionY},
            {"w", c.searchRegionW}, {"h", c.searchRegionH}
        };
        obj["system_inches"] = c.systemInches;
        obj["system_text"] = c.systemText;
        obj["system_confidence"] = c.systemConfidence;
        obj["all_candidates"] = QJsonDocument::fromJson(c.allCandidatesJson.toUtf8()).array();
        obj["correct_inches"] = c.correctInches;
        obj["correct_text"] = c.correctText;
        obj["error_type"] = c.errorType;
        obj["user_notes"] = c.userNotes;
        jsonArray.append(obj);
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        m_lastError = file.errorString();
        return false;
    }

    QJsonDocument doc(jsonArray);
    file.write(doc.toJson(QJsonDocument::Indented));
    return true;
}

// =========================================================================
// Legacy Compatibility Methods (redirect to new schema)
// =========================================================================

bool ProjectDatabase::hasExtractedText(const QString& pageId) const
{
    if (!m_isOpen) return false;
    
    // Get page info to find source_path and page_index
    Page page = getPage(pageId);
    if (page.id().isEmpty()) return false;
    
    // Check if we have text status for this page
    QSqlQuery query(m_db);
    query.prepare(R"(
        SELECT COUNT(*) FROM page_text_status 
        WHERE source_path = ? AND page_index = ?
    )");
    query.addBindValue(page.sourcePath());
    query.addBindValue(page.pdfPageIndex());
    
    if (query.exec() && query.next()) {
        return query.value(0).toInt() > 0;
    }
    return false;
}

bool ProjectDatabase::needsExtraction(const QString& sourcePath, qint64 sourceMtime, int pageIndex) const
{
    // Default to 150 DPI for legacy calls
    return needsTextExtraction(sourcePath, sourceMtime, pageIndex, 150);
}

QVector<ProjectDatabase::TextSearchResult> ProjectDatabase::searchPageText(
    const QString& searchQuery, int limit) const
{
    // First try text boxes (new schema)
    QVector<TextSearchResult> results = searchTextBoxes(searchQuery, limit);
    
    // If no results, try full text search
    if (results.isEmpty()) {
        results = searchFullText(searchQuery, limit);
    }
    
    return results;
}

// =========================================================================
// Page Cache - Rendered Images and Detected Lines
// =========================================================================

bool ProjectDatabase::savePageCache(const QString& pageId, const QImage& image)
{
    if (!m_isOpen || pageId.isEmpty() || image.isNull()) return false;

    // Compress image to PNG format
    QByteArray imageData;
    QBuffer buffer(&imageData);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    buffer.close();

    QSqlQuery query(m_db);
    query.prepare(R"(
        INSERT OR REPLACE INTO page_cache (page_id, image_data, width, height, cached_at)
        VALUES (?, ?, ?, ?, ?)
    )");
    query.addBindValue(pageId);
    query.addBindValue(imageData);
    query.addBindValue(image.width());
    query.addBindValue(image.height());
    query.addBindValue(QDateTime::currentSecsSinceEpoch());

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        qWarning() << "[DB] Failed to save page cache:" << m_lastError;
        return false;
    }

    qDebug() << "[DB] Saved page cache for" << pageId << "(" << imageData.size() / 1024 << "KB)";
    return true;
}

QImage ProjectDatabase::getPageCache(const QString& pageId) const
{
    if (!m_isOpen || pageId.isEmpty()) return QImage();

    QSqlQuery query(m_db);
    query.prepare("SELECT image_data FROM page_cache WHERE page_id = ?");
    query.addBindValue(pageId);

    if (query.exec() && query.next()) {
        QByteArray imageData = query.value(0).toByteArray();
        QImage image;
        image.loadFromData(imageData, "PNG");
        if (!image.isNull()) {
            qDebug() << "[DB] Loaded page cache for" << pageId;
        }
        return image;
    }

    return QImage();
}

bool ProjectDatabase::hasPageCache(const QString& pageId) const
{
    if (!m_isOpen || pageId.isEmpty()) return false;

    QSqlQuery query(m_db);
    query.prepare("SELECT COUNT(*) FROM page_cache WHERE page_id = ?");
    query.addBindValue(pageId);

    if (query.exec() && query.next()) {
        return query.value(0).toInt() > 0;
    }
    return false;
}

bool ProjectDatabase::deletePageCache(const QString& pageId)
{
    if (!m_isOpen || pageId.isEmpty()) return false;

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM page_cache WHERE page_id = ?");
    query.addBindValue(pageId);
    return query.exec();
}

bool ProjectDatabase::savePageLines(const QString& pageId, const QVector<CachedLine>& lines)
{
    if (!m_isOpen || pageId.isEmpty()) return false;

    // Delete existing lines for this page
    QSqlQuery deleteQuery(m_db);
    deleteQuery.prepare("DELETE FROM page_lines WHERE page_id = ?");
    deleteQuery.addBindValue(pageId);
    deleteQuery.exec();

    // Insert new lines
    QSqlQuery insertQuery(m_db);
    insertQuery.prepare(R"(
        INSERT INTO page_lines (page_id, x1, y1, x2, y2, is_horizontal)
        VALUES (?, ?, ?, ?, ?, ?)
    )");

    for (const CachedLine& line : lines) {
        insertQuery.addBindValue(pageId);
        insertQuery.addBindValue(line.x1);
        insertQuery.addBindValue(line.y1);
        insertQuery.addBindValue(line.x2);
        insertQuery.addBindValue(line.y2);
        insertQuery.addBindValue(line.isHorizontal ? 1 : 0);
        
        if (!insertQuery.exec()) {
            m_lastError = insertQuery.lastError().text();
            return false;
        }
    }

    qDebug() << "[DB] Saved" << lines.size() << "lines for page" << pageId;
    return true;
}

QVector<ProjectDatabase::CachedLine> ProjectDatabase::getPageLines(const QString& pageId) const
{
    QVector<CachedLine> lines;
    if (!m_isOpen || pageId.isEmpty()) return lines;

    QSqlQuery query(m_db);
    query.prepare("SELECT x1, y1, x2, y2, is_horizontal FROM page_lines WHERE page_id = ?");
    query.addBindValue(pageId);

    if (query.exec()) {
        while (query.next()) {
            CachedLine line;
            line.x1 = query.value(0).toDouble();
            line.y1 = query.value(1).toDouble();
            line.x2 = query.value(2).toDouble();
            line.y2 = query.value(3).toDouble();
            line.isHorizontal = query.value(4).toInt() != 0;
            lines.append(line);
        }
    }

    if (!lines.isEmpty()) {
        qDebug() << "[DB] Loaded" << lines.size() << "lines for page" << pageId;
    }
    return lines;
}

bool ProjectDatabase::hasPageLines(const QString& pageId) const
{
    if (!m_isOpen || pageId.isEmpty()) return false;

    QSqlQuery query(m_db);
    query.prepare("SELECT COUNT(*) FROM page_lines WHERE page_id = ?");
    query.addBindValue(pageId);

    if (query.exec() && query.next()) {
        return query.value(0).toInt() > 0;
    }
    return false;
}

bool ProjectDatabase::deletePageLines(const QString& pageId)
{
    if (!m_isOpen || pageId.isEmpty()) return false;

    QSqlQuery query(m_db);
    query.prepare("DELETE FROM page_lines WHERE page_id = ?");
    query.addBindValue(pageId);
    return query.exec();
}

QString ProjectDatabase::lastError() const
{
    return m_lastError;
}

