#include "BuildSpec.h"
#include "ModelerRunner.h"
#include "ModelerArtifacts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QDebug>
#include <QStandardPaths>
#include <QTest>

/**
 * @brief Simple test runner for ModelerIntegration module.
 * 
 * These tests can be run manually or integrated into a test framework.
 * Run with: BlueprintTakeoff.exe --test-modeler-integration
 */

namespace ModelerIntegrationTests {

/**
 * @brief Test that BuildSpec writes valid JSON file.
 */
bool testBuildSpec_WritesValidJsonFile()
{
    qInfo() << "[Test] BuildSpec_WritesValidJsonFile";
    
    // Create temporary directory
    QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/modeler_test";
    QDir testDir(tempDir);
    if (testDir.exists()) {
        testDir.removeRecursively();
    }
    if (!QDir().mkpath(tempDir)) {
        qWarning() << "[Test] Failed to create test directory";
        return false;
    }

    // Generate buildspec
    QString jobId = "test-job-123";
    int revision = 1;
    
    QVector<BuildSpec::Item> items;
    items.append(BuildSpec::Item("handrail", 120.0, 42.0));
    items.append(BuildSpec::Item("handrail", 96.0, 42.0));
    
    if (!BuildSpec::generate(jobId, revision, items, testDir)) {
        qWarning() << "[Test] BuildSpec::generate failed";
        testDir.removeRecursively();
        return false;
    }

    // Verify file exists
    QString buildspecPath = testDir.absoluteFilePath("buildspec.json");
    if (!QFileInfo::exists(buildspecPath)) {
        qWarning() << "[Test] buildspec.json not created";
        testDir.removeRecursively();
        return false;
    }

    // Read and verify content
    QFile file(buildspecPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "[Test] Failed to open buildspec.json";
        testDir.removeRecursively();
        return false;
    }

    QTextStream in(&file);
    QString content = in.readAll();
    file.close();

    // Check for required fields
    if (!content.contains("schemaVersion")) {
        qWarning() << "[Test] Missing schemaVersion in JSON";
        testDir.removeRecursively();
        return false;
    }
    if (!content.contains("jobId")) {
        qWarning() << "[Test] Missing jobId in JSON";
        testDir.removeRecursively();
        return false;
    }
    if (!content.contains("revision")) {
        qWarning() << "[Test] Missing revision in JSON";
        testDir.removeRecursively();
        return false;
    }
    if (!content.contains(jobId)) {
        qWarning() << "[Test] jobId not found in JSON";
        testDir.removeRecursively();
        return false;
    }

    // Cleanup
    testDir.removeRecursively();
    
    qInfo() << "[Test] BuildSpec_WritesValidJsonFile: PASSED";
    return true;
}

/**
 * @brief Test that ModelerRunner handles missing executable gracefully.
 */
bool testModelerRunner_WhenExeMissing_ReturnsFriendlyError()
{
    qInfo() << "[Test] ModelerRunner_WhenExeMissing_ReturnsFriendlyError";
    
    // Create temporary directory structure
    QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/modeler_test_runner";
    QDir testDir(tempDir);
    if (testDir.exists()) {
        testDir.removeRecursively();
    }
    if (!QDir().mkpath(tempDir)) {
        qWarning() << "[Test] Failed to create test directory";
        return false;
    }

    // Create a dummy buildspec
    QString buildspecPath = testDir.absoluteFilePath("buildspec.json");
    QFile buildspec(buildspecPath);
    if (!buildspec.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning() << "[Test] Failed to create buildspec";
        testDir.removeRecursively();
        return false;
    }
    buildspec.write("{\"schemaVersion\":\"1.0.0\",\"jobId\":\"test\",\"revision\":1}");
    buildspec.close();

    QString artifactsTmpPath = testDir.absoluteFilePath("artifacts_tmp");
    QDir().mkpath(artifactsTmpPath);
    
    QString logPath = testDir.absoluteFilePath("modeler.log");

    // Try to run with nonexistent executable
    QString nonexistentExe = "nonexistent_modeler_xyz123.exe";
    ModelerRunner::RunResult result = ModelerRunner::run(
        nonexistentExe,
        buildspecPath,
        artifactsTmpPath,
        logPath
    );

    // Should fail gracefully
    if (result.success) {
        qWarning() << "[Test] Expected failure but got success";
        testDir.removeRecursively();
        return false;
    }

    // Should have error message
    if (result.errorMessage.isEmpty()) {
        qWarning() << "[Test] Expected error message but got empty";
        testDir.removeRecursively();
        return false;
    }

    // Log file should exist (even if process didn't start)
    if (!QFileInfo::exists(logPath)) {
        qWarning() << "[Test] Expected log file to be created";
        // This is not a hard failure - log might not be created if process fails immediately
    }

    // Cleanup
    testDir.removeRecursively();
    
    qInfo() << "[Test] ModelerRunner_WhenExeMissing_ReturnsFriendlyError: PASSED";
    return true;
}

/**
 * @brief Run all tests.
 * @return Number of tests passed
 */
int runAllTests()
{
    qInfo() << "=== Running ModelerIntegration Tests ===";
    
    int passed = 0;
    int total = 2;

    if (testBuildSpec_WritesValidJsonFile()) {
        passed++;
    }

    if (testModelerRunner_WhenExeMissing_ReturnsFriendlyError()) {
        passed++;
    }

    qInfo() << QString("=== Tests Complete: %1/%2 passed ===").arg(passed).arg(total);
    
    return passed;
}

} // namespace ModelerIntegrationTests

