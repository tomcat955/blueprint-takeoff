#include "PriceBookItem.h"

PriceBookItem::Type PriceBookItem::typeFromString(const QString& s)
{
    const QString lower = s.toLower();
    if (lower == "steel_by_weight") return Type::SteelByWeight;
    if (lower == "mesh_by_area")    return Type::MeshByArea;
    if (lower == "labor_by_inch")   return Type::LaborByInch;
    if (lower == "labor_by_hour")   return Type::LaborByHour;
    return Type::Unknown;
}

QString PriceBookItem::typeToString(Type t)
{
    switch (t) {
        case Type::SteelByWeight: return QStringLiteral("steel_by_weight");
        case Type::MeshByArea:    return QStringLiteral("mesh_by_area");
        case Type::LaborByInch:   return QStringLiteral("labor_by_inch");
        case Type::LaborByHour:   return QStringLiteral("labor_by_hour");
        case Type::Unknown:
        default:                  return QStringLiteral("unknown");
    }
}
