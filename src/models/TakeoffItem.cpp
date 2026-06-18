#include "TakeoffItem.h"

TakeoffItem::TakeoffItem()
    : m_id(-1)
    , m_kind(Line)
    , m_lengthInches(0.0)
    , m_qty(1)
    , m_shapeId(-1)
{
}

TakeoffItem::TakeoffItem(Kind kind, const QVector<QPointF>& points, double lengthInches)
    : m_id(-1)
    , m_kind(kind)
    , m_points(points)
    , m_lengthInches(lengthInches)
    , m_qty(1)
    , m_shapeId(-1)
    , m_measuredLengthIn(lengthInches)  // Store measured length explicitly
    , m_ocrLengthIn(-1.0)
    , m_ocrConfidence(0.0)
    , m_lengthSource(LengthSource::Measured)
{
}

double TakeoffItem::getLengthForPricing() const
{
    // Use OCR length if source is OCR and OCR length is valid
    if (m_lengthSource == LengthSource::OCR && m_ocrLengthIn > 0) {
        return m_ocrLengthIn;
    }
    // Fall back to measured length (use m_measuredLengthIn if set, else m_lengthInches)
    return m_measuredLengthIn > 0 ? m_measuredLengthIn : m_lengthInches;
}

double TakeoffItem::weightLb(double wLbPerFt) const
{
    if (wLbPerFt <= 0.0) return 0.0;
    return totalLengthFeet() * wLbPerFt;
}

double TakeoffItem::materialCost(double wLbPerFt, double pricePerLb) const
{
    return weightLb(wLbPerFt) * pricePerLb;
}

QString TakeoffItem::displayString() const
{
    QString result = kindString();

    if (!m_designation.isEmpty()) {
        result += QString(" - %1").arg(m_designation);
    }

    if (m_kind == Count) {
        // Counts have no length — show the tally as EA.
        result += QString(" (%1 EA)").arg(m_qty);
        return result;
    }

    result += QString(" (%1 ft").arg(lengthFeet(), 0, 'f', 2);

    if (m_qty > 1) {
        result += QString(" x%1").arg(m_qty);
    }

    result += ")";

    return result;
}

QString TakeoffItem::kindString() const
{
    switch (m_kind) {
        case Line: return "Line";
        case Polyline: return "Polyline";
        case Area: return "Area";
        case Count: return "Count";
        default: return "Unknown";
    }
}

