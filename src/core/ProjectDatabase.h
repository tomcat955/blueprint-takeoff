#ifndef PROJECTDATABASE_H
#define PROJECTDATABASE_H

#include <QString>
#include <QVector>
#include <QPointF>
#include <QSqlDatabase>
#include <QImage>

// Forward declarations
class TakeoffItem;
class Page;
class TextAnnotation;
class Assembly;
struct ShapeRow;

/**
 * @brief Manages SQLite database for project persistence.
 * 
 * Handles all CRUD operations for pages, takeoff items, shapes, and project settings.
 * Each project is stored as a single .takeoff.db file.
 */
class ProjectDatabase
{
public:
    ProjectDatabase();
    ~ProjectDatabase();

    /**
     * @brief Create a new project database file.
     * @param path Path to the .takeoff.db file
     * @return true if successful
     */
    bool create(const QString& path);

    /**
     * @brief Open an existing project database.
     * @param path Path to the .takeoff.db file
     * @return true if successful
     */
    bool open(const QString& path);

    /**
     * @brief Close the database connection.
     */
    void close();

    /**
     * @brief Check if the database is open.
     */
    bool isOpen() const;

    /**
     * @brief Get the current database file path.
     */
    QString filePath() const;

    /**
     * @brief Flush the write-ahead log to the main database file.
     *
     * SQLite in WAL mode accumulates changes in a sidecar `-wal` file until
     * a checkpoint moves them into the .db itself. Use this before a backup,
     * Save As copy, or when the user explicitly asks for a Save commit point
     * to ensure the .db file alone is a self-contained snapshot.
     *
     * @return true if the checkpoint succeeded.
     */
    bool checkpointWal();

    // =========================================================================
    // Project Settings
    // =========================================================================

    QString getProjectSetting(const QString& key, const QString& defaultValue = QString()) const;
    void setProjectSetting(const QString& key, const QString& value);

    double getMaterialPricePerLb() const;
    void setMaterialPricePerLb(double pricePerLb);

    QString getProjectName() const;
    void setProjectName(const QString& name);

    // =========================================================================
    // Pages
    // =========================================================================

    bool insertPage(const Page& page);
    bool updatePage(const Page& page);
    bool deletePage(const QString& pageId);
    Page getPage(const QString& pageId) const;
    QVector<Page> getAllPages() const;

    // =========================================================================
    // Takeoff Items
    // =========================================================================

    int insertTakeoffItem(const TakeoffItem& item);  // Returns new ID
    bool updateTakeoffItem(const TakeoffItem& item);
    bool deleteTakeoffItem(int itemId);
    TakeoffItem getTakeoffItem(int itemId) const;
    QVector<TakeoffItem> getTakeoffItemsForPage(const QString& pageId) const;
    QVector<TakeoffItem> getAllTakeoffItems() const;

    // =========================================================================
    // Assemblies (file-explorer "folders" that contain takeoff items)
    // =========================================================================

    int insertAssembly(const Assembly& a);  // Returns new ID
    bool updateAssembly(const Assembly& a);
    bool deleteAssembly(int assemblyId);
    Assembly getAssembly(int assemblyId) const;
    QVector<Assembly> getAllAssemblies() const;
    // Reset all takeoff_items.assembly_id matching this id back to NULL.
    bool detachItemsFromAssembly(int assemblyId);

    // =========================================================================
    // Text Annotations
    // =========================================================================

    int insertTextAnnotation(const TextAnnotation& annotation);  // Returns new ID
    bool updateTextAnnotation(const TextAnnotation& annotation);
    bool deleteTextAnnotation(int annotationId);
    TextAnnotation getTextAnnotation(int annotationId) const;
    QVector<TextAnnotation> getTextAnnotationsForPage(const QString& pageId) const;
    QVector<TextAnnotation> getAllTextAnnotations() const;

    // =========================================================================
    // Shapes (AISC database)
    // =========================================================================

    int insertShape(const QString& designation, const QString& shapeType, double wLbPerFt);
    bool updateShape(int shapeId, const QString& designation, const QString& shapeType, double wLbPerFt);
    bool deleteShape(int shapeId);

    // Insert an area-priced shape (mesh or plate). For mesh, ratePerSqft is
    // the direct $/sqft. For plate, ratePerSqft can be 0 and wLbPerFt is used
    // as lb/sqft so cost = area * lb/sqft * global $/lb.
    int insertAreaShape(const QString& designation,
                        const QString& shapeType,
                        double lbPerSqft,
                        double ratePerSqft);

    struct Shape {
        int id = -1;
        QString designation;
        QString shapeType;
        double wLbPerFt = 0.0;       // For Linear: lb/ft. For PLATE: lb/sqft.
        double ratePerSqft = 0.0;    // For MESH: direct $/sqft. 0 otherwise.
    };
    
    Shape getShape(int shapeId) const;
    Shape getShapeByDesignation(const QString& designation) const;
    QVector<Shape> getAllShapes() const;
    QVector<Shape> searchShapes(const QString& searchText, const QString& typeFilter = QString(), int limit = 100) const;
    QStringList getAllDesignations() const;  // For autocomplete
    QStringList getShapeTypes() const;
    int getShapeCount() const;
    bool hasShapes() const;
    void clearShapes();

    /**
     * @brief Import shapes from CSV file.
     * @param filePath Path to CSV file
     * @return Number of shapes imported, or -1 on error
     */
    int importShapesFromCsv(const QString& filePath);

    // =========================================================================
    // PDF Text Pipeline - Unified Schema
    // =========================================================================

    /**
     * @brief Text extraction status
     */
    enum class TextStatus {
        Unknown,
        TextOk,      // Embedded text extracted successfully
        NeedsOcr,    // No usable text, needs OCR
        OcrOk,       // OCR completed successfully
        Failed       // Extraction failed
    };

    /**
     * @brief Text extraction method used
     */
    enum class TextMethod {
        None,
        Qt,
        Pdfium,
        Ocr
    };

    /**
     * @brief Page text status record
     */
    struct PageTextStatus {
        QString sourcePath;
        qint64 sourceMtime = 0;
        int pageIndex = 0;
        int dpi = 150;
        TextStatus status = TextStatus::Unknown;
        TextMethod method = TextMethod::None;
        int charCount = 0;
        int wordCount = 0;
        double garbageRatio = 0.0;
        qint64 updatedAt = 0;
    };

    /**
     * @brief Result from text search.
     */
    struct TextSearchResult {
        QString pageId;
        int pageIndex = 0;
        QString snippet;
        bool needsOcr = false;
        double x = 0, y = 0, w = 0, h = 0;  // Bounding box in pixels
    };

    /**
     * @brief A text box (word/line) with bounding box in pixel coordinates.
     */
    struct TextBox {
        int id = -1;
        QString text;
        double x_px = 0, y_px = 0, w_px = 0, h_px = 0;
        double confidence = -1;  // -1 = embedded text
        QString backend;  // "EMBEDDED" or "OCR"
    };

    /**
     * @brief Embedded text status for PDFium extraction.
     */
    enum class EmbeddedStatus {
        Unknown,
        Ok,      // Text extracted successfully with punctuation preserved
        Empty,   // Page has no embedded text
        Failed   // Extraction failed
    };

    /**
     * @brief An embedded text run with preserved punctuation.
     * 
     * Unlike TextBox which may lose punctuation during Qt's tokenization,
     * EmbeddedTextRun preserves ALL characters including ', ", -, primes.
     */
    struct EmbeddedTextRun {
        int id = -1;
        QString text;           // Normalized text (primes -> ', etc.)
        QString rawText;        // Original unicode text
        double x_px = 0, y_px = 0, w_px = 0, h_px = 0;
        float angle = 0;        // Rotation angle in radians (0 = horizontal)
    };

    // ----- Page Text Status Methods -----

    /**
     * @brief Store text extraction status for a page.
     */
    bool storeTextStatus(const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi,
                         TextStatus status, TextMethod method,
                         int charCount, int wordCount, double garbageRatio);

    /**
     * @brief Get text extraction status for a page.
     */
    PageTextStatus getTextStatus(const QString& sourcePath, qint64 sourceMtime, 
                                  int pageIndex, int dpi) const;

    /**
     * @brief Check if text extraction is needed for a page.
     */
    bool needsTextExtraction(const QString& sourcePath, qint64 sourceMtime, 
                             int pageIndex, int dpi) const;

    // ----- Text Boxes Methods -----

    /**
     * @brief Store text boxes for a page.
     */
    bool storeTextBoxes(const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi,
                        const QString& backend, const QVector<TextBox>& boxes);

    /**
     * @brief Get text boxes for a page.
     */
    QVector<TextBox> getTextBoxes(const QString& sourcePath, qint64 sourceMtime, 
                                   int pageIndex, int dpi) const;

    /**
     * @brief Get text boxes that intersect a region.
     */
    QVector<TextBox> getTextBoxesInRegion(const QString& sourcePath,
                                           int pageIndex, int dpi,
                                           double x, double y, double w, double h) const;

    /**
     * @brief Search text boxes and return matches with bboxes.
     */
    QVector<TextSearchResult> searchTextBoxes(const QString& query, int limit = 50) const;

    /**
     * @brief Delete text boxes for a page.
     */
    bool deleteTextBoxes(const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi);

    // ----- Embedded Text Runs (PDFium with punctuation preserved) -----

    /**
     * @brief Store embedded text extraction status for a page.
     */
    bool storeEmbeddedStatus(const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi,
                             EmbeddedStatus status);

    /**
     * @brief Get embedded text extraction status for a page.
     */
    EmbeddedStatus getEmbeddedStatus(const QString& sourcePath, qint64 sourceMtime, 
                                      int pageIndex, int dpi) const;

    /**
     * @brief Check if embedded text extraction is needed.
     */
    bool needsEmbeddedExtraction(const QString& sourcePath, qint64 sourceMtime, 
                                  int pageIndex, int dpi) const;

    /**
     * @brief Store embedded text runs for a page.
     */
    bool storeEmbeddedRuns(const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi,
                           const QVector<EmbeddedTextRun>& runs);

    /**
     * @brief Get embedded text runs for a page.
     */
    QVector<EmbeddedTextRun> getEmbeddedRuns(const QString& sourcePath, qint64 sourceMtime, 
                                              int pageIndex, int dpi) const;

    /**
     * @brief Get embedded text runs that intersect a region.
     */
    QVector<EmbeddedTextRun> getEmbeddedRunsInRegion(const QString& sourcePath,
                                                      int pageIndex, int dpi,
                                                      double x, double y, double w, double h) const;

    /**
     * @brief Delete embedded text runs for a page.
     */
    bool deleteEmbeddedRuns(const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi);

    // ----- Cached Dimensions (for fast dimension detection) -----

    /**
     * @brief A cached dimension with position for fast lookup.
     */
    struct CachedDimension {
        int id = -1;
        QString text;           // Original text from PDF (e.g., "19'-2\"")
        int feet = 0;
        int inches = 0;
        double totalInches = 0;
        double x_px = 0, y_px = 0, w_px = 0, h_px = 0;  // Bounding box in pixels
    };

    /**
     * @brief Store cached dimensions for a page.
     */
    bool storeCachedDimensions(const QString& sourcePath, int pageIndex,
                               const QVector<CachedDimension>& dims);

    /**
     * @brief Get cached dimensions for a page.
     */
    QVector<CachedDimension> getCachedDimensions(const QString& sourcePath, int pageIndex) const;

    /**
     * @brief Check if dimensions are cached for a page.
     */
    bool hasCachedDimensions(const QString& sourcePath, int pageIndex) const;

    /**
     * @brief Clear cached dimensions for a page.
     */
    bool clearCachedDimensions(const QString& sourcePath, int pageIndex);

    // ----- Trade Lens Findings -----

    /**
     * @brief A Trade Lens finding (cached scan result).
     */
    struct TradeLensFindingRow {
        int id = -1;
        QString lensId;
        int pageIndex = 0;
        QString title;
        double score = 0;
        double confidence = 0;
        double x_px = 0, y_px = 0, w_px = 0, h_px = 0;
        QString topTermsJson;  // JSON array string
        int hitCount = 0;
    };

    /**
     * @brief Store Trade Lens findings for a PDF.
     */
    bool storeTradeLensFindings(const QString& sourcePath, const QString& lensId,
                                const QVector<TradeLensFindingRow>& findings);

    /**
     * @brief Get Trade Lens findings for a PDF.
     */
    QVector<TradeLensFindingRow> getTradeLensFindings(const QString& sourcePath, 
                                                       const QString& lensId) const;

    /**
     * @brief Check if Trade Lens findings exist for a PDF/lens combination.
     */
    bool hasTradeLensFindings(const QString& sourcePath, const QString& lensId) const;

    /**
     * @brief Clear Trade Lens findings for a PDF.
     */
    bool clearTradeLensFindings(const QString& sourcePath, const QString& lensId = QString());

    // ----- Full Text Methods -----

    /**
     * @brief Store full page text.
     */
    bool storeFullText(const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi,
                       const QString& backend, const QString& fullText);

    /**
     * @brief Get full page text.
     */
    QString getFullText(const QString& sourcePath, qint64 sourceMtime, 
                        int pageIndex, int dpi) const;

    /**
     * @brief Search full text across all pages.
     */
    QVector<TextSearchResult> searchFullText(const QString& query, int limit = 50) const;

    /**
     * @brief Delete full text for a page.
     */
    bool deleteFullText(const QString& sourcePath, qint64 sourceMtime, int pageIndex, int dpi);

    // ----- Saved Highlights / Bookmarks -----

    /**
     * @brief Saved highlight/bookmark data structure.
     */
    struct SavedHighlight {
        int id = -1;
        QString pageId;
        QString category = "General";
        QString name;
        QString notes;
        double x = 0, y = 0, w = 0, h = 0;
        QString color = "yellow";
        bool isTodo = false;
        qint64 createdAt = 0;
    };

    /**
     * @brief Save a highlight/bookmark to the database.
     * @return The ID of the new highlight, or -1 on error.
     */
    int saveHighlight(const SavedHighlight& highlight);

    /**
     * @brief Update an existing highlight.
     */
    bool updateHighlight(const SavedHighlight& highlight);

    /**
     * @brief Get all saved highlights for a page.
     */
    QVector<SavedHighlight> getSavedHighlights(const QString& pageId) const;

    /**
     * @brief Get all saved highlights in the project.
     */
    QVector<SavedHighlight> getAllSavedHighlights() const;

    /**
     * @brief Get all unique categories used in saved highlights.
     */
    QStringList getHighlightCategories() const;

    /**
     * @brief Get saved highlights filtered by category.
     */
    QVector<SavedHighlight> getHighlightsByCategory(const QString& category) const;

    /**
     * @brief Get only to-do highlights.
     */
    QVector<SavedHighlight> getTodoHighlights() const;

    /**
     * @brief Delete a saved highlight.
     */
    bool deleteHighlight(int highlightId);

    /**
     * @brief Delete all saved highlights for a page.
     */
    bool deleteHighlightsForPage(const QString& pageId);

    // ----- OCR Corrections / Training Data -----

    /**
     * @brief OCR dimension candidate (for debugging/training).
     */
    struct OcrCandidate {
        QString patternText;
        double parsedInches = 0;
        double bboxX = 0, bboxY = 0, bboxW = 0, bboxH = 0;
        double distanceToMeasurement = 0;
        int priority = 0;
        double score = 0;
        bool inSearchRegion = false;
    };

    /**
     * @brief OCR correction record for training/debugging.
     */
    struct OcrCorrection {
        int id = -1;
        qint64 timestamp = 0;
        int measurementId = -1;
        QString pageSource;
        
        // Input context
        double measuredLengthIn = 0;
        double searchRegionX = 0, searchRegionY = 0, searchRegionW = 0, searchRegionH = 0;
        
        // System decision
        double systemInches = 0;
        QString systemText;
        double systemConfidence = 0;
        QString allCandidatesJson;  // JSON array of OcrCandidate
        
        // User correction
        double correctInches = 0;
        QString correctText;
        QString errorType;  // "wrong_pattern", "wrong_parse", "missed", "location"
        QString userNotes;
    };

    /**
     * @brief Save an OCR correction for training/debugging.
     * @return The ID of the new correction, or -1 on error.
     */
    int saveOcrCorrection(const OcrCorrection& correction);

    /**
     * @brief Get all OCR corrections.
     */
    QVector<OcrCorrection> getAllOcrCorrections() const;

    /**
     * @brief Export OCR corrections to JSON file for analysis.
     */
    bool exportOcrCorrections(const QString& filePath) const;

    // ----- Migration -----

    /**
     * @brief Migrate to new text schema (drops old tables).
     */
    void migrateToNewTextSchema();

    // =========================================================================
    // Page Cache - Rendered Images and Detected Lines
    // =========================================================================

    /**
     * @brief Detected line for snapping (stored in database).
     */
    struct CachedLine {
        double x1, y1, x2, y2;
        bool isHorizontal;
    };

    /**
     * @brief Save rendered page image to cache.
     * @param pageId Page ID
     * @param image Rendered image
     * @return true if successful
     */
    bool savePageCache(const QString& pageId, const QImage& image);

    /**
     * @brief Load cached page image.
     * @param pageId Page ID
     * @return Cached image, or null if not in cache
     */
    QImage getPageCache(const QString& pageId) const;

    /**
     * @brief Check if page has cached image.
     */
    bool hasPageCache(const QString& pageId) const;

    /**
     * @brief Delete cached page image.
     */
    bool deletePageCache(const QString& pageId);

    /**
     * @brief Save detected lines for a page.
     * @param pageId Page ID
     * @param lines Detected lines
     * @return true if successful
     */
    bool savePageLines(const QString& pageId, const QVector<CachedLine>& lines);

    /**
     * @brief Load cached lines for a page.
     * @param pageId Page ID
     * @return Cached lines, or empty if not in cache
     */
    QVector<CachedLine> getPageLines(const QString& pageId) const;

    /**
     * @brief Check if page has cached lines.
     */
    bool hasPageLines(const QString& pageId) const;

    /**
     * @brief Delete cached lines for a page.
     */
    bool deletePageLines(const QString& pageId);

    // ----- Legacy compatibility (to be removed) -----
    bool hasExtractedText(const QString& pageId) const;
    bool needsExtraction(const QString& sourcePath, qint64 sourceMtime, int pageIndex) const;
    QVector<TextSearchResult> searchPageText(const QString& query, int limit = 50) const;

    /**
     * @brief Get the last error message.
     */
    QString lastError() const;

private:
    void createSchema();
    QString serializePoints(const QVector<QPointF>& points) const;
    QVector<QPointF> deserializePoints(const QString& json) const;

    QSqlDatabase m_db;
    QString m_connectionName;
    QString m_filePath;
    mutable QString m_lastError;
    bool m_isOpen;
};

#endif // PROJECTDATABASE_H

