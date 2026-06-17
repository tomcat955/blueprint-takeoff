#include "StaticAnalysisRunner.h"
#include "TestReporter.h"
#include "../core/CrashHandler.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QProcess>
#include <QDebug>

// ============================================================================
// StaticAnalysisRunner Implementation
// ============================================================================

StaticAnalysisRunner::StaticAnalysisRunner(TestReporter* reporter, QObject* parent)
    : QObject(parent)
    , m_reporter(reporter)
    , m_clangTidyAvailable(false)
{
}

StaticAnalysisRunner::~StaticAnalysisRunner()
{
}

bool StaticAnalysisRunner::isClangTidyAvailable(const QString& path)
{
    QProcess process;
    process.start(path, {"--version"});
    
    if (!process.waitForFinished(5000)) {
        return false;
    }
    
    return process.exitCode() == 0;
}

void StaticAnalysisRunner::runAnalysis(const QString& sourceDir, const Config& config)
{
    CrashHandler::setLastAction("StaticAnalysisRunner::runAnalysis");
    
    m_findings.clear();
    m_clangTidyAvailable = isClangTidyAvailable(config.clangTidyPath);
    
    m_reporter->info("static", QString("Starting static analysis on: %1").arg(sourceDir));
    m_reporter->info("static", QString("clang-tidy available: %1")
        .arg(m_clangTidyAvailable ? "yes" : "no (using built-in checks only)"));
    
    QStringList sourceFiles = findSourceFiles(sourceDir);
    m_reporter->info("static", QString("Found %1 source files").arg(sourceFiles.size()));
    
    if (sourceFiles.isEmpty()) {
        m_reporter->warn("static", "analysis", "No source files found");
        return;
    }
    
    runAnalysisOnFiles(sourceFiles, config);
}

void StaticAnalysisRunner::runAnalysisOnFiles(const QStringList& files, const Config& config)
{
    m_reporter->startTimer("static_analysis");
    
    int filesProcessed = 0;
    int totalFiles = files.size();
    int totalFindings = 0;
    int criticalFindings = 0;
    
    for (const QString& file : files) {
        if (m_findings.size() >= config.maxFindings) {
            m_reporter->warn("static", "analysis", 
                QString("Stopping - reached max findings limit (%1)").arg(config.maxFindings));
            break;
        }
        
        QVector<AnalysisFinding> fileFindings;
        
        // Run clang-tidy if available
        if (m_clangTidyAvailable) {
            fileFindings = analyzeFile(file, config);
        }
        
        // Always run built-in checks (they're fast and don't need clang-tidy)
        fileFindings.append(runBuiltInChecks(file));
        
        // Filter if thread-safety only
        if (config.threadSafetyOnly) {
            QVector<AnalysisFinding> filtered;
            for (const auto& f : fileFindings) {
                if (f.isThreadSafety()) {
                    filtered.append(f);
                }
            }
            fileFindings = filtered;
        }
        
        // Count criticals
        for (const auto& f : fileFindings) {
            if (f.isCritical()) {
                criticalFindings++;
            }
        }
        
        m_findings.append(fileFindings);
        totalFindings += fileFindings.size();
        
        filesProcessed++;
        
        if (filesProcessed % 10 == 0) {
            emit analysisProgress(filesProcessed, totalFiles);
        }
    }
    
    qint64 elapsed = m_reporter->stopTimer("static_analysis");
    
    // Report findings
    if (criticalFindings > 0) {
        m_reporter->critical("static", "summary",
            QString("Found %1 issues (%2 critical) in %3 files")
                .arg(totalFindings).arg(criticalFindings).arg(filesProcessed));
    } else if (totalFindings > 0) {
        m_reporter->warn("static", "summary",
            QString("Found %1 issues in %2 files").arg(totalFindings).arg(filesProcessed));
    } else {
        m_reporter->pass("static", "summary",
            QString("No issues found in %1 files").arg(filesProcessed), elapsed);
    }
    
    // Report thread-safety findings specifically
    auto threadFindings = threadSafetyFindings();
    if (!threadFindings.isEmpty()) {
        m_reporter->warn("static", "thread_safety",
            QString("Found %1 potential thread-safety issues").arg(threadFindings.size()));
        
        // Log first few
        int shown = 0;
        for (const auto& f : threadFindings) {
            if (shown++ >= 5) break;
            m_reporter->info("static", 
                QString("  %1:%2 - %3").arg(f.file).arg(f.line).arg(f.message));
        }
        if (threadFindings.size() > 5) {
            m_reporter->info("static", QString("  ... and %1 more").arg(threadFindings.size() - 5));
        }
    }
    
    emit analysisComplete(totalFindings, criticalFindings);
}

QStringList StaticAnalysisRunner::findSourceFiles(const QString& dir)
{
    QStringList files;
    QStringList filters = {"*.cpp", "*.h", "*.hpp", "*.cxx"};
    
    QDirIterator it(dir, filters, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QString path = it.next();
        
        // Skip build directories and generated files
        if (path.contains("/build/") || path.contains("\\build\\") ||
            path.contains("_autogen") || path.contains("moc_") ||
            path.contains("ui_")) {
            continue;
        }
        
        files.append(path);
    }
    
    return files;
}

QVector<AnalysisFinding> StaticAnalysisRunner::analyzeFile(const QString& file, const Config& config)
{
    QProcess process;
    QStringList args = buildClangTidyArgs(file, config);
    
    process.start(config.clangTidyPath, args);
    
    if (!process.waitForFinished(60000)) {  // 60 second timeout per file
        AnalysisFinding timeout;
        timeout.file = file;
        timeout.severity = "warning";
        timeout.category = "analysis-timeout";
        timeout.message = "clang-tidy timed out on this file";
        return {timeout};
    }
    
    QString output = process.readAllStandardOutput() + process.readAllStandardError();
    return parseClangTidyOutput(output);
}

QStringList StaticAnalysisRunner::buildClangTidyArgs(const QString& file, const Config& config)
{
    QStringList args;
    
    // Checks to run
    args << "-checks="
            "bugprone-*,"
            "clang-analyzer-*,"
            "concurrency-*,"
            "cppcoreguidelines-*,"
            "misc-*,"
            "modernize-*,"
            "performance-*,"
            "readability-*,"
            "-modernize-use-trailing-return-type,"  // Noisy
            "-readability-magic-numbers,"            // Noisy
            "-cppcoreguidelines-avoid-magic-numbers";
    
    // Add compile commands if available
    if (!config.compileCommandsPath.isEmpty()) {
        args << "-p" << config.compileCommandsPath;
    }
    
    // Extra args
    args << config.extraArgs;
    
    // The file to analyze
    args << file;
    
    return args;
}

QVector<AnalysisFinding> StaticAnalysisRunner::parseClangTidyOutput(const QString& output)
{
    QVector<AnalysisFinding> findings;
    
    // Parse clang-tidy output format:
    // file:line:column: severity: message [category]
    QRegularExpression re(
        R"(^(.+?):(\d+):(\d+):\s*(warning|error|note):\s*(.+?)\s*\[(.+?)\])",
        QRegularExpression::MultilineOption
    );
    
    QRegularExpressionMatchIterator it = re.globalMatch(output);
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        
        AnalysisFinding finding;
        finding.file = match.captured(1);
        finding.line = match.captured(2).toInt();
        finding.column = match.captured(3).toInt();
        finding.severity = match.captured(4);
        finding.message = match.captured(5);
        finding.category = match.captured(6);
        
        findings.append(finding);
    }
    
    return findings;
}

QVector<AnalysisFinding> StaticAnalysisRunner::runBuiltInChecks(const QString& filePath)
{
    QVector<AnalysisFinding> findings;
    
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return findings;
    }
    
    QString content = file.readAll();
    file.close();
    
    // Run our custom pattern checks
    findings.append(checkThreadSafetyPatterns(filePath, content));
    findings.append(checkSignalSlotPatterns(filePath, content));
    
    return findings;
}

QVector<AnalysisFinding> StaticAnalysisRunner::checkThreadSafetyPatterns(
    const QString& file, const QString& content)
{
    QVector<AnalysisFinding> findings;
    QStringList lines = content.split('\n');
    
    for (int i = 0; i < lines.size(); ++i) {
        const QString& line = lines[i];
        int lineNum = i + 1;
        
        // Check for mutable static variables (potential race)
        if (line.contains(QRegularExpression(R"(\bstatic\s+(?!const\b)(?!constexpr\b)\w+\s+\w+\s*[=;])"))) {
            if (!line.contains("thread_local") && !line.contains("atomic")) {
                AnalysisFinding f;
                f.file = file;
                f.line = lineNum;
                f.severity = "warning";
                f.category = "thread-mutable-static";
                f.message = "Mutable static variable may cause data races";
                f.context = line.trimmed();
                findings.append(f);
            }
        }
        
        // Check for unguarded member access in lambdas captured by reference
        if (line.contains(QRegularExpression(R"(\[&\]|\[=,\s*&)"))) {
            if (line.contains("QtConcurrent::run") || line.contains("QThreadPool") ||
                line.contains("std::thread") || line.contains("std::async")) {
                AnalysisFinding f;
                f.file = file;
                f.line = lineNum;
                f.severity = "warning";
                f.category = "thread-capture-by-ref";
                f.message = "Lambda captures by reference in concurrent context - potential race";
                f.context = line.trimmed();
                findings.append(f);
            }
        }
        
        // Check for shared_ptr in signal handlers without mutex
        if (line.contains("QObject::connect") && line.contains("shared_ptr")) {
            AnalysisFinding f;
            f.file = file;
            f.line = lineNum;
            f.severity = "warning";
            f.category = "thread-shared-ptr-signal";
            f.message = "shared_ptr in signal handler - ensure thread-safe access";
            f.context = line.trimmed();
            findings.append(f);
        }
    }
    
    return findings;
}

QVector<AnalysisFinding> StaticAnalysisRunner::checkSignalSlotPatterns(
    const QString& file, const QString& content)
{
    QVector<AnalysisFinding> findings;
    QStringList lines = content.split('\n');
    
    for (int i = 0; i < lines.size(); ++i) {
        const QString& line = lines[i];
        int lineNum = i + 1;
        
        // Check for Qt::DirectConnection to slots that access GUI
        if (line.contains("Qt::DirectConnection")) {
            AnalysisFinding f;
            f.file = file;
            f.line = lineNum;
            f.severity = "warning";
            f.category = "qt-direct-connection";
            f.message = "Qt::DirectConnection may cause cross-thread issues if slot accesses GUI";
            f.context = line.trimmed();
            findings.append(f);
        }
        
        // Check for emit in non-main thread without queued connection
        if (line.contains("emit ") && 
            (content.contains("QRunnable") || content.contains("QThread") ||
             content.contains("QtConcurrent"))) {
            // Look back for connection type
            bool foundQueuedConnection = false;
            for (int j = qMax(0, i - 20); j < i; ++j) {
                if (lines[j].contains("Qt::QueuedConnection") ||
                    lines[j].contains("QMetaObject::invokeMethod")) {
                    foundQueuedConnection = true;
                    break;
                }
            }
            
            if (!foundQueuedConnection) {
                AnalysisFinding f;
                f.file = file;
                f.line = lineNum;
                f.severity = "warning";
                f.category = "qt-emit-thread";
                f.message = "emit in threaded context - verify connection is queued";
                f.context = line.trimmed();
                findings.append(f);
            }
        }
        
        // Check for QObject deletion in wrong thread
        if ((line.contains("delete ") || line.contains("deleteLater()")) &&
            (content.contains("QRunnable") || content.contains("run() override"))) {
            if (line.contains("this") || line.contains("m_")) {
                AnalysisFinding f;
                f.file = file;
                f.line = lineNum;
                f.severity = "warning";
                f.category = "qt-delete-thread";
                f.message = "QObject deletion in worker thread - use deleteLater() with QueuedConnection";
                f.context = line.trimmed();
                findings.append(f);
            }
        }
    }
    
    return findings;
}

QVector<AnalysisFinding> StaticAnalysisRunner::threadSafetyFindings() const
{
    QVector<AnalysisFinding> result;
    for (const auto& f : m_findings) {
        if (f.isThreadSafety()) {
            result.append(f);
        }
    }
    return result;
}









