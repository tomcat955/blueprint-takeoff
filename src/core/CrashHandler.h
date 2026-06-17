#pragma once

#include <QString>

/**
 * CrashHandler
 *
 * Always-on crash logging + (Windows) unhandled exception minidumps.
 *
 * Outputs (under QStandardPaths::AppDataLocation):
 *  - logs/crash.log
 *  - dumps/crash_YYYYMMDD_HHMMSS_PID.dmp
 */
class CrashHandler
{
public:
    static void install();

    // Breadcrumbs (best-effort, thread-safe)
    static void setLastAction(const QString& action);
    static void setContext(const QString& key, const QString& value);

    // Dev-only trigger for verifying crash dump path
    static void triggerCrashForTest();

    // Helpers for UI to show user where logs are
    static QString crashLogPath();
    static QString dumpsDirPath();
};












