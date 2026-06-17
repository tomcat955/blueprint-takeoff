#ifndef TOKENINSPECTORDOCK_H
#define TOKENINSPECTORDOCK_H

#include <QDockWidget>
#include <QLabel>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QGroupBox>
#include <QTableWidget>
#include <QRectF>
#include <QString>

/**
 * @brief Detailed information about a text token for debugging.
 */
struct TokenInfo {
    int tokenId = -1;
    QString text;           // Displayed/normalized text
    QString rawText;        // Original extracted text
    QString normalizedText; // After normalization (quotes/dashes standardized)
    QRectF bbox;            // Bounding box in page coordinates
    double angle = 0.0;     // Rotation angle in radians
    bool isDimension = false;
    double parsedInches = 0.0;
    QString matchedPattern; // Which pattern matched (e.g., "feet_inches", "shorthand")
    QString rejectionReason; // If rejected by quality gate
    
    // Quality metrics
    int digitCount = 0;
    int dashCount = 0;
    int repeatedCharRuns = 0;  // Count of runs like "111" or "---"
    int length = 0;
    bool hasLetters = false;
    bool hasQuotes = false;
    
    // Segmentation info (from PdfiumTextExtractor)
    int charCount = 0;            // Number of characters in token
    double medianCharWidth = 0;   // Median character width in pixels
    double medianCharHeight = 0;  // Median character height in pixels
    QString splitReason;          // Why this token was created (angle, gap, jitter, area)
};

/**
 * @brief Information about a dimension candidate for linking.
 */
struct CandidateInfo {
    int candidateId = -1;
    QString type;           // "text" or "path"
    QString text;           // For text candidates
    QRectF bbox;
    double score = 0.0;
    double distance = 0.0;
};

/**
 * @brief Dock widget for inspecting text tokens and dimension candidates.
 * 
 * Shows detailed information about a clicked token including:
 * - Text content (raw, normalized)
 * - Bounding box and angle
 * - Dimension parsing results
 * - Quality metrics
 * - Linked candidates (if dimension)
 */
class TokenInspectorDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit TokenInspectorDock(QWidget* parent = nullptr);
    ~TokenInspectorDock() = default;

    /**
     * @brief Display information about a token.
     * @param info Token information to display
     */
    void showToken(const TokenInfo& info);

    /**
     * @brief Show dimension candidates for the current token.
     * @param candidates List of candidates with scores
     */
    void showCandidates(const QVector<CandidateInfo>& candidates);

    /**
     * @brief Clear the inspector display.
     */
    void clear();

signals:
    /**
     * @brief Emitted when user clicks a candidate in the list.
     * @param candidateId The candidate ID
     * @param type "text" or "path"
     */
    void candidateClicked(int candidateId, const QString& type);

private:
    void setupUi();
    void updateDisplay();
    QString angleToString(double radians) const;
    QString bboxToString(const QRectF& bbox) const;

    // UI Components
    QWidget* m_contentWidget;
    QScrollArea* m_scrollArea;
    
    // Token info section
    QGroupBox* m_tokenGroup;
    QLabel* m_tokenIdLabel;
    QLabel* m_textLabel;
    QLabel* m_rawTextLabel;
    QLabel* m_normalizedTextLabel;
    QLabel* m_bboxLabel;
    QLabel* m_angleLabel;
    
    // Dimension section
    QGroupBox* m_dimensionGroup;
    QLabel* m_isDimensionLabel;
    QLabel* m_parsedInchesLabel;
    QLabel* m_matchedPatternLabel;
    QLabel* m_rejectionLabel;
    
    // Quality metrics section
    QGroupBox* m_qualityGroup;
    QLabel* m_digitCountLabel;
    QLabel* m_dashCountLabel;
    QLabel* m_repeatedRunsLabel;
    QLabel* m_lengthLabel;
    QLabel* m_hasLettersLabel;
    QLabel* m_hasQuotesLabel;
    
    // Segmentation section
    QGroupBox* m_segmentationGroup;
    QLabel* m_charCountLabel;
    QLabel* m_medianWidthLabel;
    QLabel* m_medianHeightLabel;
    QLabel* m_splitReasonLabel;
    
    // Candidates section
    QGroupBox* m_candidatesGroup;
    QTableWidget* m_candidatesTable;
    
    // Current data
    TokenInfo m_currentToken;
    QVector<CandidateInfo> m_currentCandidates;
};

#endif // TOKENINSPECTORDOCK_H

