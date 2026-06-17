#include "ModelerRunner.h"

#include <QProcess>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QDateTime>
#include <QTextStream>
#include <QStringConverter>
#include <QDebug>

#ifdef _WIN32
#include <windows.h>
#endif

ModelerRunner::RunResult ModelerRunner::run(const QString& modelerExePath,
                                            const QString& buildspecPath,
                                            const QString& artifactsTmpPath,
                                            const QString& logPath)
{
    RunResult result;
    result.logPath = logPath;
    result.artifactsDir = artifactsTmpPath;

    // Validate inputs
    QFileInfo buildspecInfo(buildspecPath);
    if (!buildspecInfo.exists()) {
        result.errorMessage = QString("Buildspec file not found: %1").arg(buildspecPath);
        qWarning() << "[ModelerRunner]" << result.errorMessage;
        return result;
    }

    // Ensure artifacts_tmp directory exists
    QDir artifactsDir(artifactsTmpPath);
    if (!artifactsDir.exists()) {
        if (!QDir().mkpath(artifactsTmpPath)) {
            result.errorMessage = QString("Failed to create artifacts directory: %1").arg(artifactsTmpPath);
            qWarning() << "[ModelerRunner]" << result.errorMessage;
            return result;
        }
    }

    // Build command arguments
    QStringList arguments;
    arguments << "build";
    arguments << "--in" << QDir::toNativeSeparators(buildspecPath);
    arguments << "--out" << QDir::toNativeSeparators(artifactsTmpPath);

    // Execute the process
    QString exePath = modelerExePath;
    if (exePath.isEmpty()) {
        exePath = findModelerExe();
        if (exePath.isEmpty()) {
            result.errorMessage = "modeler.exe not found. Please ensure it is in PATH or specify the path.";
            qWarning() << "[ModelerRunner]" << result.errorMessage;
            return result;
        }
    }

    // Use the directory containing buildspec as working directory
    QString workingDir = buildspecInfo.absolutePath();

    return executeProcess(exePath, arguments, workingDir, logPath);
}

QString ModelerRunner::findModelerExe()
{
    QStringList searchPaths;
    
    // Current directory
    searchPaths << QDir::currentPath();
    
    // Application directory
    QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        searchPaths << appDir;
    }
    
    // Check each path
    for (const QString& basePath : searchPaths) {
        QString exePath = QDir(basePath).absoluteFilePath("modeler.exe");
        if (QFileInfo::exists(exePath)) {
            qInfo() << "[ModelerRunner] Found modeler.exe at" << exePath;
            return exePath;
        }
    }
    
    // Check PATH (QProcess will handle this if we just use "modeler.exe")
    QProcess testProcess;
    testProcess.start("modeler.exe", {"--version"});
    if (testProcess.waitForFinished(2000) && testProcess.exitCode() == 0) {
        qInfo() << "[ModelerRunner] Found modeler.exe in PATH";
        return "modeler.exe";
    }
    
    return QString();
}

ModelerRunner::RunResult ModelerRunner::executeProcess(const QString& exePath,
                                                       const QStringList& arguments,
                                                       const QString& workingDir,
                                                       const QString& logPath)
{
    RunResult result;
    result.logPath = logPath;

    QProcess process;
    
    // Set working directory
    if (!workingDir.isEmpty()) {
        process.setWorkingDirectory(workingDir);
    }

    // Redirect output to log file
    QFile logFile(logPath);
    if (!logFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        result.errorMessage = QString("Failed to open log file for writing: %1").arg(logPath);
        qWarning() << "[ModelerRunner]" << result.errorMessage;
        return result;
    }

    QTextStream logStream(&logFile);
    logStream.setEncoding(QStringConverter::Utf8);
    
    // Write command header
    logStream << "=== Modeler Execution Log ===\n";
    logStream << "Command: " << exePath;
    for (const QString& arg : arguments) {
        logStream << " " << arg;
    }
    logStream << "\n";
    logStream << "Working Directory: " << workingDir << "\n";
    logStream << "Started: " << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n\n";
    logStream.flush();

    // Start the process
    qInfo() << "[ModelerRunner] Starting:" << exePath << arguments;
    process.start(exePath, arguments);

    if (!process.waitForStarted(5000)) {
        result.errorMessage = QString("Failed to start process: %1").arg(process.errorString());
        logStream << "ERROR: " << result.errorMessage << "\n";
        logFile.close();
        qWarning() << "[ModelerRunner]" << result.errorMessage;
        return result;
    }

    // Read output in real-time and write to log
    QByteArray stdoutData;
    QByteArray stderrData;
    
    while (process.waitForReadyRead(100)) {
        QByteArray newStdout = process.readAllStandardOutput();
        QByteArray newStderr = process.readAllStandardError();
        
        stdoutData.append(newStdout);
        stderrData.append(newStderr);
        
        // Write to log immediately
        if (!newStdout.isEmpty()) {
            logStream << QString::fromUtf8(newStdout);
            logStream.flush();
        }
        if (!newStderr.isEmpty()) {
            logStream << "STDERR: " << QString::fromUtf8(newStderr);
            logStream.flush();
        }
    }

    // Wait for process to finish (with timeout)
    const int timeoutMs = 300000;  // 5 minutes
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(5000);
        
        result.errorMessage = QString("Process timed out after %1 seconds").arg(timeoutMs / 1000);
        logStream << "\nERROR: " << result.errorMessage << "\n";
        logFile.close();
        qWarning() << "[ModelerRunner]" << result.errorMessage;
        return result;
    }

    // Capture any remaining output
    stdoutData.append(process.readAllStandardOutput());
    stderrData.append(process.readAllStandardError());
    
    if (!stdoutData.isEmpty()) {
        logStream << QString::fromUtf8(stdoutData);
    }
    if (!stderrData.isEmpty()) {
        logStream << "STDERR: " << QString::fromUtf8(stderrData);
    }

    // Write footer
    result.exitCode = process.exitCode();
    result.success = (result.exitCode == 0);
    
    logStream << "\n=== Process Finished ===\n";
    logStream << "Exit Code: " << result.exitCode << "\n";
    logStream << "Finished: " << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n";
    logFile.close();

    if (!result.success) {
        result.errorMessage = QString("Process exited with code %1").arg(result.exitCode);
        qWarning() << "[ModelerRunner]" << result.errorMessage;
    } else {
        qInfo() << "[ModelerRunner] Process completed successfully";
    }

    return result;
}

