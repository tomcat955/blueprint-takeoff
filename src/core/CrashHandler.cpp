#include "CrashHandler.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <exception>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <dbghelp.h>
#endif

namespace {

static std::atomic_bool g_installed{false};
static QMutex g_logMutex;
static QString g_lastAction;
static QString g_context; // simple key=value;key=value string

// Debug file for crash handler initialization
static void crashDebugLog(const char* msg) {
    FILE* f = fopen("crashhandler_debug.log", "a");
    if (f) {
        fprintf(f, "%s\n", msg);
        fclose(f);
    }
}

static QString appDataBaseDir()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    
    // Debug: write to file what path we're getting
    crashDebugLog(QString("AppDataLocation = '%1'").arg(base).toUtf8().constData());
    
    if (base.isEmpty()) {
        // Fallback to temp if AppDataLocation is unavailable
        base = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/BlueprintTakeoff";
        crashDebugLog(QString("Using fallback = '%1'").arg(base).toUtf8().constData());
    }
    return base;
}

static QString logsDir()
{
    return appDataBaseDir() + "/logs";
}

static QString dumpsDir()
{
    return appDataBaseDir() + "/dumps";
}

static QString crashLogFilePath()
{
    return logsDir() + "/crash.log";
}

static void ensureDirExists(const QString& path)
{
    QDir d(path);
    if (!d.exists()) {
        bool ok = QDir().mkpath(path);
        crashDebugLog(QString("mkpath('%1') = %2").arg(path).arg(ok ? "SUCCESS" : "FAILED").toUtf8().constData());
    } else {
        crashDebugLog(QString("dir exists: '%1'").arg(path).toUtf8().constData());
    }
}

static void rotateIfTooLarge(const QString& logPath, qint64 maxBytes)
{
    QFileInfo fi(logPath);
    if (!fi.exists() || fi.size() < maxBytes) {
        return;
    }

    // Rotate: crash.log -> crash.log.1 (overwrite)
    const QString rotated = logPath + ".1";
    QFile::remove(rotated);
    QFile::rename(logPath, rotated);
}

static void appendLine(const QString& line)
{
    QMutexLocker locker(&g_logMutex);

    ensureDirExists(logsDir());
    const QString path = crashLogFilePath();
    rotateIfTooLarge(path, 10 * 1024 * 1024); // 10MB

    QFile f(path);
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream ts(&f);
        ts << line << "\n";
        f.close();
    }
}

static QString formatPrefix(QtMsgType type)
{
    switch (type) {
        case QtDebugMsg:   return "DBG";
        case QtInfoMsg:    return "INF";
        case QtWarningMsg: return "WRN";
        case QtCriticalMsg:return "CRT";
        case QtFatalMsg:   return "FTL";
    }
    return "MSG";
}

static void qtMessageHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg)
{
    // Avoid recursion if logging itself triggers Qt messages
    thread_local bool inHandler = false;
    if (inHandler) {
        return;
    }
    inHandler = true;

    const QString ts = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    const quintptr tid = reinterpret_cast<quintptr>(QThread::currentThreadId());

    QString loc;
    if (ctx.file && ctx.function) {
        loc = QString("%1:%2 - %3").arg(ctx.file).arg(ctx.line).arg(ctx.function);
    } else if (ctx.file) {
        loc = QString("%1:%2").arg(ctx.file).arg(ctx.line);
    }

    QString line = QString("[%1] [%2] [tid:%3] %4")
        .arg(ts)
        .arg(formatPrefix(type))
        .arg(QString::number(tid))
        .arg(msg);

    if (!loc.isEmpty()) {
        line += QString(" | %1").arg(loc);
    }

    // Include breadcrumb context on warnings/errors/fatals
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) {
        QMutexLocker locker(&g_logMutex);
        if (!g_lastAction.isEmpty()) {
            line += QString(" | lastAction=%1").arg(g_lastAction);
        }
        if (!g_context.isEmpty()) {
            line += QString(" | context=%1").arg(g_context);
        }
    }

    // Write to crash log file
    appendLine(line);
    
    // ALSO print to stderr (console) for real-time debugging
    fprintf(stderr, "%s\n", line.toUtf8().constData());
    fflush(stderr);

    // Still forward to default handler for debugger visibility
    if (type == QtFatalMsg) {
        inHandler = false;
        abort();
    }

    inHandler = false;
}

#ifdef _WIN32
static QString makeDumpPath()
{
    ensureDirExists(dumpsDir());
    const QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    const DWORD pid = GetCurrentProcessId();
    return QString("%1/crash_%2_%3.dmp").arg(dumpsDir()).arg(ts).arg(pid);
}

static void writeMinidump(EXCEPTION_POINTERS* ep)
{
    const QString dumpPath = makeDumpPath();
    HANDLE hFile = CreateFileW(reinterpret_cast<LPCWSTR>(dumpPath.utf16()),
                               GENERIC_WRITE,
                               FILE_SHARE_READ,
                               nullptr,
                               CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL,
                               nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        appendLine(QString("[DMP] Failed to create dump file: %1 (err=%2)")
                       .arg(dumpPath)
                       .arg(GetLastError()));
        return;
    }

    MINIDUMP_EXCEPTION_INFORMATION mei;
    mei.ThreadId = GetCurrentThreadId();
    mei.ExceptionPointers = ep;
    mei.ClientPointers = FALSE;

    const MINIDUMP_TYPE dumpType = (MINIDUMP_TYPE)(
        MiniDumpWithIndirectlyReferencedMemory |
        MiniDumpScanMemory |
        MiniDumpWithThreadInfo
    );

    BOOL ok = MiniDumpWriteDump(GetCurrentProcess(),
                                GetCurrentProcessId(),
                                hFile,
                                dumpType,
                                ep ? &mei : nullptr,
                                nullptr,
                                nullptr);

    CloseHandle(hFile);

    appendLine(QString("[DMP] %1 | path=%2")
                   .arg(ok ? "WROTE" : "FAILED")
                   .arg(dumpPath));
}

static LONG WINAPI unhandledExceptionFilter(EXCEPTION_POINTERS* ep)
{
    QString crashMsg = QString("[CRASH] Unhandled exception caught. lastAction=%1 context=%2")
                   .arg(g_lastAction)
                   .arg(g_context);
    appendLine(crashMsg);
    
    // Print to console for immediate visibility
    fprintf(stderr, "\n!!! CRASH !!!\n%s\n", crashMsg.toUtf8().constData());
    fflush(stderr);
    
    writeMinidump(ep);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

static void terminateHandler()
{
    QString crashMsg = QString("[CRASH] std::terminate called. lastAction=%1 context=%2")
                   .arg(g_lastAction)
                   .arg(g_context);
    appendLine(crashMsg);
    
    // Print to console for immediate visibility
    fprintf(stderr, "\n!!! CRASH (std::terminate) !!!\n%s\n", crashMsg.toUtf8().constData());
    fflush(stderr);
    
#ifdef _WIN32
    writeMinidump(nullptr);
#endif
    std::abort();
}

} // namespace

void CrashHandler::install()
{
    bool expected = false;
    if (!g_installed.compare_exchange_strong(expected, true)) {
        return;
    }

    ensureDirExists(logsDir());
    ensureDirExists(dumpsDir());

    appendLine("============================================================");
    appendLine(QString("[INIT] CrashHandler installed at %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate)));
    appendLine(QString("[INIT] crash.log=%1").arg(crashLogFilePath()));
    appendLine(QString("[INIT] dumpsDir=%1").arg(dumpsDir()));

    qInstallMessageHandler(qtMessageHandler);
    std::set_terminate(terminateHandler);

#ifdef _WIN32
    SetUnhandledExceptionFilter(unhandledExceptionFilter);
    // Ensure DbgHelp uses the newer behavior if present
    SymInitialize(GetCurrentProcess(), nullptr, TRUE);
#endif
}

void CrashHandler::setLastAction(const QString& action)
{
    QMutexLocker locker(&g_logMutex);
    g_lastAction = action.left(300);
}

void CrashHandler::setContext(const QString& key, const QString& value)
{
    QMutexLocker locker(&g_logMutex);
    // Keep it very small and simple; append/replace not needed for MVP
    const QString kv = QString("%1=%2").arg(key.left(64), value.left(256));
    if (g_context.isEmpty()) {
        g_context = kv;
    } else {
        g_context = g_context.left(1024) + ";" + kv;
    }
}

void CrashHandler::triggerCrashForTest()
{
    appendLine(QString("[TEST] triggerCrashForTest called. lastAction=%1 context=%2")
                   .arg(g_lastAction)
                   .arg(g_context));
    // Intentional crash (Access Violation)
    volatile int* p = nullptr;
    *p = 123;
}

QString CrashHandler::crashLogPath()
{
    return crashLogFilePath();
}

QString CrashHandler::dumpsDirPath()
{
    return dumpsDir();
}


