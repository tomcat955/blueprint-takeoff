#ifndef TAKEOFFITEM_H
#define TAKEOFFITEM_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <QPointF>
#include <QRectF>

/**
 * @brief Source of length used for pricing calculations.
 */
enum class LengthSource {
    Measured,  // Use calibration-derived measured length
    OCR        // Use OCR-detected dimension text length
};

/**
 * @brief Represents a takeoff measurement item with material assignment.
 * 
 * TakeoffItem replaces the old Measurement class with a streamlined model
 * focused on shape designation, quantity, and weight/cost calculations.
 * 
 * Supports OCR-detected dimension lengths as an alternative to calibrated
 * measured lengths for pricing purposes.
 */
class TakeoffItem
{
public:
    enum Kind {
        Line,
        Polyline,
        Area,      // Closed polygon — m_lengthInches stores area in sq in
        Count      // Single-point tally marker — m_lengthInches unused, m_qty is the count
    };

    TakeoffItem();
    TakeoffItem(Kind kind, const QVector<QPointF>& points, double lengthInches);

    // Identity
    int id() const { return m_id; }
    void setId(int id) { m_id = id; }

    QString pageId() const { return m_pageId; }
    void setPageId(const QString& pageId) { m_pageId = pageId; }

    // Geometry
    Kind kind() const { return m_kind; }
    void setKind(Kind kind) { m_kind = kind; }

    QVector<QPointF> points() const { return m_points; }
    void setPoints(const QVector<QPointF>& points) { m_points = points; }

    double lengthInches() const { return m_lengthInches; }
    void setLengthInches(double inches) { m_lengthInches = inches; }

    // Computed length
    double lengthFeet() const { return m_lengthInches / 12.0; }

    // Quantity
    int qty() const { return m_qty; }
    void setQty(int qty) { m_qty = qty > 0 ? qty : 1; }

    // Material assignment
    int shapeId() const { return m_shapeId; }
    void setShapeId(int id) { m_shapeId = id; }

    QString designation() const { return m_designation; }
    void setDesignation(const QString& designation) { m_designation = designation; }

    // Notes
    QString notes() const { return m_notes; }
    void setNotes(const QString& notes) { m_notes = notes; }

    // Area deduction (cutout): true if this Area subtracts from its designation's
    // net SF instead of adding. Area is stored POSITIVE; the sign is applied at
    // aggregation. Only meaningful for kind == Area.
    bool isDeduction() const { return m_isDeduction; }
    void setIsDeduction(bool d) { m_isDeduction = d; }

    // Optional parent assembly (file-explorer folder). 0 = standalone.
    int assemblyId() const { return m_assemblyId; }
    void setAssemblyId(int id) { m_assemblyId = id > 0 ? id : 0; }

    // Intended length (from dimension text suggestion) - DEPRECATED, use OCR fields
    double intendedLengthIn() const { return m_intendedLengthIn; }
    void setIntendedLengthIn(double inches) { m_intendedLengthIn = inches; }
    bool hasIntendedLength() const { return m_intendedLengthIn > 0; }

    QString intendedLengthSource() const { return m_intendedLengthSource; }
    void setIntendedLengthSource(const QString& source) { m_intendedLengthSource = source; }

    // OCR-detected dimension length (alternative to measured length for pricing)
    double measuredLengthIn() const { return m_measuredLengthIn; }
    void setMeasuredLengthIn(double inches) { m_measuredLengthIn = inches; }

    double ocrLengthIn() const { return m_ocrLengthIn; }
    void setOcrLengthIn(double inches) { m_ocrLengthIn = inches; }
    bool hasOcrLength() const { return m_ocrLengthIn > 0; }

    QString ocrLengthText() const { return m_ocrLengthText; }
    void setOcrLengthText(const QString& text) { m_ocrLengthText = text; }

    QRectF ocrLengthBboxPx() const { return m_ocrLengthBboxPx; }
    void setOcrLengthBboxPx(const QRectF& bbox) { m_ocrLengthBboxPx = bbox; }

    double ocrConfidence() const { return m_ocrConfidence; }
    void setOcrConfidence(double confidence) { m_ocrConfidence = confidence; }

    QStringList ocrTokensUsed() const { return m_ocrTokensUsed; }
    void setOcrTokensUsed(const QStringList& tokens) { m_ocrTokensUsed = tokens; }

    // Detection backend: "EMBEDDED" for PDFium text, "OCR" for Tesseract, empty if not detected
    QString detectionBackend() const { return m_detectionBackend; }
    void setDetectionBackend(const QString& backend) { m_detectionBackend = backend; }
    bool isEmbeddedTextDetection() const { return m_detectionBackend == "EMBEDDED" || m_detectionBackend == "PDF_TEXT"; }

    LengthSource lengthSource() const { return m_lengthSource; }
    void setLengthSource(LengthSource source) { m_lengthSource = source; }

    /**
     * @brief Get the length to use for pricing calculations.
     * 
     * Returns OCR length if source is OCR and OCR length is valid,
     * otherwise returns measured length.
     */
    double getLengthForPricing() const;

    // Weight/cost calculations (require external data)
    double weightLb(double wLbPerFt) const;
    double materialCost(double wLbPerFt, double pricePerLb) const;

    // Total length considering quantity
    double totalLengthFeet() const { return lengthFeet() * m_qty; }
    double totalLengthInches() const { return m_lengthInches * m_qty; }

    // Display helpers
    QString displayString() const;
    QString kindString() const;

    // Check if material is assigned
    bool hasMaterial() const { return m_shapeId > 0 && !m_designation.isEmpty(); }

private:
    int m_id = -1;
    QString m_pageId;
    Kind m_kind = Line;
    QVector<QPointF> m_points;
    double m_lengthInches = 0.0;
    int m_qty = 1;
    int m_shapeId = -1;
    QString m_designation;
    QString m_notes;
    double m_intendedLengthIn = -1.0;  // -1 = not set (DEPRECATED)
    QString m_intendedLengthSource;    // (DEPRECATED)

    // OCR dimension length fields
    double m_measuredLengthIn = 0.0;   // Calibration-derived length (preserved)
    double m_ocrLengthIn = -1.0;       // OCR-detected length (-1 = not set)
    QString m_ocrLengthText;           // Original OCR text, e.g., "10'-6""
    QRectF m_ocrLengthBboxPx;          // Bounding box in page pixels
    double m_ocrConfidence = 0.0;      // Confidence 0.0 to 1.0
    QStringList m_ocrTokensUsed;       // Debug: tokens used to build the dimension
    QString m_detectionBackend;        // "EMBEDDED" or "OCR" or empty
    LengthSource m_lengthSource = LengthSource::Measured;
    int m_assemblyId = 0;  // 0 = standalone (not in any assembly)
    bool m_isDeduction = false;  // area cutout (subtracts from net SF)
};

#endif // TAKEOFFITEM_H

