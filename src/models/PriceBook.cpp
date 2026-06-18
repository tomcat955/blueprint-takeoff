#include "PriceBook.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

PriceBookItem PriceBook::findByCode(const QString& code) const
{
    for (const PriceBookItem& it : m_items) {
        if (it.code() == code) return it;
    }
    return PriceBookItem();
}

bool PriceBook::loadFromFile(const QString& path, QString* errorOut)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorOut) *errorOut = QString("Cannot open %1: %2").arg(path, f.errorString());
        return false;
    }
    const QByteArray bytes = f.readAll();
    f.close();
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (doc.isNull() || !doc.isObject()) {
        if (errorOut) *errorOut = QString("Parse error at offset %1: %2")
                                       .arg(err.offset).arg(err.errorString());
        return false;
    }
    const QJsonArray itemsArr = doc.object().value("items").toArray();
    m_items.clear();
    m_items.reserve(itemsArr.size());
    for (const QJsonValue& v : itemsArr) {
        const QJsonObject obj = v.toObject();
        PriceBookItem pbi(
            PriceBookItem::typeFromString(obj.value("type").toString()),
            obj.value("code").toString(),
            obj.value("description").toString(),
            obj.value("rate").toDouble(0.0));
        m_items.append(pbi);
    }
    return true;
}

bool PriceBook::saveToFile(const QString& path, QString* errorOut) const
{
    QJsonArray arr;
    for (const PriceBookItem& it : m_items) {
        QJsonObject obj;
        obj.insert("type", PriceBookItem::typeToString(it.type()));
        obj.insert("code", it.code());
        obj.insert("description", it.description());
        obj.insert("rate", it.rate());
        arr.append(obj);
    }
    QJsonObject root;
    root.insert("items", arr);
    root.insert("schema_version", 1);
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);

    QFileInfo fi(path);
    QDir().mkpath(fi.absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QString("Cannot write %1: %2").arg(path, f.errorString());
        return false;
    }
    f.write(bytes);
    f.close();
    return true;
}

PriceBook PriceBook::defaultPriceBook()
{
    // Industry placeholder rates for U.S. fabrication. Override in the
    // Tools -> Edit Price Book... dialog.
    PriceBook pb;
    pb.m_items = {
        // Mesh — woven crimped (intercrimp) wire. NOT welded wire — woven can't
        // be seamed, so cuts come from full sheets/rolls (CW1 on the orangutan job).
        PriceBookItem(PriceBookItem::Type::MeshByArea, "2x2_0.25_woven_galv",
                      "2\"x2\" 1/4\" woven crimped wire, galvanized", 2.50),
        // Mesh — galvanized welded wire and chain link
        PriceBookItem(PriceBookItem::Type::MeshByArea, "2x2_12ga_galv",
                      "2\"x2\" 12ga galvanized welded wire", 3.50),
        PriceBookItem(PriceBookItem::Type::MeshByArea, "2x4_12ga_galv",
                      "2\"x4\" 12ga galvanized welded wire", 3.20),
        PriceBookItem(PriceBookItem::Type::MeshByArea, "1x1_14ga_galv",
                      "1\"x1\" 14ga galvanized welded wire", 4.20),
        PriceBookItem(PriceBookItem::Type::MeshByArea, "1x1_14ga_ss316",
                      "1\"x1\" 14ga stainless 316 welded wire", 12.00),
        PriceBookItem(PriceBookItem::Type::MeshByArea, "chainlink_9ga",
                      "9ga galvanized chain link", 1.20),
        PriceBookItem(PriceBookItem::Type::MeshByArea, "chainlink_6ga",
                      "6ga galvanized chain link", 1.60),
        // Labor
        PriceBookItem(PriceBookItem::Type::LaborByInch, "weld_hand",
                      "Hand welding (per inch of weld)", 1.50),
        PriceBookItem(PriceBookItem::Type::LaborByHour, "shop_labor",
                      "Shop labor (per hour)", 85.00),
    };
    return pb;
}

QString PriceBook::userPriceBookPath()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty()) return QStringLiteral("./pricebook.json");
    return QDir(base).filePath(QStringLiteral("BlueprintTakeoff/pricebook.json"));
}
