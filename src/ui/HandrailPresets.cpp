#include "HandrailPresets.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDebug>

HandrailPresetLibrary& HandrailPresetLibrary::instance()
{
    static HandrailPresetLibrary instance;
    return instance;
}

HandrailPresetLibrary::HandrailPresetLibrary()
{
    initializeBuiltInData();
}

void HandrailPresetLibrary::initializeBuiltInData()
{
    // ========================================
    // CODE RULESETS
    // ========================================
    
    // IBC 2021 - Commercial Guards
    {
        CodeRuleSet ibc;
        ibc.id = "IBC_2021";
        ibc.name = "IBC 2021 Commercial";
        ibc.description = "International Building Code requirements for guards in commercial buildings";
        ibc.citation = "IBC 1015.2, 1015.3, 1015.4";
        ibc.minGuardHeight = 42.0;
        ibc.maxGuardHeight = 999.0;
        ibc.maxOpening = 4.0;  // 4" sphere rule
        ibc.requiresMidRail = false;
        ibc.handrailMinHeight = 34.0;
        ibc.handrailMaxHeight = 38.0;
        ibc.minGripDiameter = 1.25;
        ibc.maxGripDiameter = 2.0;
        ibc.minConcentratedLoad = 200;  // 200 lbs concentrated
        ibc.minDistributedLoad = 50;    // 50 lbs/ft
        m_codeRules.append(ibc);
    }
    
    // ADA - Accessibility
    {
        CodeRuleSet ada;
        ada.id = "ADA";
        ada.name = "ADA Accessible";
        ada.description = "Americans with Disabilities Act handrail requirements";
        ada.citation = "ADA 505.4, 505.5, 505.6, 505.7, 505.10";
        ada.minGuardHeight = 34.0;
        ada.maxGuardHeight = 38.0;
        ada.maxOpening = 4.0;
        ada.requiresMidRail = false;
        ada.handrailMinHeight = 34.0;
        ada.handrailMaxHeight = 38.0;
        ada.minGripDiameter = 1.25;
        ada.maxGripDiameter = 2.0;
        ada.topExtension = 12.0;    // 12" min extension
        ada.bottomExtension = 12.0;
        m_codeRules.append(ada);
    }
    
    // OSHA - Industrial
    {
        CodeRuleSet osha;
        osha.id = "OSHA";
        osha.name = "OSHA Industrial";
        osha.description = "OSHA 1910.29 requirements for industrial guardrails";
        osha.citation = "OSHA 1910.29(b)";
        osha.minGuardHeight = 39.0;  // 42" +/- 3"
        osha.maxGuardHeight = 45.0;
        osha.maxOpening = 19.0;  // Mid-rail creates ~19" opening
        osha.requiresMidRail = true;
        osha.midRailMaxHeight = 21.0;  // Approximately half height
        osha.minConcentratedLoad = 200;  // 200 lbs in any direction
        m_codeRules.append(osha);
    }
    
    // LA City S-463 - Municipal/Public Works
    {
        CodeRuleSet la463;
        la463.id = "LA_S463";
        la463.name = "LA City S-463";
        la463.description = "City of Los Angeles Standard Plan for Pedestrian Pipe Guardrails";
        la463.citation = "LA Standard Plan S-463-2";
        la463.minGuardHeight = 42.0;
        la463.maxGuardHeight = 42.0;  // Fixed 42" height
        la463.maxOpening = 19.0;      // Mid-rail at half height
        la463.requiresMidRail = true;
        la463.midRailMaxHeight = 21.0;
        la463.minConcentratedLoad = 200;
        la463.minDistributedLoad = 50;  // 50 lbs/ft
        m_codeRules.append(la463);
    }
    
    // IRC - Residential
    {
        CodeRuleSet irc;
        irc.id = "IRC";
        irc.name = "IRC Residential";
        irc.description = "International Residential Code requirements for guards";
        irc.citation = "IRC R312.1.1, R312.1.3";
        irc.minGuardHeight = 36.0;
        irc.maxGuardHeight = 999.0;
        irc.maxOpening = 4.0;  // 4" sphere rule
        irc.requiresMidRail = false;
        irc.handrailMinHeight = 34.0;
        irc.handrailMaxHeight = 38.0;
        irc.minGripDiameter = 1.25;
        irc.maxGripDiameter = 2.0;
        m_codeRules.append(irc);
    }
    
    // IRC 42" - Higher residential (some jurisdictions)
    {
        CodeRuleSet irc42;
        irc42.id = "IRC_42";
        irc42.name = "IRC Residential 42\"";
        irc42.description = "Residential code with 42\" height requirement (some jurisdictions)";
        irc42.citation = "IRC R312 (amended)";
        irc42.minGuardHeight = 42.0;
        irc42.maxGuardHeight = 999.0;
        irc42.maxOpening = 4.0;
        irc42.requiresMidRail = false;
        irc42.handrailMinHeight = 34.0;
        irc42.handrailMaxHeight = 38.0;
        irc42.minGripDiameter = 1.25;
        irc42.maxGripDiameter = 2.0;
        m_codeRules.append(irc42);
    }
    
    // ========================================
    // MATERIAL PROFILES
    // ========================================
    
    // Posts - HSS Square Tubes
    {
        MaterialProfile p;
        p.id = "HSS2x2x.120";
        p.displayName = "2x2x.120 HSS Tube";
        p.type = "HSS";
        p.nominalSize = 2.0;
        p.wallThickness = 0.120;
        p.outerDimension = 2.0;
        p.weightPerFoot = 3.05;
        p.material = "A500B";
        m_profiles.append(p);
    }
    {
        MaterialProfile p;
        p.id = "HSS2x2x.188";
        p.displayName = "2x2x3/16 HSS Tube";
        p.type = "HSS";
        p.nominalSize = 2.0;
        p.wallThickness = 0.188;
        p.outerDimension = 2.0;
        p.weightPerFoot = 4.32;
        p.material = "A500B";
        m_profiles.append(p);
    }
    {
        MaterialProfile p;
        p.id = "HSS1.5x1.5x.120";
        p.displayName = "1.5x1.5x.120 HSS Tube";
        p.type = "HSS";
        p.nominalSize = 1.5;
        p.wallThickness = 0.120;
        p.outerDimension = 1.5;
        p.weightPerFoot = 2.21;
        p.material = "A500B";
        m_profiles.append(p);
    }
    
    // Posts - Schedule 40 Pipe (various sizes)
    // 3" Sch 40 - Heavy duty posts
    {
        MaterialProfile p;
        p.id = "3.0SCH40";
        p.displayName = "3\" Sch 40 Pipe";
        p.type = "PIPE";
        p.nominalSize = 3.0;
        p.wallThickness = 0.216;
        p.outerDimension = 3.5;  // 3" NPS OD
        p.weightPerFoot = 7.58;
        p.material = "A53B";
        m_profiles.append(p);
    }
    // 2-1/2" Sch 40 - Heavy posts
    {
        MaterialProfile p;
        p.id = "2.5SCH40";
        p.displayName = "2-1/2\" Sch 40 Pipe";
        p.type = "PIPE";
        p.nominalSize = 2.5;
        p.wallThickness = 0.203;
        p.outerDimension = 2.875;  // 2.5" NPS OD
        p.weightPerFoot = 5.79;
        p.material = "A53B";
        m_profiles.append(p);
    }
    // 2" Sch 40 - Standard posts (per LA S-463)
    {
        MaterialProfile p;
        p.id = "2.0SCH40";
        p.displayName = "2\" Sch 40 Pipe";
        p.type = "PIPE";
        p.nominalSize = 2.0;
        p.wallThickness = 0.154;
        p.outerDimension = 2.375;  // 2" NPS OD
        p.weightPerFoot = 3.65;
        p.material = "A53B";
        m_profiles.append(p);
    }
    
    // Rails - Pipe (various sizes)
    // 1-1/2" Sch 40 - Standard top rail
    {
        MaterialProfile p;
        p.id = "1.5SCH40";
        p.displayName = "1-1/2\" Sch 40 Pipe";
        p.type = "PIPE";
        p.nominalSize = 1.5;
        p.wallThickness = 0.145;
        p.outerDimension = 1.9;  // 1.5" NPS OD
        p.weightPerFoot = 2.72;
        p.material = "A53B";
        m_profiles.append(p);
    }
    // 1-1/4" Sch 40 - Lighter rails
    {
        MaterialProfile p;
        p.id = "1.25SCH40";
        p.displayName = "1-1/4\" Sch 40 Pipe";
        p.type = "PIPE";
        p.nominalSize = 1.25;
        p.wallThickness = 0.140;
        p.outerDimension = 1.66;
        p.weightPerFoot = 2.27;
        p.material = "A53B";
        m_profiles.append(p);
    }
    // 1" Sch 40 - Light duty / mid rails
    {
        MaterialProfile p;
        p.id = "1.0SCH40";
        p.displayName = "1\" Sch 40 Pipe";
        p.type = "PIPE";
        p.nominalSize = 1.0;
        p.wallThickness = 0.133;
        p.outerDimension = 1.315;  // 1" NPS OD
        p.weightPerFoot = 1.68;
        p.material = "A53B";
        m_profiles.append(p);
    }
    // 3/4" Sch 40 - Small diameter
    {
        MaterialProfile p;
        p.id = "0.75SCH40";
        p.displayName = "3/4\" Sch 40 Pipe";
        p.type = "PIPE";
        p.nominalSize = 0.75;
        p.wallThickness = 0.113;
        p.outerDimension = 1.05;  // 3/4" NPS OD
        p.weightPerFoot = 1.13;
        p.material = "A53B";
        m_profiles.append(p);
    }
    
    // Mid Rails - Square Tube
    {
        MaterialProfile p;
        p.id = "HSS1x1x.065";
        p.displayName = "1x1x.065 HSS Tube";
        p.type = "HSS";
        p.nominalSize = 1.0;
        p.wallThickness = 0.065;
        p.outerDimension = 1.0;
        p.weightPerFoot = 0.85;
        p.material = "A500B";
        m_profiles.append(p);
    }
    {
        MaterialProfile p;
        p.id = "HSS1.25x1.25x.065";
        p.displayName = "1.25x1.25x.065 HSS Tube";
        p.type = "HSS";
        p.nominalSize = 1.25;
        p.wallThickness = 0.065;
        p.outerDimension = 1.25;
        p.weightPerFoot = 1.10;
        p.material = "A500B";
        m_profiles.append(p);
    }
    
    // Pickets - Square Bar
    {
        MaterialProfile p;
        p.id = "SQ.5x.5";
        p.displayName = "1/2\" Square Bar";
        p.type = "SQUARE";
        p.nominalSize = 0.5;
        p.wallThickness = 0.5;  // Solid
        p.outerDimension = 0.5;
        p.weightPerFoot = 0.85;
        p.material = "A36";
        m_profiles.append(p);
    }
    {
        MaterialProfile p;
        p.id = "SQ.625x.625";
        p.displayName = "5/8\" Square Bar";
        p.type = "SQUARE";
        p.nominalSize = 0.625;
        p.wallThickness = 0.625;
        p.outerDimension = 0.625;
        p.weightPerFoot = 1.33;
        p.material = "A36";
        m_profiles.append(p);
    }
    {
        MaterialProfile p;
        p.id = "SQ.75x.75";
        p.displayName = "3/4\" Square Bar";
        p.type = "SQUARE";
        p.nominalSize = 0.75;
        p.wallThickness = 0.75;
        p.outerDimension = 0.75;
        p.weightPerFoot = 1.91;
        p.material = "A36";
        m_profiles.append(p);
    }
    
    // ========================================
    // BASE PLATE TEMPLATES
    // ========================================
    
    {
        BasePlateTemplate bp;
        bp.id = "4x4x.25_4hole";
        bp.displayName = "4x4x1/4\" 4-Hole";
        bp.width = 4.0;
        bp.length = 4.0;
        bp.thickness = 0.25;
        bp.holeCount = 4;
        bp.holeSpacing = 2.5;
        bp.holeDiameter = 0.4375;  // 7/16" for 3/8" anchors
        m_basePlates.append(bp);
    }
    {
        BasePlateTemplate bp;
        bp.id = "6x6x.375_4hole";
        bp.displayName = "6x6x3/8\" 4-Hole";
        bp.width = 6.0;
        bp.length = 6.0;
        bp.thickness = 0.375;
        bp.holeCount = 4;
        bp.holeSpacing = 4.0;
        bp.holeDiameter = 0.5625;  // 9/16" for 1/2" anchors
        m_basePlates.append(bp);
    }
    {
        BasePlateTemplate bp;
        bp.id = "6x6x.5_4hole";
        bp.displayName = "6x6x1/2\" 4-Hole (Heavy)";
        bp.width = 6.0;
        bp.length = 6.0;
        bp.thickness = 0.5;
        bp.holeCount = 4;
        bp.holeSpacing = 4.0;
        bp.holeDiameter = 0.5625;
        m_basePlates.append(bp);
    }
    {
        BasePlateTemplate bp;
        bp.id = "8x4x.375_4hole";
        bp.displayName = "8x4x3/8\" 4-Hole (Fascia)";
        bp.width = 8.0;
        bp.length = 4.0;
        bp.thickness = 0.375;
        bp.holeCount = 4;
        bp.holeSpacing = 6.0;
        bp.holeDiameter = 0.5625;
        m_basePlates.append(bp);
    }
    {
        BasePlateTemplate bp;
        bp.id = "8x8x.5_4hole";
        bp.displayName = "8x8x1/2\" 4-Hole (S-463)";
        bp.width = 8.0;
        bp.length = 8.0;
        bp.thickness = 0.5;
        bp.holeCount = 4;
        bp.holeSpacing = 6.0;
        bp.holeDiameter = 0.5625;  // 9/16" for 1/2" anchors
        m_basePlates.append(bp);
    }
    
    // ========================================
    // PRESETS
    // ========================================
    
    // Commercial Standard (IBC)
    {
        HandrailPreset p;
        p.id = "commercial_standard";
        p.name = "Commercial Standard (IBC)";
        p.description = "Standard commercial guardrail meeting IBC requirements. "
                        "Suitable for offices, retail, and most commercial applications.";
        p.category = "Commercial";
        p.appliedCodes = {"IBC_2021"};
        
        p.defaultHeight = 42.0;
        p.heightLocked = true;
        p.heightRange = {42.0, 48.0, 42.0, 1.0};
        
        p.defaultPostProfile = "HSS2x2x.120";
        p.postSpacingRange = {36.0, 72.0, 48.0, 6.0};
        p.defaultEndPostOffset = 4.0;
        
        p.defaultTopRailProfile = "1.5SCH40";
        p.defaultMidRailProfile = "HSS1x1x.065";
        p.topRailEnabled = true;
        p.midRailEnabled = false;
        p.defaultMidRailHeight = 21.0;
        
        p.picketsEnabled = true;
        p.defaultPicketProfile = "SQ.5x.5";
        p.picketSpacingRange = {3.0, 4.0, 3.75, 0.25};  // Clear spacing
        
        p.mountingType = "surface";
        p.defaultBasePlateTemplate = "6x6x.375_4hole";
        
        p.designNotes = "42\" height is code minimum. Posts should be set back from edge. "
                        "Verify local amendments to IBC.";
        m_presets.append(p);
    }
    
    // ADA Accessible
    {
        HandrailPreset p;
        p.id = "ada_accessible";
        p.name = "ADA Accessible Handrail";
        p.description = "ADA-compliant handrail for ramps and accessible routes. "
                        "Includes graspable rail at proper height with required extensions.";
        p.category = "Commercial";
        p.appliedCodes = {"IBC_2021", "ADA"};
        
        p.defaultHeight = 36.0;  // ADA range: 34-38"
        p.heightLocked = false;
        p.heightRange = {34.0, 38.0, 36.0, 1.0};
        
        p.defaultPostProfile = "HSS2x2x.120";
        p.postSpacingRange = {36.0, 60.0, 48.0, 6.0};
        p.defaultEndPostOffset = 4.0;
        
        p.defaultTopRailProfile = "1.5SCH40";  // 1.5" OD is graspable
        p.defaultMidRailProfile = "HSS1x1x.065";
        p.topRailEnabled = true;
        p.midRailEnabled = false;  // Mid-rail can interfere with gripping
        
        p.picketsEnabled = true;
        p.defaultPicketProfile = "SQ.5x.5";
        p.picketSpacingRange = {3.0, 4.0, 3.5, 0.25};
        
        p.mountingType = "surface";
        p.defaultBasePlateTemplate = "6x6x.375_4hole";
        
        p.designNotes = "Top rail must be graspable (1.25\"-2\" diameter). "
                        "Add 12\" horizontal extensions at top and bottom of ramps.";
        p.warnings = {"Ensure rail is continuous and graspable", 
                      "Extensions required at ramp ends"};
        m_presets.append(p);
    }
    
    // Industrial OSHA
    {
        HandrailPreset p;
        p.id = "industrial_osha";
        p.name = "Industrial OSHA Guardrail";
        p.description = "OSHA-compliant industrial guardrail with required mid-rail. "
                        "For factories, warehouses, and industrial platforms.";
        p.category = "Industrial";
        p.appliedCodes = {"OSHA"};
        
        p.defaultHeight = 42.0;
        p.heightLocked = false;
        p.heightRange = {39.0, 45.0, 42.0, 1.0};  // OSHA allows 42" +/- 3"
        
        p.defaultPostProfile = "HSS2x2x.188";  // Heavier for industrial
        p.postSpacingRange = {48.0, 96.0, 72.0, 12.0};  // Wider spacing OK with mid-rail
        p.defaultEndPostOffset = 4.0;
        
        p.defaultTopRailProfile = "1.5SCH40";
        p.defaultMidRailProfile = "HSS1.25x1.25x.065";
        p.topRailEnabled = true;
        p.midRailEnabled = true;  // REQUIRED by OSHA
        p.defaultMidRailHeight = 21.0;  // Approximately half of 42"
        
        p.picketsEnabled = false;  // Mid-rail instead of pickets
        p.defaultPicketProfile = "SQ.75x.75";
        p.picketSpacingRange = {4.0, 18.0, 12.0, 1.0};
        
        p.mountingType = "surface";
        p.defaultBasePlateTemplate = "6x6x.5_4hole";  // Heavy duty
        
        p.designNotes = "Mid-rail is REQUIRED by OSHA. Must withstand 200 lb force. "
                        "Consider adding toe board if near open edge.";
        p.warnings = {"Mid-rail is mandatory for OSHA compliance"};
        m_presets.append(p);
    }
    
    // LA City S-463 Pedestrian Pipe Guardrail
    {
        HandrailPreset p;
        p.id = "la_s463_guardrail";
        p.name = "LA City S-463 Pipe Guardrail";
        p.description = "City of Los Angeles Standard Plan S-463-2 pedestrian pipe guardrail. "
                        "All Schedule 40 pipe construction with welded joints. "
                        "Hot-dip galvanized after fabrication per ASTM A123.";
        p.category = "Municipal";
        p.appliedCodes = {"LA_S463", "OSHA"};
        
        p.defaultHeight = 42.0;
        p.heightLocked = true;  // S-463 is fixed at 42"
        p.heightRange = {42.0, 42.0, 42.0, 0.0};
        
        p.defaultPostProfile = "2.0SCH40";      // 2" Sch 40 per S-463
        p.postSpacingRange = {60.0, 72.0, 72.0, 6.0};  // 6'-0" O.C. max
        p.defaultEndPostOffset = 3.0;
        
        p.defaultTopRailProfile = "1.5SCH40";   // 1-1/2" Sch 40 per S-463
        p.defaultMidRailProfile = "1.25SCH40";  // 1-1/4" Sch 40 per S-463
        p.topRailEnabled = true;
        p.midRailEnabled = true;  // Required by S-463
        p.defaultMidRailHeight = 21.0;  // Half of 42"
        
        p.picketsEnabled = false;  // S-463 uses mid-rail, not pickets
        p.defaultPicketProfile = "SQ.75x.75";
        p.picketSpacingRange = {4.0, 18.0, 12.0, 1.0};
        
        p.mountingType = "surface";
        p.defaultBasePlateTemplate = "8x8x.5_4hole";  // S-463 heavy duty
        
        p.designNotes = "All welds ground smooth per AWS D1.1. Hot-dip galvanize per ASTM A123. "
                        "Include 3/8\" vent holes near welds for galvanization. "
                        "Expansion slip joints required every 40'. Posts 6'-0\" O.C. max.";
        p.warnings = {"Mid-rail mandatory", "Must galvanize after welding", 
                      "Add 3/8\" vent holes before galv", "Slip joints every 40'"};
        m_presets.append(p);
    }
    
    // Residential 36"
    {
        HandrailPreset p;
        p.id = "residential_36";
        p.name = "Residential 36\" (IRC)";
        p.description = "Standard residential guardrail at 36\" height. "
                        "For decks, porches, and interior balconies.";
        p.category = "Residential";
        p.appliedCodes = {"IRC"};
        
        p.defaultHeight = 36.0;
        p.heightLocked = true;
        p.heightRange = {36.0, 42.0, 36.0, 1.0};
        
        p.defaultPostProfile = "HSS2x2x.120";
        p.postSpacingRange = {36.0, 72.0, 48.0, 6.0};
        p.defaultEndPostOffset = 3.0;
        
        p.defaultTopRailProfile = "1.5SCH40";
        p.defaultMidRailProfile = "HSS1x1x.065";
        p.topRailEnabled = true;
        p.midRailEnabled = false;
        
        p.picketsEnabled = true;
        p.defaultPicketProfile = "SQ.5x.5";
        p.picketSpacingRange = {3.0, 4.0, 3.5, 0.25};
        
        p.mountingType = "surface";
        p.defaultBasePlateTemplate = "6x6x.375_4hole";
        
        p.designNotes = "36\" is standard for residential. Check local codes - "
                        "some jurisdictions require 42\" for elevated decks.";
        m_presets.append(p);
    }
    
    // Residential 42"
    {
        HandrailPreset p;
        p.id = "residential_42";
        p.name = "Residential 42\" (High Deck)";
        p.description = "Taller residential guardrail for high decks and balconies. "
                        "Required by some jurisdictions for elevated applications.";
        p.category = "Residential";
        p.appliedCodes = {"IRC_42"};
        
        p.defaultHeight = 42.0;
        p.heightLocked = true;
        p.heightRange = {42.0, 48.0, 42.0, 1.0};
        
        p.defaultPostProfile = "HSS2x2x.120";
        p.postSpacingRange = {36.0, 72.0, 48.0, 6.0};
        p.defaultEndPostOffset = 3.0;
        
        p.defaultTopRailProfile = "1.5SCH40";
        p.defaultMidRailProfile = "HSS1x1x.065";
        p.topRailEnabled = true;
        p.midRailEnabled = false;
        
        p.picketsEnabled = true;
        p.defaultPicketProfile = "SQ.5x.5";
        p.picketSpacingRange = {3.0, 4.0, 3.5, 0.25};
        
        p.mountingType = "surface";
        p.defaultBasePlateTemplate = "6x6x.375_4hole";
        
        p.designNotes = "42\" height provides extra safety margin. "
                        "Recommended for decks over 30\" above grade.";
        m_presets.append(p);
    }
}

bool HandrailPresetLibrary::loadFromResource(const QString& resourcePath)
{
    QFile file(resourcePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Failed to open preset resource:" << resourcePath;
        return false;
    }
    
    QByteArray data = file.readAll();
    file.close();
    
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError) {
        qWarning() << "JSON parse error:" << error.errorString();
        return false;
    }
    
    // Parse JSON and add to existing presets
    // (Implementation can be extended to fully parse JSON presets)
    
    return true;
}

bool HandrailPresetLibrary::loadFromFile(const QString& filePath)
{
    return loadFromResource(filePath);
}

QStringList HandrailPresetLibrary::presetCategories() const
{
    QStringList categories;
    for (const auto& preset : m_presets) {
        if (!categories.contains(preset.category)) {
            categories.append(preset.category);
        }
    }
    return categories;
}

QList<HandrailPreset> HandrailPresetLibrary::presetsInCategory(const QString& category) const
{
    QList<HandrailPreset> result;
    for (const auto& preset : m_presets) {
        if (preset.category == category) {
            result.append(preset);
        }
    }
    return result;
}

std::optional<HandrailPreset> HandrailPresetLibrary::presetById(const QString& id) const
{
    for (const auto& preset : m_presets) {
        if (preset.id == id) {
            return preset;
        }
    }
    return std::nullopt;
}

std::optional<CodeRuleSet> HandrailPresetLibrary::codeRuleById(const QString& id) const
{
    for (const auto& rule : m_codeRules) {
        if (rule.id == id) {
            return rule;
        }
    }
    return std::nullopt;
}

QList<CodeRuleSet> HandrailPresetLibrary::codeRulesForPreset(const QString& presetId) const
{
    QList<CodeRuleSet> result;
    auto preset = presetById(presetId);
    if (preset) {
        for (const QString& codeId : preset->appliedCodes) {
            auto rule = codeRuleById(codeId);
            if (rule) {
                result.append(*rule);
            }
        }
    }
    return result;
}

std::optional<MaterialProfile> HandrailPresetLibrary::profileById(const QString& id) const
{
    for (const auto& profile : m_profiles) {
        if (profile.id == id) {
            return profile;
        }
    }
    return std::nullopt;
}

QList<MaterialProfile> HandrailPresetLibrary::profilesByType(const QString& type) const
{
    QList<MaterialProfile> result;
    for (const auto& profile : m_profiles) {
        if (profile.type == type) {
            result.append(profile);
        }
    }
    return result;
}

std::optional<BasePlateTemplate> HandrailPresetLibrary::basePlateById(const QString& id) const
{
    for (const auto& bp : m_basePlates) {
        if (bp.id == id) {
            return bp;
        }
    }
    return std::nullopt;
}

