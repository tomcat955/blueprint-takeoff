#ifndef BUILDSPEC_H
#define BUILDSPEC_H

#include <QString>
#include <QVector>
#include <QDir>

class Project;

/**
 * @brief Generates buildspec.json for the external modeler.
 * 
 * BuildSpec creates a JSON file that describes the items to be modeled,
 * following the contract defined in the ModelerIntegration README.
 */
class BuildSpec
{
public:
    /**
     * @brief Item specification for the buildspec.
     */
    struct Item {
        QString type;           // e.g., "handrail"
        double lengthIn;        // Length in inches
        double heightIn;        // Height in inches (optional, 0 if not applicable)
        
        Item(const QString& t, double len, double h = 0.0)
            : type(t), lengthIn(len), heightIn(h) {}
    };

    /**
     * @brief Generate buildspec.json for a project.
     * 
     * @param project The project to extract items from
     * @param jobId Unique job identifier (typically project name or hash)
     * @param revision Revision number (increments for each generation)
     * @param outputDir Directory where buildspec.json will be written
     * @return true if successful, false on error
     */
    static bool generate(const Project& project, const QString& jobId, int revision,
                         const QDir& outputDir);

    /**
     * @brief Generate buildspec.json with explicit items.
     * 
     * @param jobId Unique job identifier
     * @param revision Revision number
     * @param items Vector of items to include
     * @param outputDir Directory where buildspec.json will be written
     * @return true if successful, false on error
     */
    static bool generate(const QString& jobId, int revision,
                         const QVector<Item>& items, const QDir& outputDir);

    /**
     * @brief Extract handrail items from a project.
     * 
     * This extracts takeoff items that are designated as handrails
     * and converts them to BuildSpec::Item format.
     * 
     * @param project The project to extract from
     * @return Vector of items ready for buildspec
     */
    static QVector<Item> extractHandrailItems(const Project& project);

private:
    /**
     * @brief Write JSON to file with proper escaping.
     */
    static bool writeJsonFile(const QString& filePath, const QString& jsonContent);
    
    /**
     * @brief Escape a string for JSON.
     */
    static QString escapeJsonString(const QString& str);
};

#endif // BUILDSPEC_H

