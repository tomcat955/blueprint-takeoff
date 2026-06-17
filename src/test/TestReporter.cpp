#include "TestReporter.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDir>
#include <QFileInfo>
#include <QDebug>

#include <cstdio>

// ============================================================================
// TestReporter Implementation
// ============================================================================

TestReporter::TestReporter()
    : m_verbose(false)
    , m_expectedTests(0)
    , m_sessionActive(false)
    , m_passCount(0)
    , m_failCount(0)
    , m_warnCount(0)
    , m_criticalCount(0)
    , m_consoleFile(nullptr)
    , m_consoleStream(nullptr)
{
}

TestReporter::~TestReporter()
{
    if (m_sessionActive) {
        end();
    }
    
    if (m_consoleStream) {
        delete m_consoleStream;
    }
    if (m_consoleFile) {
        m_consoleFile->close();
        delete m_consoleFile;
    }
}

void TestReporter::setOutputPaths(const QString& jsonPath, 
                                   const QString& consolePath, 
                                   const QString& htmlPath)
{
    m_jsonPath = jsonPath;
    m_consolePath = consolePath;
    m_htmlPath = htmlPath;
    
    // Ensure output directories exist
    for (const QString& path : {jsonPath, consolePath, htmlPath}) {
        if (!path.isEmpty()) {
            QDir().mkpath(QFileInfo(path).absolutePath());
        }
    }
}

void TestReporter::setProgressCallback(ProgressCallback callback)
{
    m_progressCallback = callback;
}

void TestReporter::begin(const QString& sessionName, int expectedTests)
{
    QMutexLocker locker(&m_mutex);
    
    m_sessionName = sessionName;
    m_sessionStart = QDateTime::currentDateTime();
    m_expectedTests = expectedTests;
    m_sessionActive = true;
    
    m_results.clear();
    m_passCount = 0;
    m_failCount = 0;
    m_warnCount = 0;
    m_criticalCount = 0;
    m_timers.clear();
    
    // Open console log file
    if (!m_consolePath.isEmpty()) {
        m_consoleFile = new QFile(m_consolePath);
        if (m_consoleFile->open(QIODevice::WriteOnly | QIODevice::Text)) {
            m_consoleStream = new QTextStream(m_consoleFile);
        }
    }
    
    // Print header
    QString header = QString(
        "\n"
        "╔══════════════════════════════════════════════════════════════════════╗\n"
        "║           SUPER DEBUGGER CRASH TEST HANDLER 9000                     ║\n"
        "╠══════════════════════════════════════════════════════════════════════╣\n"
        "║  Session: %-58s ║\n"
        "║  Started: %-58s ║\n"
        "║  Expected Tests: %-51d ║\n"
        "╚══════════════════════════════════════════════════════════════════════╝\n\n"
    ).arg(sessionName.left(58))
     .arg(m_sessionStart.toString("yyyy-MM-dd HH:mm:ss").left(58))
     .arg(expectedTests);
    
    fprintf(stdout, "%s", header.toUtf8().constData());
    fflush(stdout);
    
    if (m_consoleStream) {
        *m_consoleStream << header;
        m_consoleStream->flush();
    }
}

void TestReporter::end()
{
    QMutexLocker locker(&m_mutex);
    
    if (!m_sessionActive) {
        return;
    }
    
    m_sessionEnd = QDateTime::currentDateTime();
    m_sessionActive = false;
    
    locker.unlock();
    
    // Write reports
    writeJsonReport();
    writeHtmlDashboard();
    
    // Print summary
    QString summary = summaryText();
    fprintf(stdout, "%s", summary.toUtf8().constData());
    fflush(stdout);
    
    if (m_consoleStream) {
        *m_consoleStream << summary;
        m_consoleStream->flush();
        delete m_consoleStream;
        m_consoleStream = nullptr;
    }
    
    if (m_consoleFile) {
        m_consoleFile->close();
        delete m_consoleFile;
        m_consoleFile = nullptr;
    }
}

void TestReporter::recordResult(const TestResult& result)
{
    QMutexLocker locker(&m_mutex);
    
    m_results.append(result);
    
    switch (result.severity) {
        case TestSeverity::PASS:
            m_passCount++;
            break;
        case TestSeverity::FAIL:
            m_failCount++;
            break;
        case TestSeverity::WARN:
            m_warnCount++;
            break;
        case TestSeverity::CRITICAL:
            m_criticalCount++;
            break;
        default:
            break;
    }
    
    int currentTest = m_results.size();
    
    locker.unlock();
    
    // Write to console
    writeConsole(result);
    
    // Progress callback
    if (m_progressCallback) {
        m_progressCallback(currentTest, m_expectedTests, 
                          result.category, result.message);
    }
}

void TestReporter::pass(const QString& category, const QString& testName,
                         const QString& message, qint64 durationMs)
{
    TestResult result;
    result.category = category;
    result.testName = testName;
    result.severity = TestSeverity::PASS;
    result.message = message;
    result.durationMs = durationMs;
    recordResult(result);
}

void TestReporter::fail(const QString& category, const QString& testName,
                         const QString& message, const QString& details)
{
    TestResult result;
    result.category = category;
    result.testName = testName;
    result.severity = TestSeverity::FAIL;
    result.message = message;
    result.details = details;
    recordResult(result);
}

void TestReporter::warn(const QString& category, const QString& testName,
                         const QString& message, const QString& details)
{
    TestResult result;
    result.category = category;
    result.testName = testName;
    result.severity = TestSeverity::WARN;
    result.message = message;
    result.details = details;
    recordResult(result);
}

void TestReporter::critical(const QString& category, const QString& testName,
                             const QString& message, const QString& details)
{
    TestResult result;
    result.category = category;
    result.testName = testName;
    result.severity = TestSeverity::CRITICAL;
    result.message = message;
    result.details = details;
    recordResult(result);
}

void TestReporter::info(const QString& category, const QString& message)
{
    TestResult result;
    result.category = category;
    result.testName = "";
    result.severity = TestSeverity::INFO;
    result.message = message;
    recordResult(result);
}

void TestReporter::startTimer(const QString& testName)
{
    QMutexLocker locker(&m_mutex);
    m_timers[testName].start();
}

qint64 TestReporter::stopTimer(const QString& testName)
{
    QMutexLocker locker(&m_mutex);
    if (m_timers.contains(testName)) {
        return m_timers[testName].elapsed();
    }
    return 0;
}

QString TestReporter::summaryText() const
{
    QMutexLocker locker(&m_mutex);
    
    qint64 durationMs = m_sessionStart.msecsTo(m_sessionEnd);
    double durationSec = durationMs / 1000.0;
    
    QString status = overallPassed() ? "PASSED" : "FAILED";
    QString statusLine = overallPassed() 
        ? "║                        *** ALL TESTS PASSED ***                      ║"
        : "║                        !!! TESTS FAILED !!!                          ║";
    
    return QString(
        "\n"
        "╔══════════════════════════════════════════════════════════════════════╗\n"
        "║                         TEST SUMMARY                                 ║\n"
        "╠══════════════════════════════════════════════════════════════════════╣\n"
        "%1\n"
        "╠══════════════════════════════════════════════════════════════════════╣\n"
        "║  PASS:     %-59d ║\n"
        "║  FAIL:     %-59d ║\n"
        "║  WARN:     %-59d ║\n"
        "║  CRITICAL: %-59d ║\n"
        "║  ─────────────────────────────────────────────────────────────────── ║\n"
        "║  Total:    %-59d ║\n"
        "║  Duration: %-55.2f sec ║\n"
        "╠══════════════════════════════════════════════════════════════════════╣\n"
        "║  Reports written to:                                                 ║\n"
        "║    JSON:      %-56s ║\n"
        "║    Console:   %-56s ║\n"
        "║    Dashboard: %-56s ║\n"
        "╚══════════════════════════════════════════════════════════════════════╝\n\n"
    ).arg(statusLine)
     .arg(m_passCount)
     .arg(m_failCount)
     .arg(m_warnCount)
     .arg(m_criticalCount)
     .arg(m_results.size())
     .arg(durationSec)
     .arg(m_jsonPath.left(56))
     .arg(m_consolePath.left(56))
     .arg(m_htmlPath.left(56));
}

void TestReporter::writeConsole(const TestResult& result)
{
    QString severityStr = severityToString(result.severity);
    QString prefix;
    
    switch (result.severity) {
        case TestSeverity::PASS:
            prefix = "\033[32m[PASS]\033[0m";  // Green
            break;
        case TestSeverity::FAIL:
            prefix = "\033[31m[FAIL]\033[0m";  // Red
            break;
        case TestSeverity::WARN:
            prefix = "\033[33m[WARN]\033[0m";  // Yellow
            break;
        case TestSeverity::CRITICAL:
            prefix = "\033[35m[CRIT]\033[0m";  // Magenta
            break;
        case TestSeverity::INFO:
            prefix = "\033[36m[INFO]\033[0m";  // Cyan
            break;
    }
    
    QString line;
    if (result.testName.isEmpty()) {
        line = QString("%1 [%2] %3")
            .arg(prefix)
            .arg(result.category)
            .arg(result.message);
    } else {
        line = QString("%1 [%2] %3: %4")
            .arg(prefix)
            .arg(result.category)
            .arg(result.testName)
            .arg(result.message);
    }
    
    if (result.durationMs > 0) {
        line += QString(" (%1ms)").arg(result.durationMs);
    }
    
    fprintf(stdout, "%s\n", line.toUtf8().constData());
    
    if (m_verbose && !result.details.isEmpty()) {
        fprintf(stdout, "       Details: %s\n", result.details.toUtf8().constData());
    }
    
    fflush(stdout);
    
    // Write to file (without ANSI codes)
    if (m_consoleStream) {
        QString plainLine;
        if (result.testName.isEmpty()) {
            plainLine = QString("[%1] [%2] %3")
                .arg(severityStr)
                .arg(result.category)
                .arg(result.message);
        } else {
            plainLine = QString("[%1] [%2] %3: %4")
                .arg(severityStr)
                .arg(result.category)
                .arg(result.testName)
                .arg(result.message);
        }
        
        if (result.durationMs > 0) {
            plainLine += QString(" (%1ms)").arg(result.durationMs);
        }
        
        *m_consoleStream << plainLine << "\n";
        
        if (!result.details.isEmpty()) {
            *m_consoleStream << "       Details: " << result.details << "\n";
        }
        
        m_consoleStream->flush();
    }
}

void TestReporter::writeJsonReport()
{
    if (m_jsonPath.isEmpty()) {
        return;
    }
    
    QMutexLocker locker(&m_mutex);
    
    QJsonObject root;
    root["session_name"] = m_sessionName;
    root["start_time"] = m_sessionStart.toString(Qt::ISODate);
    root["end_time"] = m_sessionEnd.toString(Qt::ISODate);
    root["duration_ms"] = m_sessionStart.msecsTo(m_sessionEnd);
    root["overall_passed"] = overallPassed();
    
    QJsonObject summary;
    summary["pass"] = m_passCount;
    summary["fail"] = m_failCount;
    summary["warn"] = m_warnCount;
    summary["critical"] = m_criticalCount;
    summary["total"] = m_results.size();
    root["summary"] = summary;
    
    QJsonArray resultsArray;
    for (const TestResult& result : m_results) {
        QJsonObject obj;
        obj["category"] = result.category;
        obj["test_name"] = result.testName;
        obj["severity"] = severityToString(result.severity);
        obj["message"] = result.message;
        obj["details"] = result.details;
        obj["duration_ms"] = result.durationMs;
        obj["timestamp"] = result.timestamp.toString(Qt::ISODate);
        
        if (!result.metrics.isEmpty()) {
            QJsonObject metricsObj;
            for (auto it = result.metrics.begin(); it != result.metrics.end(); ++it) {
                metricsObj[it.key()] = QJsonValue::fromVariant(it.value());
            }
            obj["metrics"] = metricsObj;
        }
        
        resultsArray.append(obj);
    }
    root["results"] = resultsArray;
    
    locker.unlock();
    
    QFile file(m_jsonPath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QJsonDocument doc(root);
        file.write(doc.toJson(QJsonDocument::Indented));
        file.close();
    }
}

void TestReporter::writeHtmlDashboard()
{
    if (m_htmlPath.isEmpty()) {
        return;
    }
    
    QMutexLocker locker(&m_mutex);
    
    qint64 durationMs = m_sessionStart.msecsTo(m_sessionEnd);
    double durationSec = durationMs / 1000.0;
    
    QString html = R"(<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Super Debugger 9000 - Test Dashboard</title>
    <style>
        :root {
            --bg-primary: #0d1117;
            --bg-secondary: #161b22;
            --bg-tertiary: #21262d;
            --text-primary: #c9d1d9;
            --text-secondary: #8b949e;
            --accent-green: #3fb950;
            --accent-red: #f85149;
            --accent-yellow: #d29922;
            --accent-purple: #a371f7;
            --accent-cyan: #58a6ff;
            --border: #30363d;
        }
        
        * { box-sizing: border-box; margin: 0; padding: 0; }
        
        body {
            font-family: 'Segoe UI', -apple-system, BlinkMacSystemFont, sans-serif;
            background: var(--bg-primary);
            color: var(--text-primary);
            line-height: 1.6;
            padding: 2rem;
        }
        
        .container { max-width: 1400px; margin: 0 auto; }
        
        header {
            text-align: center;
            padding: 2rem;
            background: linear-gradient(135deg, var(--bg-secondary), var(--bg-tertiary));
            border: 1px solid var(--border);
            border-radius: 12px;
            margin-bottom: 2rem;
        }
        
        h1 {
            font-size: 2.5rem;
            background: linear-gradient(90deg, var(--accent-cyan), var(--accent-purple));
            -webkit-background-clip: text;
            -webkit-text-fill-color: transparent;
            background-clip: text;
            margin-bottom: 0.5rem;
        }
        
        .subtitle { color: var(--text-secondary); font-size: 1.1rem; }
        
        .status-badge {
            display: inline-block;
            padding: 0.5rem 1.5rem;
            border-radius: 20px;
            font-weight: bold;
            font-size: 1.2rem;
            margin-top: 1rem;
        }
        
        .status-pass { background: var(--accent-green); color: #000; }
        .status-fail { background: var(--accent-red); color: #fff; }
        
        .stats-grid {
            display: grid;
            grid-template-columns: repeat(auto-fit, minmax(200px, 1fr));
            gap: 1rem;
            margin-bottom: 2rem;
        }
        
        .stat-card {
            background: var(--bg-secondary);
            border: 1px solid var(--border);
            border-radius: 8px;
            padding: 1.5rem;
            text-align: center;
        }
        
        .stat-value {
            font-size: 2.5rem;
            font-weight: bold;
            line-height: 1;
        }
        
        .stat-label {
            color: var(--text-secondary);
            margin-top: 0.5rem;
            text-transform: uppercase;
            font-size: 0.8rem;
            letter-spacing: 1px;
        }
        
        .stat-pass .stat-value { color: var(--accent-green); }
        .stat-fail .stat-value { color: var(--accent-red); }
        .stat-warn .stat-value { color: var(--accent-yellow); }
        .stat-crit .stat-value { color: var(--accent-purple); }
        
        .results-section {
            background: var(--bg-secondary);
            border: 1px solid var(--border);
            border-radius: 8px;
            overflow: hidden;
        }
        
        .results-header {
            padding: 1rem 1.5rem;
            background: var(--bg-tertiary);
            border-bottom: 1px solid var(--border);
            font-weight: bold;
        }
        
        .result-row {
            display: grid;
            grid-template-columns: 80px 120px 1fr 80px;
            gap: 1rem;
            padding: 0.75rem 1.5rem;
            border-bottom: 1px solid var(--border);
            align-items: center;
        }
        
        .result-row:last-child { border-bottom: none; }
        .result-row:hover { background: var(--bg-tertiary); }
        
        .severity {
            padding: 0.25rem 0.5rem;
            border-radius: 4px;
            font-size: 0.75rem;
            font-weight: bold;
            text-align: center;
        }
        
        .severity-pass { background: var(--accent-green); color: #000; }
        .severity-fail { background: var(--accent-red); color: #fff; }
        .severity-warn { background: var(--accent-yellow); color: #000; }
        .severity-critical { background: var(--accent-purple); color: #fff; }
        .severity-info { background: var(--accent-cyan); color: #000; }
        
        .category {
            color: var(--text-secondary);
            font-family: monospace;
            font-size: 0.9rem;
        }
        
        .message { color: var(--text-primary); }
        .duration { color: var(--text-secondary); font-size: 0.85rem; text-align: right; }
        
        .filter-bar {
            display: flex;
            gap: 0.5rem;
            margin-bottom: 1rem;
            flex-wrap: wrap;
        }
        
        .filter-btn {
            padding: 0.5rem 1rem;
            background: var(--bg-tertiary);
            border: 1px solid var(--border);
            border-radius: 4px;
            color: var(--text-primary);
            cursor: pointer;
            transition: all 0.2s;
        }
        
        .filter-btn:hover, .filter-btn.active {
            background: var(--accent-cyan);
            color: #000;
            border-color: var(--accent-cyan);
        }
        
        footer {
            text-align: center;
            padding: 2rem;
            color: var(--text-secondary);
            font-size: 0.9rem;
        }
    </style>
</head>
<body>
    <div class="container">
        <header>
            <h1>Super Debugger Crash Test Handler 9000</h1>
            <p class="subtitle">)";
    
    html += escapeHtml(m_sessionName) + R"(</p>
            <div class="status-badge )";
    html += overallPassed() ? "status-pass\">ALL TESTS PASSED" : "status-fail\">TESTS FAILED";
    html += R"(</div>
        </header>
        
        <div class="stats-grid">
            <div class="stat-card stat-pass">
                <div class="stat-value">)" + QString::number(m_passCount) + R"(</div>
                <div class="stat-label">Passed</div>
            </div>
            <div class="stat-card stat-fail">
                <div class="stat-value">)" + QString::number(m_failCount) + R"(</div>
                <div class="stat-label">Failed</div>
            </div>
            <div class="stat-card stat-warn">
                <div class="stat-value">)" + QString::number(m_warnCount) + R"(</div>
                <div class="stat-label">Warnings</div>
            </div>
            <div class="stat-card stat-crit">
                <div class="stat-value">)" + QString::number(m_criticalCount) + R"(</div>
                <div class="stat-label">Critical</div>
            </div>
            <div class="stat-card">
                <div class="stat-value">)" + QString::number(durationSec, 'f', 1) + R"(s</div>
                <div class="stat-label">Duration</div>
            </div>
        </div>
        
        <div class="filter-bar">
)HTML";
    
    // Generate filter buttons (avoiding raw string delimiter issues)
    html += "            <button class=\"filter-btn active\" onclick=\"filterResults('all')\">All</button>\n";
    html += "            <button class=\"filter-btn\" onclick=\"filterResults('pass')\">Pass</button>\n";
    html += "            <button class=\"filter-btn\" onclick=\"filterResults('fail')\">Fail</button>\n";
    html += "            <button class=\"filter-btn\" onclick=\"filterResults('warn')\">Warn</button>\n";
    html += "            <button class=\"filter-btn\" onclick=\"filterResults('critical')\">Critical</button>\n";
    
    html += R"HTML(        </div>
        
        <div class="results-section">
            <div class="results-header">Test Results</div>
)HTML";

    // Add result rows
    for (const TestResult& result : m_results) {
        QString severityClass = "severity-" + severityToString(result.severity).toLower();
        QString severityText = severityToString(result.severity).toUpper();
        QString displayName = result.testName.isEmpty() 
            ? result.message 
            : result.testName + ": " + result.message;
        QString durationText = result.durationMs > 0 
            ? QString::number(result.durationMs) + "ms" 
            : "";
        
        html += QString(
            "            <div class=\"result-row\" data-severity=\"%1\">\n"
            "                <span class=\"severity %2\">%3</span>\n"
            "                <span class=\"category\">%4</span>\n"
            "                <span class=\"message\">%5</span>\n"
            "                <span class=\"duration\">%6</span>\n"
            "            </div>\n"
        ).arg(severityToString(result.severity).toLower())
         .arg(severityClass)
         .arg(severityText)
         .arg(escapeHtml(result.category))
         .arg(escapeHtml(displayName))
         .arg(durationText);
    }
    
    html += R"(        </div>
        
        <footer>
            <p>Generated: )" + m_sessionEnd.toString("yyyy-MM-dd HH:mm:ss") + R"(</p>
            <p>Super Debugger Crash Test Handler 9000 - Blueprint Takeoff</p>
        </footer>
    </div>
    
    <script>
        function filterResults(severity) {
            document.querySelectorAll('.filter-btn').forEach(btn => btn.classList.remove('active'));
            event.target.classList.add('active');
            
            document.querySelectorAll('.result-row').forEach(row => {
                if (severity === 'all' || row.dataset.severity === severity) {
                    row.style.display = 'grid';
                } else {
                    row.style.display = 'none';
                }
            });
        }
    </script>
</body>
</html>
)";
    
    locker.unlock();
    
    QFile file(m_htmlPath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write(html.toUtf8());
        file.close();
    }
}

QString TestReporter::severityToString(TestSeverity severity) const
{
    switch (severity) {
        case TestSeverity::INFO:     return "info";
        case TestSeverity::PASS:     return "pass";
        case TestSeverity::WARN:     return "warn";
        case TestSeverity::FAIL:     return "fail";
        case TestSeverity::CRITICAL: return "critical";
    }
    return "unknown";
}

QString TestReporter::severityToColor(TestSeverity severity) const
{
    switch (severity) {
        case TestSeverity::INFO:     return "#58a6ff";
        case TestSeverity::PASS:     return "#3fb950";
        case TestSeverity::WARN:     return "#d29922";
        case TestSeverity::FAIL:     return "#f85149";
        case TestSeverity::CRITICAL: return "#a371f7";
    }
    return "#8b949e";
}

QString TestReporter::escapeHtml(const QString& text) const
{
    QString escaped = text;
    escaped.replace("&", "&amp;");
    escaped.replace("<", "&lt;");
    escaped.replace(">", "&gt;");
    escaped.replace("\"", "&quot;");
    escaped.replace("'", "&#39;");
    return escaped;
}

