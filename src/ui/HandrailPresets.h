#ifndef HANDRAILPRESETS_H
#define HANDRAILPRESETS_H

#include <QString>
#include <QStringList>
#include <QList>
#include <QMap>
#include <optional>

/**
 * @brief Code ruleset defining building code requirements.
 * 
 * Encapsulates requirements from various US building codes:
 * - IBC (International Building Code) - Commercial
 * - ADA (Americans with Disabilities Act) - Accessibility
 * - OSHA 1910.29 - Industrial/Workplace
 * - IRC (International Residential Code) - Residential
 */
struct CodeRuleSet {
    QString id;                     // "IBC_2021", "ADA", "OSHA", "IRC"
    QString name;                   // Human-readable name
    QString description;            // Brief description
    QString citation;               // Code section reference
    
    // Guard/Guardrail height requirements (inches)
    double minGuardHeight = 0;
    double maxGuardHeight = 999;
    
    // Opening/Infill requirements (4" sphere rule)
    double maxOpening = 4.0;        // Max clear spacing between pickets
    
    // Mid-rail requirements
    bool requiresMidRail = false;
    double midRailMaxHeight = 0;    // Max height from floor if required
    
    // Handrail (graspable rail) requirements
    double handrailMinHeight = 0;
    double handrailMaxHeight = 999;
    double minGripDiameter = 0;     // Min graspable diameter
    double maxGripDiameter = 999;   // Max graspable diameter
    
    // Extensions (ADA requirement)
    double topExtension = 0;        // Extension beyond top of stairs
    double bottomExtension = 0;     // Extension beyond bottom of stairs
    
    // Load requirements (lbs)
    double minConcentratedLoad = 0; // Point load capacity
    double minDistributedLoad = 0;  // Linear load capacity
    
    // Helper to check if a value is within range
    bool isHeightCompliant(double height) const {
        return height >= minGuardHeight && height <= maxGuardHeight;
    }
    
    bool isOpeningCompliant(double opening) const {
        return opening <= maxOpening;
    }
    
    bool isGripCompliant(double diameter) const {
        return diameter >= minGripDiameter && diameter <= maxGripDiameter;
    }
};

/**
 * @brief Range constraint for a parameter.
 */
struct ParameterRange {
    double min = 0;
    double max = 999;
    double defaultValue = 0;
    double step = 1.0;              // Increment step for spinbox
    
    bool isValid(double value) const {
        return value >= min && value <= max;
    }
    
    double clamp(double value) const {
        if (value < min) return min;
        if (value > max) return max;
        return value;
    }
};

/**
 * @brief Material profile specification.
 */
struct MaterialProfile {
    QString id;                     // "HSS2x2x.120", "1.5SCH40"
    QString displayName;            // "2x2x.120 HSS Tube"
    QString type;                   // "HSS", "PIPE", "SQUARE", "ROUND"
    double nominalSize = 0;         // Nominal size in inches
    double wallThickness = 0;       // Wall thickness in inches
    double outerDimension = 0;      // OD for round, width for square
    double weightPerFoot = 0;       // lbs/ft for material estimation
    QString material;               // "A500B", "A53", "A36"
};

/**
 * @brief Base plate template specification.
 */
struct BasePlateTemplate {
    QString id;                     // "6x6x3/8_4hole"
    QString displayName;            // "6x6x3/8\" 4-Hole"
    double width = 6.0;
    double length = 6.0;
    double thickness = 0.375;
    int holeCount = 4;
    double holeSpacing = 4.0;       // Center-to-center
    double holeDiameter = 0.5625;   // 9/16" for 1/2" anchors
};

/**
 * @brief Handrail preset definition.
 * 
 * A preset combines code requirements, default dimensions, and material
 * specifications to provide a complete starting point for a code-compliant
 * handrail design.
 */
struct HandrailPreset {
    QString id;                     // "commercial_standard"
    QString name;                   // "Commercial Standard (IBC)"
    QString description;            // Detailed description
    QString category;               // "Commercial", "Industrial", "Residential"
    QStringList appliedCodes;       // ["IBC_2021", "ADA"]
    
    // Height settings
    double defaultHeight = 42.0;
    bool heightLocked = false;      // If true, user cannot change
    ParameterRange heightRange;
    
    // Post settings
    QString defaultPostProfile;     // Profile ID
    ParameterRange postSpacingRange;
    double defaultEndPostOffset = 4.0;
    
    // Rail settings
    QString defaultTopRailProfile;
    QString defaultMidRailProfile;
    bool topRailEnabled = true;
    bool midRailEnabled = false;
    double defaultMidRailHeight = 21.0;
    
    // Picket/Infill settings
    bool picketsEnabled = true;
    QString defaultPicketProfile;
    ParameterRange picketSpacingRange;  // Clear spacing between pickets
    
    // Mounting
    QString mountingType;           // "surface", "fascia", "core"
    QString defaultBasePlateTemplate;
    
    // Notes and warnings
    QString designNotes;            // Tips for this preset
    QStringList warnings;           // Default warnings to show
};

/**
 * @brief Compliance check result for a single rule.
 */
struct ComplianceIssue {
    enum Severity { Info, Warning, Error };
    
    Severity severity = Info;
    QString code;                   // Which code was violated
    QString parameter;              // Which parameter failed
    QString message;                // Human-readable message
    QString recommendation;         // How to fix it
    double currentValue = 0;
    double requiredValue = 0;
};

/**
 * @brief Overall compliance result.
 */
struct ComplianceResult {
    bool isCompliant = true;        // No errors (warnings OK)
    bool hasErrors = false;
    bool hasWarnings = false;
    QList<ComplianceIssue> issues;
    QStringList appliedCodes;
    
    void addIssue(const ComplianceIssue& issue) {
        issues.append(issue);
        if (issue.severity == ComplianceIssue::Error) {
            hasErrors = true;
            isCompliant = false;
        } else if (issue.severity == ComplianceIssue::Warning) {
            hasWarnings = true;
        }
    }
};

// ============================================
// FABRICATION DATA STRUCTURES
// ============================================

/**
 * @brief Corner/connection method for pipe handrails.
 */
enum class CornerMethod {
    WELD_ELBOWS,        // Premade weld-in 45° or 90° elbows (factory fittings)
    BENT_PIPE,          // Pipe bent on a bender (no welded joint at corner)
    MITER_WELD          // Mitered cuts welded together (for direction changes)
};

inline QString cornerMethodToString(CornerMethod m) {
    switch(m) {
        case CornerMethod::WELD_ELBOWS: return "Weld-in 45° Elbows";
        case CornerMethod::BENT_PIPE: return "Bent Pipe";
        case CornerMethod::MITER_WELD: return "Miter & Weld";
    }
    return "Unknown";
}

inline QString cornerMethodDescription(CornerMethod m) {
    switch(m) {
        case CornerMethod::WELD_ELBOWS: 
            return "Use prefabricated 45° or 90° elbows welded in place";
        case CornerMethod::BENT_PIPE: 
            return "Bend pipe on a pipe bender - no weld at corner";
        case CornerMethod::MITER_WELD: 
            return "Cut mitered angles and weld together at corners";
    }
    return "";
}

/**
 * @brief Pipe fitting types for handrail construction.
 */
struct PipeFitting {
    enum Type {
        ELBOW_45,       // 45-degree elbow (weld-on)
        ELBOW_90,       // 90-degree elbow (weld-on)
        TEE,            // Tee fitting for branch connections
        CAP,            // End cap
        COUPLING,       // Straight coupling/splice
        FLANGE,         // Floor flange for post base
        RETURN,         // Wall return elbow
        CROSSOVER       // Crossover fitting
    };
    
    Type type = ELBOW_45;
    QString profile;        // Pipe profile ID (e.g., "1.5SCH40")
    double angle = 45.0;    // Angle in degrees
    QString partNumber;     // Manufacturer part number
    
    static QString typeToString(Type t) {
        switch(t) {
            case ELBOW_45: return "45° Elbow";
            case ELBOW_90: return "90° Elbow";
            case TEE: return "Tee";
            case CAP: return "End Cap";
            case COUPLING: return "Coupling";
            case FLANGE: return "Floor Flange";
            case RETURN: return "Wall Return";
            case CROSSOVER: return "Crossover";
        }
        return "Unknown";
    }
};

/**
 * @brief Fabrication operation for cut list generation.
 * 
 * Describes operations to be performed on pipe/tube ends or field locations.
 */
struct FabOperation {
    enum Type { 
        CUT,        // Straight cut
        COPE,       // Saddle cope for pipe-to-pipe connection
        MITER,      // Angled cut (for elbow weld prep)
        BEVEL,      // Weld bevel prep
        DRILL,      // Hole operation (vent holes, etc.)
        SLOT        // Slotted hole for expansion joint
    };
    
    Type type = CUT;
    double angle = 0;           // Degrees (for miter/cope/bevel)
    double diameter = 0;        // Hole diameter (for DRILL)
    double position = 0;        // Distance from reference point
    QString notes;              // Fabrication notes
    
    static QString typeToString(Type t) {
        switch(t) {
            case CUT: return "CUT";
            case COPE: return "COPE";
            case MITER: return "MITER";
            case BEVEL: return "BEVEL";
            case DRILL: return "DRILL";
            case SLOT: return "SLOT";
        }
        return "UNKNOWN";
    }
};

/**
 * @brief Part category for cut list organization.
 */
enum class PartCategory {
    POST,           // Vertical post
    TOP_RAIL,       // Top rail section
    MID_RAIL,       // Mid/intermediate rail section
    PICKET,         // Vertical picket/baluster
    BASE_PLATE,     // Post base plate
    FITTING,        // Elbow, tee, cap, etc.
    HARDWARE        // Bolts, anchors, etc.
};

/**
 * @brief Cut list item with fabrication details.
 * 
 * Represents a single piece in the cut list with all operations needed.
 * Each section of rail is a SEPARATE part - not continuous.
 */
struct CutListItem {
    QString partId;             // "TR1", "MR2", "P3", etc.
    QString description;        // "Top Rail Section 1" or "Mid Rail Bay 2"
    PartCategory category = PartCategory::TOP_RAIL;
    QString profile;            // Profile ID: "1.5SCH40"
    double length = 0;          // Cut length in inches
    int quantity = 1;
    int bayNumber = 0;          // Which bay (between posts) this belongs to
    
    QList<FabOperation> leftEnd;   // Operations on left end
    QList<FabOperation> rightEnd;  // Operations on right end
    QList<FabOperation> field;     // Field operations (holes, etc.)
    
    // Connection info
    QString leftConnection;     // "COPE_TO_POST", "ELBOW_45", "CAP", etc.
    QString rightConnection;    // "COPE_TO_POST", "ELBOW_45", "CAP", etc.
    
    QString finishSpec;         // "HDG", "PC", "RAW"
    double weight = 0;          // Calculated weight in lbs
    
    double totalWeight() const { return weight * quantity; }
    
    static QString categoryToString(PartCategory cat) {
        switch(cat) {
            case PartCategory::POST: return "POST";
            case PartCategory::TOP_RAIL: return "TOP_RAIL";
            case PartCategory::MID_RAIL: return "MID_RAIL";
            case PartCategory::PICKET: return "PICKET";
            case PartCategory::BASE_PLATE: return "BASE_PLATE";
            case PartCategory::FITTING: return "FITTING";
            case PartCategory::HARDWARE: return "HARDWARE";
        }
        return "UNKNOWN";
    }
};

/**
 * @brief Expansion/slip joint specification.
 */
struct ExpansionJoint {
    double position = 0;        // Distance from start of run
    QString type;               // "slip", "expansion", "telescoping"
    double maxMovement = 0.5;   // inches of travel allowed
};

/**
 * @brief Finish specification for galvanization or coating.
 */
struct FinishSpec {
    enum Type { RAW, POWDER_COAT, HOT_DIP_GALV, PAINT };
    
    Type type = RAW;
    QString standard;           // "ASTM A123", "AAMA 2604"
    QString color;              // For powder coat/paint
    bool requiresVentHoles = false;
    double ventHoleDiameter = 0.375;  // 3/8" default for galv
    
    static QString typeToString(Type t) {
        switch(t) {
            case RAW: return "RAW";
            case POWDER_COAT: return "PC";
            case HOT_DIP_GALV: return "HDG";
            case PAINT: return "PAINT";
        }
        return "RAW";
    }
};

/**
 * @brief Complete Bill of Materials for a handrail run.
 * 
 * All rail sections are tracked as SEPARATE parts.
 * Fittings (elbows, caps, etc.) are listed separately.
 */
struct HandrailBOM {
    QString jobId;
    QString presetId;
    double totalRunLength = 0;
    int bayCount = 0;           // Number of bays (spaces between posts)
    
    // All parts in the cut list (each rail section is separate)
    QList<CutListItem> cutList;
    
    // Fittings (elbows, caps, tees, etc.)
    QList<PipeFitting> fittings;
    
    // Expansion/slip joints
    QList<ExpansionJoint> expansionJoints;
    
    // Finish specification
    FinishSpec finish;
    
    // Component counts (summary)
    int postCount = 0;
    int topRailSectionCount = 0;    // Each section is separate
    int midRailSectionCount = 0;    // Each section is separate
    int basePlateCount = 0;
    int anchorBoltCount = 0;
    int elbow45Count = 0;
    int elbow90Count = 0;
    int endCapCount = 0;
    int slipJointCount = 0;
    
    // Material totals
    double totalPipeWeight = 0;
    double totalPlateWeight = 0;
    double galvanizingSqFt = 0;
    
    // Calculated summary
    void calculateTotals() {
        totalPipeWeight = 0;
        topRailSectionCount = 0;
        midRailSectionCount = 0;
        
        for (const auto& item : cutList) {
            totalPipeWeight += item.totalWeight();
            if (item.category == PartCategory::TOP_RAIL) topRailSectionCount++;
            if (item.category == PartCategory::MID_RAIL) midRailSectionCount++;
        }
        
        // Count fittings
        elbow45Count = 0;
        elbow90Count = 0;
        endCapCount = 0;
        for (const auto& fitting : fittings) {
            if (fitting.type == PipeFitting::ELBOW_45) elbow45Count++;
            else if (fitting.type == PipeFitting::ELBOW_90) elbow90Count++;
            else if (fitting.type == PipeFitting::CAP) endCapCount++;
        }
        
        // Estimate galvanizing surface area
        galvanizingSqFt = totalPipeWeight * 0.25;
    }
};

/**
 * @brief Manages handrail presets and code rulesets.
 * 
 * Loads preset definitions from JSON and provides access to
 * code rules for compliance validation.
 */
class HandrailPresetLibrary {
public:
    static HandrailPresetLibrary& instance();
    
    // Load presets from JSON resource
    bool loadFromResource(const QString& resourcePath);
    bool loadFromFile(const QString& filePath);
    
    // Preset access
    QList<HandrailPreset> allPresets() const { return m_presets; }
    QStringList presetCategories() const;
    QList<HandrailPreset> presetsInCategory(const QString& category) const;
    std::optional<HandrailPreset> presetById(const QString& id) const;
    
    // Code ruleset access
    QList<CodeRuleSet> allCodeRuleSets() const { return m_codeRules; }
    std::optional<CodeRuleSet> codeRuleById(const QString& id) const;
    QList<CodeRuleSet> codeRulesForPreset(const QString& presetId) const;
    
    // Material profiles
    QList<MaterialProfile> allProfiles() const { return m_profiles; }
    std::optional<MaterialProfile> profileById(const QString& id) const;
    QList<MaterialProfile> profilesByType(const QString& type) const;
    
    // Base plate templates
    QList<BasePlateTemplate> allBasePlates() const { return m_basePlates; }
    std::optional<BasePlateTemplate> basePlateById(const QString& id) const;
    
private:
    HandrailPresetLibrary();
    void initializeBuiltInData();
    
    QList<HandrailPreset> m_presets;
    QList<CodeRuleSet> m_codeRules;
    QList<MaterialProfile> m_profiles;
    QList<BasePlateTemplate> m_basePlates;
};

#endif // HANDRAILPRESETS_H

