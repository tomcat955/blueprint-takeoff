#ifndef MODELERRUNNER_H
#define MODELERRUNNER_H

#include <QString>
#include <QDir>

/**
 * @brief Runs the external modeler.exe process and captures results.
 * 
 * ModelerRunner executes modeler.exe as a subprocess, captures stdout/stderr,
 * and returns structured results including exit code and output paths.
 */
class ModelerRunner
{
public:
    /**
     * @brief Result of running the modeler.
     */
    struct RunResult {
        bool success = false;           // true if process exited with code 0
        int exitCode = -1;              // Process exit code
        QString logPath;                // Path to modeler.log
        QString reportPath;             // Path to report.json (if exists)
        QString artifactsDir;           // Path to artifacts directory
        QString errorMessage;           // Error description if failed
        
        RunResult() = default;
    };

    /**
     * @brief Run modeler.exe with the specified buildspec.
     * 
     * Executes: modeler.exe build --in "<buildspecPath>" --out "<artifactsTmpPath>"
     * 
     * @param modelerExePath Path to modeler.exe (can be just "modeler.exe" if in PATH)
     * @param buildspecPath Path to buildspec.json
     * @param artifactsTmpPath Path to artifacts_tmp directory (where modeler writes)
     * @param logPath Path where modeler.log will be written
     * @return RunResult with execution details
     */
    static RunResult run(const QString& modelerExePath,
                         const QString& buildspecPath,
                         const QString& artifactsTmpPath,
                         const QString& logPath);

    /**
     * @brief Find modeler.exe in common locations.
     * 
     * Searches:
     * - Current directory
     * - Same directory as the application
     * - PATH environment variable
     * 
     * @return Path to modeler.exe, or empty if not found
     */
    static QString findModelerExe();

private:
    /**
     * @brief Execute process using QProcess (cross-platform).
     */
    static RunResult executeProcess(const QString& exePath,
                                    const QStringList& arguments,
                                    const QString& workingDir,
                                    const QString& logPath);
};

#endif // MODELERRUNNER_H

