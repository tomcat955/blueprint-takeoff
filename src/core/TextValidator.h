#ifndef TEXTVALIDATOR_H
#define TEXTVALIDATOR_H

#include <QString>

/**
 * @brief Validation result for extracted PDF text.
 */
struct ValidationResult {
    bool isUsable = false;
    int charCount = 0;
    int wordCount = 0;
    double garbageRatio = 0.0;
    QString reason;  // Why validation failed (if !isUsable)
};

/**
 * @brief Validates extracted PDF text to determine if it's usable.
 * 
 * Validation criteria:
 * - Minimum character count
 * - Minimum word count
 * - Low garbage character ratio
 * - Not mostly repeated characters
 * - Contains blueprint-relevant tokens (optional)
 */
class TextValidator
{
public:
    // Validation thresholds
    static constexpr int MIN_CHARS = 30;
    static constexpr int MIN_WORDS = 8;
    static constexpr double MAX_GARBAGE_RATIO = 0.3;  // 30% max garbage

    /**
     * @brief Validate extracted text.
     * @param text The extracted text to validate
     * @return ValidationResult with isUsable flag and metrics
     */
    static ValidationResult validate(const QString& text);

    /**
     * @brief Calculate the garbage ratio in text.
     * Garbage = characters that are not alphanumeric, common punctuation, or whitespace.
     * @param text Text to analyze
     * @return Ratio of garbage characters (0.0 to 1.0)
     */
    static double calculateGarbageRatio(const QString& text);

    /**
     * @brief Count words in text.
     * @param text Text to analyze
     * @return Number of words (alphanumeric sequences of 2+ chars)
     */
    static int countWords(const QString& text);

    /**
     * @brief Check if text contains blueprint-relevant tokens.
     * Looks for: digits, quotes (for feet/inches), SCALE, DETAIL, TYP, etc.
     * @param text Text to analyze
     * @return true if text appears to be blueprint-related
     */
    static bool containsBlueprintTokens(const QString& text);

    /**
     * @brief Check if text is mostly repeated characters.
     * @param text Text to analyze
     * @return true if text appears to be garbage repetition
     */
    static bool isMostlyRepeated(const QString& text);
};

#endif // TEXTVALIDATOR_H











