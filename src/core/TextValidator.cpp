#include "TextValidator.h"

#include <QRegularExpression>
#include <QSet>

ValidationResult TextValidator::validate(const QString& text)
{
    ValidationResult result;
    
    if (text.isEmpty()) {
        result.reason = "Empty text";
        return result;
    }
    
    // Calculate metrics
    result.charCount = text.length();
    result.wordCount = countWords(text);
    result.garbageRatio = calculateGarbageRatio(text);
    
    // Check minimum character count
    if (result.charCount < MIN_CHARS) {
        result.reason = QString("Too few characters (%1 < %2)")
            .arg(result.charCount).arg(MIN_CHARS);
        return result;
    }
    
    // Check minimum word count
    if (result.wordCount < MIN_WORDS) {
        result.reason = QString("Too few words (%1 < %2)")
            .arg(result.wordCount).arg(MIN_WORDS);
        return result;
    }
    
    // Check garbage ratio
    if (result.garbageRatio > MAX_GARBAGE_RATIO) {
        result.reason = QString("Too much garbage (%.1f%% > %.1f%%)")
            .arg(result.garbageRatio * 100).arg(MAX_GARBAGE_RATIO * 100);
        return result;
    }
    
    // Check for repeated character patterns
    if (isMostlyRepeated(text)) {
        result.reason = "Mostly repeated characters";
        return result;
    }
    
    // All checks passed
    result.isUsable = true;
    return result;
}

double TextValidator::calculateGarbageRatio(const QString& text)
{
    if (text.isEmpty()) return 1.0;
    
    int garbageCount = 0;
    
    // Characters considered "good": alphanumeric, common punctuation, whitespace
    // Common punctuation: . , ; : ! ? ' " - / ( ) [ ] = + * @ # $ % & _
    static const QString goodPunctuation = ".,;:!?'\"-/()[]{}=+*@#$%&_<>°\"'";
    
    for (const QChar& c : text) {
        if (c.isLetterOrNumber() || c.isSpace()) {
            continue;  // Good character
        }
        if (goodPunctuation.contains(c)) {
            continue;  // Good punctuation
        }
        garbageCount++;
    }
    
    return static_cast<double>(garbageCount) / text.length();
}

int TextValidator::countWords(const QString& text)
{
    if (text.isEmpty()) return 0;
    
    // Count sequences of 2+ alphanumeric characters
    QRegularExpression wordRegex("\\b\\w{2,}\\b");
    QRegularExpressionMatchIterator it = wordRegex.globalMatch(text);
    
    int count = 0;
    while (it.hasNext()) {
        it.next();
        count++;
    }
    
    return count;
}

bool TextValidator::containsBlueprintTokens(const QString& text)
{
    if (text.isEmpty()) return false;
    
    QString upper = text.toUpper();
    
    // Check for common blueprint terms
    static const QStringList blueprintTerms = {
        "SCALE", "DETAIL", "SECTION", "ELEVATION", "PLAN", "TYP", "TYPICAL",
        "BEAM", "COLUMN", "STEEL", "CONCRETE", "STRUCTURAL",
        "FLOOR", "ROOF", "FOUNDATION", "FOOTING",
        "DWG", "DRAWING", "SHEET", "REV", "REVISION",
        "NOTES", "GENERAL", "SPEC", "SPECIFICATION"
    };
    
    for (const QString& term : blueprintTerms) {
        if (upper.contains(term)) {
            return true;
        }
    }
    
    // Check for dimension-like patterns: digits with ' or "
    QRegularExpression dimPattern(R"(\d+['\"]|\d+'-\d+)");
    if (dimPattern.match(text).hasMatch()) {
        return true;
    }
    
    // Check for steel shape callouts
    QRegularExpression steelPattern(R"(W\d+[xX]\d+|C\d+[xX]|L\d+[xX]\d+|HSS\d+)");
    if (steelPattern.match(upper).hasMatch()) {
        return true;
    }
    
    return false;
}

bool TextValidator::isMostlyRepeated(const QString& text)
{
    if (text.length() < 20) return false;
    
    // Check if any single character makes up more than 50% of the text
    QHash<QChar, int> charCounts;
    for (const QChar& c : text) {
        if (!c.isSpace()) {
            charCounts[c]++;
        }
    }
    
    int nonSpaceLen = 0;
    for (const QChar& c : text) {
        if (!c.isSpace()) nonSpaceLen++;
    }
    
    if (nonSpaceLen == 0) return true;  // All whitespace
    
    for (auto it = charCounts.begin(); it != charCounts.end(); ++it) {
        if (static_cast<double>(it.value()) / nonSpaceLen > 0.5) {
            return true;  // Single char dominates
        }
    }
    
    // Check for repeated substrings (e.g., "abcabcabc")
    // Simple check: first 10 chars repeated
    if (text.length() >= 30) {
        QString sample = text.left(10);
        int repeatCount = 0;
        for (int i = 0; i < text.length() - 10; i += 10) {
            if (text.mid(i, 10) == sample) {
                repeatCount++;
            }
        }
        if (repeatCount > text.length() / 20) {
            return true;  // Pattern repeats too often
        }
    }
    
    return false;
}











