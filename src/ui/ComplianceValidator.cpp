#include "ComplianceValidator.h"
#include <cmath>

ComplianceValidator::ComplianceValidator()
{
}

ComplianceResult ComplianceValidator::validate(const HandrailPreviewData& data,
                                                const QStringList& codeIds) const
{
    ComplianceResult result;
    result.appliedCodes = codeIds;
    
    HandrailPresetLibrary& library = HandrailPresetLibrary::instance();
    
    for (const QString& codeId : codeIds) {
        auto ruleOpt = library.codeRuleById(codeId);
        if (ruleOpt) {
            QList<ComplianceIssue> issues = checkCodeRule(data, *ruleOpt);
            for (const auto& issue : issues) {
                result.addIssue(issue);
            }
        }
    }
    
    return result;
}

ComplianceResult ComplianceValidator::validateAgainstPreset(const HandrailPreviewData& data,
                                                             const QString& presetId) const
{
    HandrailPresetLibrary& library = HandrailPresetLibrary::instance();
    auto presetOpt = library.presetById(presetId);
    
    if (presetOpt) {
        return validate(data, presetOpt->appliedCodes);
    }
    
    // Return empty result if preset not found
    ComplianceResult result;
    result.isCompliant = true;
    return result;
}

QList<ComplianceIssue> ComplianceValidator::checkCodeRule(const HandrailPreviewData& data,
                                                           const CodeRuleSet& rule) const
{
    QList<ComplianceIssue> issues;
    
    issues.append(checkHeight(data, rule));
    issues.append(checkOpenings(data, rule));
    issues.append(checkMidRail(data, rule));
    issues.append(checkGraspability(data, rule));
    issues.append(checkPostSpacing(data, rule));
    
    return issues;
}

QList<ComplianceIssue> ComplianceValidator::checkHeight(const HandrailPreviewData& data,
                                                         const CodeRuleSet& rule) const
{
    QList<ComplianceIssue> issues;
    
    // Check minimum guard height
    if (data.railHeightIn < rule.minGuardHeight) {
        ComplianceIssue issue;
        issue.severity = ComplianceIssue::Error;
        issue.code = rule.id;
        issue.parameter = "railHeight";
        issue.currentValue = data.railHeightIn;
        issue.requiredValue = rule.minGuardHeight;
        issue.message = QString("Guard height %1\" is below %2 minimum of %3\"")
            .arg(data.railHeightIn, 0, 'f', 1)
            .arg(rule.name)
            .arg(rule.minGuardHeight, 0, 'f', 1);
        issue.recommendation = QString("Increase rail height to at least %1\"")
            .arg(rule.minGuardHeight, 0, 'f', 1);
        issues.append(issue);
    }
    
    // Check maximum guard height (for codes with upper limits like ADA)
    if (rule.maxGuardHeight < 900 && data.railHeightIn > rule.maxGuardHeight) {
        ComplianceIssue issue;
        issue.severity = ComplianceIssue::Error;
        issue.code = rule.id;
        issue.parameter = "railHeight";
        issue.currentValue = data.railHeightIn;
        issue.requiredValue = rule.maxGuardHeight;
        issue.message = QString("Guard height %1\" exceeds %2 maximum of %3\"")
            .arg(data.railHeightIn, 0, 'f', 1)
            .arg(rule.name)
            .arg(rule.maxGuardHeight, 0, 'f', 1);
        issue.recommendation = QString("Reduce rail height to no more than %1\"")
            .arg(rule.maxGuardHeight, 0, 'f', 1);
        issues.append(issue);
    }
    
    return issues;
}

QList<ComplianceIssue> ComplianceValidator::checkOpenings(const HandrailPreviewData& data,
                                                           const CodeRuleSet& rule) const
{
    QList<ComplianceIssue> issues;
    
    if (!data.picketsEnabled) {
        // If no pickets, check if mid-rail is required
        if (!data.midRailEnabled && !rule.requiresMidRail) {
            // No infill at all - this is a violation for most codes
            ComplianceIssue issue;
            issue.severity = ComplianceIssue::Warning;
            issue.code = rule.id;
            issue.parameter = "picketsEnabled";
            issue.message = QString("No infill (pickets or mid-rail) - verify opening requirements for %1")
                .arg(rule.name);
            issue.recommendation = "Enable pickets or mid-rail to limit openings";
            issues.append(issue);
        }
        return issues;
    }
    
    // Calculate actual clear spacing between pickets
    double clearSpacing = calculateClearSpacing(data);
    
    if (clearSpacing > rule.maxOpening) {
        ComplianceIssue issue;
        issue.severity = ComplianceIssue::Error;
        issue.code = rule.id;
        issue.parameter = "picketSpacing";
        issue.currentValue = clearSpacing;
        issue.requiredValue = rule.maxOpening;
        issue.message = QString("Picket clear spacing %1\" exceeds %2 maximum of %3\" (4\" sphere rule)")
            .arg(clearSpacing, 0, 'f', 2)
            .arg(rule.name)
            .arg(rule.maxOpening, 0, 'f', 1);
        issue.recommendation = QString("Reduce clear spacing to %1\" or less")
            .arg(rule.maxOpening, 0, 'f', 1);
        issues.append(issue);
    }
    
    // Warning if close to limit
    if (clearSpacing > rule.maxOpening * 0.9 && clearSpacing <= rule.maxOpening) {
        ComplianceIssue issue;
        issue.severity = ComplianceIssue::Warning;
        issue.code = rule.id;
        issue.parameter = "picketSpacing";
        issue.currentValue = clearSpacing;
        issue.requiredValue = rule.maxOpening;
        issue.message = QString("Picket spacing %1\" is close to %2 limit of %3\"")
            .arg(clearSpacing, 0, 'f', 2)
            .arg(rule.name)
            .arg(rule.maxOpening, 0, 'f', 1);
        issue.recommendation = "Consider reducing spacing for safety margin";
        issues.append(issue);
    }
    
    return issues;
}

QList<ComplianceIssue> ComplianceValidator::checkMidRail(const HandrailPreviewData& data,
                                                          const CodeRuleSet& rule) const
{
    QList<ComplianceIssue> issues;
    
    // Check if mid-rail is required but not enabled
    if (rule.requiresMidRail && !data.midRailEnabled) {
        ComplianceIssue issue;
        issue.severity = ComplianceIssue::Error;
        issue.code = rule.id;
        issue.parameter = "midRailEnabled";
        issue.message = QString("Mid-rail is REQUIRED by %1 but is not enabled")
            .arg(rule.name);
        issue.recommendation = "Enable mid-rail to comply with code requirements";
        issues.append(issue);
    }
    
    // Check mid-rail height if enabled
    if (data.midRailEnabled && rule.midRailMaxHeight > 0) {
        // Mid-rail should be approximately at half height
        double idealHeight = data.railHeightIn / 2.0;
        double tolerance = 3.0;  // 3" tolerance
        
        if (std::abs(data.midRailHeightIn - idealHeight) > tolerance) {
            ComplianceIssue issue;
            issue.severity = ComplianceIssue::Warning;
            issue.code = rule.id;
            issue.parameter = "midRailHeight";
            issue.currentValue = data.midRailHeightIn;
            issue.requiredValue = idealHeight;
            issue.message = QString("Mid-rail at %1\" should be approximately %2\" (half of guard height)")
                .arg(data.midRailHeightIn, 0, 'f', 1)
                .arg(idealHeight, 0, 'f', 1);
            issue.recommendation = QString("Adjust mid-rail height to approximately %1\"")
                .arg(idealHeight, 0, 'f', 1);
            issues.append(issue);
        }
    }
    
    return issues;
}

QList<ComplianceIssue> ComplianceValidator::checkGraspability(const HandrailPreviewData& data,
                                                               const CodeRuleSet& rule) const
{
    QList<ComplianceIssue> issues;
    
    // Check if there's a graspable handrail requirement
    if (rule.minGripDiameter > 0 && rule.maxGripDiameter > 0) {
        // We would need to look up the rail profile diameter
        // For now, add an informational note about graspability
        HandrailPresetLibrary& library = HandrailPresetLibrary::instance();
        
        // This is a simplified check - in reality we'd need the actual rail profile
        // Most 1.5" pipe (1.9" OD) is graspable
        ComplianceIssue issue;
        issue.severity = ComplianceIssue::Info;
        issue.code = rule.id;
        issue.parameter = "topRailProfile";
        issue.message = QString("%1 requires graspable handrail: %2\" - %3\" diameter")
            .arg(rule.name)
            .arg(rule.minGripDiameter, 0, 'f', 2)
            .arg(rule.maxGripDiameter, 0, 'f', 2);
        issue.recommendation = "Verify top rail OD is within graspable range (1.5\" Sch 40 = 1.9\" OD is compliant)";
        issues.append(issue);
    }
    
    return issues;
}

QList<ComplianceIssue> ComplianceValidator::checkPostSpacing(const HandrailPreviewData& data,
                                                              const CodeRuleSet& rule) const
{
    QList<ComplianceIssue> issues;
    
    // Calculate actual post spacing
    if (data.postPositions.size() >= 2) {
        double firstPost = data.postPositions.front();
        double lastPost = data.postPositions.back();
        double span = lastPost - firstPost;
        int bays = static_cast<int>(data.postPositions.size()) - 1;
        double avgSpacing = span / bays;
        
        // Structural concern: posts too far apart
        double maxRecommendedSpacing = 72.0;  // 6 feet general max
        if (avgSpacing > maxRecommendedSpacing) {
            ComplianceIssue issue;
            issue.severity = ComplianceIssue::Warning;
            issue.code = rule.id;
            issue.parameter = "postSpacing";
            issue.currentValue = avgSpacing;
            issue.requiredValue = maxRecommendedSpacing;
            issue.message = QString("Post spacing %1\" may be too wide for structural integrity")
                .arg(avgSpacing, 0, 'f', 1);
            issue.recommendation = QString("Consider reducing post spacing to %1\" or less")
                .arg(maxRecommendedSpacing, 0, 'f', 0);
            issues.append(issue);
        }
        
        // Check concentrated load requirements if specified
        if (rule.minConcentratedLoad > 0) {
            ComplianceIssue issue;
            issue.severity = ComplianceIssue::Info;
            issue.code = rule.id;
            issue.parameter = "loadCapacity";
            issue.message = QString("%1 requires %2 lb concentrated load capacity")
                .arg(rule.name)
                .arg(rule.minConcentratedLoad, 0, 'f', 0);
            issue.recommendation = "Verify post/rail sections meet load requirements";
            issues.append(issue);
        }
    }
    
    return issues;
}

double ComplianceValidator::calculateClearSpacing(const HandrailPreviewData& data) const
{
    if (!data.picketsEnabled || data.picketCount <= 0) {
        return 999.0;  // No pickets = infinite opening
    }
    
    if (data.postPositions.size() < 2) {
        return 999.0;
    }
    
    double firstPost = data.postPositions.front();
    double lastPost = data.postPositions.back();
    double infillSpan = lastPost - firstPost;
    
    // Clear spacing = (total span - total picket width) / (picket count + 1)
    double totalPicketWidth = data.picketCount * data.picketWidth;
    double totalClearSpace = infillSpan - totalPicketWidth;
    double clearSpacing = totalClearSpace / (data.picketCount + 1);
    
    return clearSpacing;
}

