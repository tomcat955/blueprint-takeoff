#ifndef PRICEBOOKITEM_H
#define PRICEBOOKITEM_H

#include <QString>

/**
 * @brief Entry in the price book describing how a unit of work is billed.
 *
 * Mesh by area, steel by weight, hand-weld labor by inch, etc. The Quote
 * pipeline looks up rates here when resolving assembly child parts.
 */
class PriceBookItem
{
public:
    enum class Type {
        SteelByWeight,   // $/lb (multiplier on AISC lb/ft * length)
        MeshByArea,      // $/sqft
        LaborByInch,     // $/inch (e.g., hand-welding)
        LaborByHour,     // $/hour
        Unknown
    };

    PriceBookItem() = default;
    PriceBookItem(Type type, QString code, QString description, double rate)
        : m_type(type)
        , m_code(std::move(code))
        , m_description(std::move(description))
        , m_rate(rate)
    {}

    Type type() const { return m_type; }
    void setType(Type t) { m_type = t; }

    QString code() const { return m_code; }
    void setCode(const QString& c) { m_code = c; }

    QString description() const { return m_description; }
    void setDescription(const QString& d) { m_description = d; }

    double rate() const { return m_rate; }
    void setRate(double r) { m_rate = r; }

    static Type typeFromString(const QString& s);
    static QString typeToString(Type t);

private:
    Type m_type = Type::Unknown;
    QString m_code;
    QString m_description;
    double m_rate = 0.0;
};

#endif // PRICEBOOKITEM_H
