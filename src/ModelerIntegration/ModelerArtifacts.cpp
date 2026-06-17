#include "ModelerArtifacts.h"

#include <QFileInfo>
#include <QDir>
#include <QDebug>

ModelerArtifacts::ArtifactPaths ModelerArtifacts::findArtifacts(const QDir& artifactsDir)
{
    ArtifactPaths paths;
    
    if (!artifactsDir.exists()) {
        return paths;
    }

    QString basePath = artifactsDir.absolutePath();
    
    // Check for cutlist.csv
    QString cutlistPath = QDir(basePath).absoluteFilePath("cutlist.csv");
    if (QFileInfo::exists(cutlistPath)) {
        paths.cutlistCsv = cutlistPath;
    }

    // Check for parts.dxf
    QString dxfPath = QDir(basePath).absoluteFilePath("parts.dxf");
    if (QFileInfo::exists(dxfPath)) {
        paths.partsDxf = dxfPath;
    }

    // Check for report.json
    QString reportPath = QDir(basePath).absoluteFilePath("report.json");
    if (QFileInfo::exists(reportPath)) {
        paths.reportJson = reportPath;
    }

    return paths;
}

bool ModelerArtifacts::promoteArtifacts(const QDir& artifactsTmpDir, const QDir& artifactsDir)
{
    if (!artifactsTmpDir.exists()) {
        qWarning() << "[ModelerArtifacts] Source directory does not exist:" << artifactsTmpDir.absolutePath();
        return false;
    }

    // Ensure destination directory exists
    if (!artifactsDir.exists()) {
        if (!QDir().mkpath(artifactsDir.absolutePath())) {
            qWarning() << "[ModelerArtifacts] Failed to create destination directory:" << artifactsDir.absolutePath();
            return false;
        }
    }

    // Find all files in artifacts_tmp
    ArtifactPaths tmpPaths = findArtifacts(artifactsTmpDir);
    
    // Move each file that exists
    bool allSucceeded = true;
    
    if (!tmpPaths.cutlistCsv.isEmpty()) {
        QString destPath = artifactsDir.absoluteFilePath("cutlist.csv");
        if (QFile::exists(destPath)) {
            QFile::remove(destPath);  // Remove existing file
        }
        if (!QFile::rename(tmpPaths.cutlistCsv, destPath)) {
            qWarning() << "[ModelerArtifacts] Failed to move cutlist.csv";
            allSucceeded = false;
        } else {
            qInfo() << "[ModelerArtifacts] Moved cutlist.csv to artifacts";
        }
    }

    if (!tmpPaths.partsDxf.isEmpty()) {
        QString destPath = artifactsDir.absoluteFilePath("parts.dxf");
        if (QFile::exists(destPath)) {
            QFile::remove(destPath);
        }
        if (!QFile::rename(tmpPaths.partsDxf, destPath)) {
            qWarning() << "[ModelerArtifacts] Failed to move parts.dxf";
            allSucceeded = false;
        } else {
            qInfo() << "[ModelerArtifacts] Moved parts.dxf to artifacts";
        }
    }

    if (!tmpPaths.reportJson.isEmpty()) {
        QString destPath = artifactsDir.absoluteFilePath("report.json");
        if (QFile::exists(destPath)) {
            QFile::remove(destPath);
        }
        if (!QFile::rename(tmpPaths.reportJson, destPath)) {
            qWarning() << "[ModelerArtifacts] Failed to move report.json";
            allSucceeded = false;
        } else {
            qInfo() << "[ModelerArtifacts] Moved report.json to artifacts";
        }
    }

    // Try to clean up artifacts_tmp if it's empty
    QDir tmpDir(artifactsTmpDir.absolutePath());
    if (tmpDir.isEmpty()) {
        tmpDir.removeRecursively();
    }

    return allSucceeded;
}

bool ModelerArtifacts::validateArtifacts(const QDir& artifactsDir,
                                         bool requireCutlist,
                                         bool requireDxf,
                                         bool requireReport)
{
    if (!artifactsDir.exists()) {
        return false;
    }

    ArtifactPaths paths = findArtifacts(artifactsDir);

    if (requireCutlist && paths.cutlistCsv.isEmpty()) {
        qWarning() << "[ModelerArtifacts] Required file missing: cutlist.csv";
        return false;
    }

    if (requireDxf && paths.partsDxf.isEmpty()) {
        qWarning() << "[ModelerArtifacts] Required file missing: parts.dxf";
        return false;
    }

    if (requireReport && paths.reportJson.isEmpty()) {
        qWarning() << "[ModelerArtifacts] Required file missing: report.json";
        return false;
    }

    return true;
}

QString ModelerArtifacts::getArtifactsSummary(const QDir& artifactsDir)
{
    ArtifactPaths paths = findArtifacts(artifactsDir);

    QStringList files;
    
    if (!paths.cutlistCsv.isEmpty()) {
        files << "cutlist.csv";
    }
    if (!paths.partsDxf.isEmpty()) {
        files << "parts.dxf";
    }
    if (!paths.reportJson.isEmpty()) {
        files << "report.json";
    }

    if (files.isEmpty()) {
        return "No artifacts found";
    }

    return QString("Generated: %1").arg(files.join(", "));
}

