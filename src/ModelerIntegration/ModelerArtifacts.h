#ifndef MODELERARTIFACTS_H
#define MODELERARTIFACTS_H

#include <QString>
#include <QDir>
#include <QStringList>

/**
 * @brief Manages modeler output artifacts (DXF, cutlist, report.json).
 * 
 * ModelerArtifacts provides utilities to:
 * - Find and validate output files
 * - Move artifacts from artifacts_tmp to artifacts
 * - Load and parse report.json
 */
class ModelerArtifacts
{
public:
    /**
     * @brief Artifact file paths.
     */
    struct ArtifactPaths {
        QString cutlistCsv;    // Path to cutlist.csv
        QString partsDxf;      // Path to parts.dxf
        QString reportJson;    // Path to report.json
        
        bool isValid() const {
            return !cutlistCsv.isEmpty() || !partsDxf.isEmpty() || !reportJson.isEmpty();
        }
    };

    /**
     * @brief Find artifacts in a directory.
     * 
     * @param artifactsDir Directory to search (typically artifacts_tmp or artifacts)
     * @return ArtifactPaths with found file paths
     */
    static ArtifactPaths findArtifacts(const QDir& artifactsDir);

    /**
     * @brief Move artifacts from artifacts_tmp to artifacts directory.
     * 
     * This performs an atomic-like operation: if all expected files exist
     * in artifacts_tmp, they are moved to artifacts. If any are missing,
     * the operation fails and artifacts_tmp is left intact.
     * 
     * @param artifactsTmpDir Source directory (artifacts_tmp)
     * @param artifactsDir Destination directory (artifacts)
     * @return true if all files were moved successfully
     */
    static bool promoteArtifacts(const QDir& artifactsTmpDir, const QDir& artifactsDir);

    /**
     * @brief Validate that required artifacts exist.
     * 
     * @param artifactsDir Directory containing artifacts
     * @param requireCutlist If true, cutlist.csv must exist
     * @param requireDxf If true, parts.dxf must exist
     * @param requireReport If true, report.json must exist
     * @return true if all required files exist
     */
    static bool validateArtifacts(const QDir& artifactsDir,
                                  bool requireCutlist = false,
                                  bool requireDxf = true,
                                  bool requireReport = false);

    /**
     * @brief Get a user-friendly summary of available artifacts.
     * 
     * @param artifactsDir Directory containing artifacts
     * @return Human-readable string listing available files
     */
    static QString getArtifactsSummary(const QDir& artifactsDir);
};

#endif // MODELERARTIFACTS_H

