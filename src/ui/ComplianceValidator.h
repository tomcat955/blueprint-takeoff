#ifndef COMPLIANCEVALIDATOR_H
#define COMPLIANCEVALIDATOR_H

#include "HandrailPresets.h"
#include "HandrailPreviewWidget.h"
#include <QList>
#include <QString>

/**
 * @brief Validates handrail parameters against building code requirements.
 * 
 * Takes handrail configuration data and checks it against one or more
 * code rulesets (IBC, ADA, OSHA, IRC). Returns a detailed compliance
 * result with any violations or warnings.
 */
class ComplianceValidator {
public:
    ComplianceValidator();
    
    /**
     * @brief Validate handrail data against specified codes.
     * @param data The handrail configuration to validate
     * @param codeIds List of code IDs to check (e.g., ["IBC_2021", "ADA"])
     * @return ComplianceResult with all issues found
     */
    ComplianceResult validate(const HandrailPreviewData& data, 
                              const QStringList& codeIds) const;
    
    /**
     * @brief Validate against a preset's applied codes.
     * @param data The handrail configuration to validate
     * @param presetId The preset ID to get codes from
     * @return ComplianceResult with all issues found
     */
    ComplianceResult validateAgainstPreset(const HandrailPreviewData& data,
                                            const QString& presetId) const;
    
    /**
     * @brief Check a single code ruleset.
     */
    QList<ComplianceIssue> checkCodeRule(const HandrailPreviewData& data,
                                          const CodeRuleSet& rule) const;
    
private:
    // Individual check methods
    QList<ComplianceIssue> checkHeight(const HandrailPreviewData& data, 
                                        const CodeRuleSet& rule) const;
    QList<ComplianceIssue> checkOpenings(const HandrailPreviewData& data, 
                                          const CodeRuleSet& rule) const;
    QList<ComplianceIssue> checkMidRail(const HandrailPreviewData& data, 
                                         const CodeRuleSet& rule) const;
    QList<ComplianceIssue> checkGraspability(const HandrailPreviewData& data, 
                                              const CodeRuleSet& rule) const;
    QList<ComplianceIssue> checkPostSpacing(const HandrailPreviewData& data, 
                                             const CodeRuleSet& rule) const;
    
    // Helper to calculate actual clear spacing between pickets
    double calculateClearSpacing(const HandrailPreviewData& data) const;
};

#endif // COMPLIANCEVALIDATOR_H

