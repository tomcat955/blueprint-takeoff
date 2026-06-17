#ifndef STATICANALYSISRUNNER_H
#define STATICANALYSISRUNNER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QProcess>

class TestReporter;

/**
 * @brief Represents a single static analysis finding.
 */
struct AnalysisFinding {
    QString file;
    int line;
    int column;
    QString severity;   // "warning", "error", "note"
    QString category;   // e.g., "bugprone-use-after-move"
    QString message;
    QString context;    // Source line if available
    
    bool isThreadSafety() const {
        return category.contains("thread") || 
               category.contains("mutex") ||
               category.contains("race") ||
               category.contains("deadlock") ||
               category.contains("concurrency");
    }
    
    bool isCritical() const {
        return severity == "error" || 
               category.contains("use-after") ||
               category.contains("null-dereference") ||
               category.contains("memory-leak");
    }
};

/**
 * @brief Static analysis runner with clang-tidy integration.
 * 
 * Runs clang-tidy on source files and parses output for:
 * - Thread safety issues
 * - Memory bugs
 * - Undefined behavior
 * - Common bug patterns
 * 
 * WHY: Catches issues that runtime tests might miss.
 */
class StaticAnalysisRunner : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Configuration for static analysis.
     */
    struct Config {
        QString clangTidyPath;                 // Path to clang-tidy executable
        QString compileCommandsPath;           // Path to compile_commands.json
        QStringList extraArgs;                 // Extra clang-tidy arguments
        bool threadSafetyOnly;                 // Only report thread safety issues
        int maxFindings;                       // Cap findings to avoid flooding
        
        Config() 
            : clangTidyPath("clang-tidy")
            , threadSafetyOnly(false)
            , maxFindings(500)
        {}
    };

    explicit StaticAnalysisRunner(TestReporter* reporter, QObject* parent = nullptr);
    ~StaticAnalysisRunner();

    /**
     * @brief Run static analysis on all source files.
     * @param sourceDir Root source directory
     * @param config Analysis configuration
     */
    void runAnalysis(const QString& sourceDir, const Config& config = Config());

    /**
     * @brief Run analysis on specific files.
     */
    void runAnalysisOnFiles(const QStringList& files, const Config& config = Config());

    /**
     * @brief Check if clang-tidy is available.
     */
    bool isClangTidyAvailable(const QString& path = "clang-tidy");

    /**
     * @brief Get findings from last run.
     */
    const QVector<AnalysisFinding>& findings() const { return m_findings; }
    
    /**
     * @brief Get thread-safety specific findings.
     */
    QVector<AnalysisFinding> threadSafetyFindings() const;

signals:
    void analysisProgress(int filesProcessed, int totalFiles);
    void analysisComplete(int totalFindings, int criticalFindings);

private:
    /**
     * @brief Find all C++ source files in directory.
     */
    QStringList findSourceFiles(const QString& dir);

    /**
     * @brief Run clang-tidy on a single file.
     */
    QVector<AnalysisFinding> analyzeFile(const QString& file, const Config& config);

    /**
     * @brief Parse clang-tidy output.
     */
    QVector<AnalysisFinding> parseClangTidyOutput(const QString& output);

    /**
     * @brief Build clang-tidy arguments.
     */
    QStringList buildClangTidyArgs(const QString& file, const Config& config);

    /**
     * @brief Perform built-in pattern checks (no clang-tidy needed).
     */
    QVector<AnalysisFinding> runBuiltInChecks(const QString& file);

    /**
     * @brief Check for common thread-safety patterns.
     */
    QVector<AnalysisFinding> checkThreadSafetyPatterns(const QString& file, const QString& content);

    /**
     * @brief Check for signal/slot race patterns.
     */
    QVector<AnalysisFinding> checkSignalSlotPatterns(const QString& file, const QString& content);

    TestReporter* m_reporter;
    QVector<AnalysisFinding> m_findings;
    bool m_clangTidyAvailable;
};

#endif // STATICANALYSISRUNNER_H

