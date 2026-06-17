#include "DebugLogger.h"
#include <QCoreApplication>
#include <QDir>
#include <QMutexLocker>
#include <QDebug>

DebugLogger& DebugLogger::instance()
{
    static DebugLogger instance;
    return instance;
}

DebugLogger::DebugLogger()
    : m_enabled(false)
    , m_logPath("debug.log")
{
    // Check environment variable for auto-enable
    if (qEnvironmentVariableIsSet("BLUEPRINT_DEBUG")) {
        m_enabled = true;
    }
}

DebugLogger::~DebugLogger()
{
}

void DebugLogger::setEnabled(bool enabled)
{
    QMutexLocker locker(&m_mutex);
    m_enabled = enabled;
    if (enabled) {
        qDebug() << "[DebugLogger] Logging enabled to:" << m_logPath;
    }
}

void DebugLogger::setLogFile(const QString& path)
{
    QMutexLocker locker(&m_mutex);
    m_logPath = path;
}

void DebugLogger::clear()
{
    QMutexLocker locker(&m_mutex);
    QFile::remove(m_logPath);
}

void DebugLogger::log(const QString& category, const QString& message, 
                      const QVariantMap& data)
{
    if (!m_enabled) return;

    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss.zzz");
    
    QString entry = QString("[%1] [%2] %3").arg(timestamp, category, message);
    
    if (!data.isEmpty()) {
        QJsonObject json;
        for (auto it = data.begin(); it != data.end(); ++it) {
            json[it.key()] = QJsonValue::fromVariant(it.value());
        }
        QJsonDocument doc(json);
        entry += " | " + QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
    }
    
    writeEntry(entry);
}

void DebugLogger::logWithLocation(const QString& category, const QString& message,
                                   const QString& file, int line,
                                   const QVariantMap& data)
{
    if (!m_enabled) return;

    // Extract just the filename from the path
    QString filename = QFileInfo(file).fileName();
    
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss.zzz");
    
    QString entry = QString("[%1] [%2] %3:%4 - %5")
        .arg(timestamp, category, filename)
        .arg(line)
        .arg(message);
    
    if (!data.isEmpty()) {
        QJsonObject json;
        for (auto it = data.begin(); it != data.end(); ++it) {
            json[it.key()] = QJsonValue::fromVariant(it.value());
        }
        QJsonDocument doc(json);
        entry += " | " + QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
    }
    
    writeEntry(entry);
}

void DebugLogger::writeEntry(const QString& entry)
{
    QMutexLocker locker(&m_mutex);
    
    QFile file(m_logPath);
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream stream(&file);
        stream << entry << "\n";
        file.close();
    }
    
    // Also output to console for real-time debugging
    qDebug().noquote() << entry;
}











