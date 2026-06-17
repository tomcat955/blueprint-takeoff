#ifndef DEBUGLOGGER_H
#define DEBUGLOGGER_H

#include <QString>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QMutex>
#include <QVariantMap>
#include <QJsonDocument>
#include <QJsonObject>

/**
 * @brief Singleton debug logger for automated testing and debugging.
 * 
 * Features:
 * - Writes to debug.log in the app directory
 * - Can be enabled/disabled at runtime
 * - Thread-safe
 * - Supports categories and structured data
 * 
 * Usage:
 *   DebugLogger::instance().log("ZOOM", "zoomToRect called", {{"rect", "100,200,50,30"}});
 *   DEBUG_LOG("ZOOM", "Starting zoom operation");
 */
class DebugLogger
{
public:
    static DebugLogger& instance();

    /**
     * @brief Enable or disable logging.
     */
    void setEnabled(bool enabled);
    bool isEnabled() const { return m_enabled; }

    /**
     * @brief Set the log file path.
     */
    void setLogFile(const QString& path);

    /**
     * @brief Clear the log file.
     */
    void clear();

    /**
     * @brief Log a message with category.
     * @param category Category tag (e.g., "ZOOM", "SEARCH", "HIGHLIGHT")
     * @param message Human-readable message
     * @param data Optional structured data as key-value pairs
     */
    void log(const QString& category, const QString& message, 
             const QVariantMap& data = QVariantMap());

    /**
     * @brief Log with automatic file/line info.
     */
    void logWithLocation(const QString& category, const QString& message,
                         const QString& file, int line,
                         const QVariantMap& data = QVariantMap());

    /**
     * @brief Get the log file path.
     */
    QString logFilePath() const { return m_logPath; }

private:
    DebugLogger();
    ~DebugLogger();
    DebugLogger(const DebugLogger&) = delete;
    DebugLogger& operator=(const DebugLogger&) = delete;

    void writeEntry(const QString& entry);

    bool m_enabled;
    QString m_logPath;
    QMutex m_mutex;
};

// Convenience macros
#define DEBUG_LOG(category, message) \
    DebugLogger::instance().logWithLocation(category, message, __FILE__, __LINE__)

#define DEBUG_LOG_DATA(category, message, data) \
    DebugLogger::instance().logWithLocation(category, message, __FILE__, __LINE__, data)

#endif // DEBUGLOGGER_H











