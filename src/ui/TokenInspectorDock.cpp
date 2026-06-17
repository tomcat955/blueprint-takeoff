#include "TokenInspectorDock.h"
#include <QHeaderView>
#include <cmath>

TokenInspectorDock::TokenInspectorDock(QWidget* parent)
    : QDockWidget(tr("Token Inspector"), parent)
{
    setObjectName("TokenInspectorDock");
    setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    setupUi();
}

void TokenInspectorDock::setupUi()
{
    m_contentWidget = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(m_contentWidget);
    mainLayout->setContentsMargins(8, 8, 8, 8);
    mainLayout->setSpacing(8);
    
    // Token info group
    m_tokenGroup = new QGroupBox(tr("Token Info"), m_contentWidget);
    auto* tokenLayout = new QVBoxLayout(m_tokenGroup);
    tokenLayout->setSpacing(4);
    
    m_tokenIdLabel = new QLabel(tr("ID: -"));
    m_textLabel = new QLabel(tr("Text: -"));
    m_textLabel->setWordWrap(true);
    m_rawTextLabel = new QLabel(tr("Raw: -"));
    m_rawTextLabel->setWordWrap(true);
    m_normalizedTextLabel = new QLabel(tr("Normalized: -"));
    m_normalizedTextLabel->setWordWrap(true);
    m_bboxLabel = new QLabel(tr("BBox: -"));
    m_angleLabel = new QLabel(tr("Angle: -"));
    
    tokenLayout->addWidget(m_tokenIdLabel);
    tokenLayout->addWidget(m_textLabel);
    tokenLayout->addWidget(m_rawTextLabel);
    tokenLayout->addWidget(m_normalizedTextLabel);
    tokenLayout->addWidget(m_bboxLabel);
    tokenLayout->addWidget(m_angleLabel);
    
    // Dimension group
    m_dimensionGroup = new QGroupBox(tr("Dimension Parsing"), m_contentWidget);
    auto* dimLayout = new QVBoxLayout(m_dimensionGroup);
    dimLayout->setSpacing(4);
    
    m_isDimensionLabel = new QLabel(tr("Is Dimension: -"));
    m_parsedInchesLabel = new QLabel(tr("Parsed Inches: -"));
    m_matchedPatternLabel = new QLabel(tr("Pattern: -"));
    m_rejectionLabel = new QLabel(tr("Rejection: -"));
    m_rejectionLabel->setStyleSheet("color: #c00;");
    
    dimLayout->addWidget(m_isDimensionLabel);
    dimLayout->addWidget(m_parsedInchesLabel);
    dimLayout->addWidget(m_matchedPatternLabel);
    dimLayout->addWidget(m_rejectionLabel);
    
    // Quality metrics group
    m_qualityGroup = new QGroupBox(tr("Quality Metrics"), m_contentWidget);
    auto* qualityLayout = new QVBoxLayout(m_qualityGroup);
    qualityLayout->setSpacing(4);
    
    m_digitCountLabel = new QLabel(tr("Digits: -"));
    m_dashCountLabel = new QLabel(tr("Dashes: -"));
    m_repeatedRunsLabel = new QLabel(tr("Repeated Runs: -"));
    m_lengthLabel = new QLabel(tr("Length: -"));
    m_hasLettersLabel = new QLabel(tr("Has Letters: -"));
    m_hasQuotesLabel = new QLabel(tr("Has Quotes: -"));
    
    qualityLayout->addWidget(m_digitCountLabel);
    qualityLayout->addWidget(m_dashCountLabel);
    qualityLayout->addWidget(m_repeatedRunsLabel);
    qualityLayout->addWidget(m_lengthLabel);
    qualityLayout->addWidget(m_hasLettersLabel);
    qualityLayout->addWidget(m_hasQuotesLabel);
    
    // Segmentation group
    m_segmentationGroup = new QGroupBox(tr("Segmentation Info"), m_contentWidget);
    auto* segLayout = new QVBoxLayout(m_segmentationGroup);
    segLayout->setSpacing(4);
    
    m_charCountLabel = new QLabel(tr("Char Count: -"));
    m_medianWidthLabel = new QLabel(tr("Median Char W: -"));
    m_medianHeightLabel = new QLabel(tr("Median Char H: -"));
    m_splitReasonLabel = new QLabel(tr("Split Reason: -"));
    m_splitReasonLabel->setStyleSheet("font-weight: bold;");
    
    segLayout->addWidget(m_charCountLabel);
    segLayout->addWidget(m_medianWidthLabel);
    segLayout->addWidget(m_medianHeightLabel);
    segLayout->addWidget(m_splitReasonLabel);
    
    // Candidates group
    m_candidatesGroup = new QGroupBox(tr("Dimension Link Candidates"), m_contentWidget);
    auto* candLayout = new QVBoxLayout(m_candidatesGroup);
    
    m_candidatesTable = new QTableWidget(0, 4, m_candidatesGroup);
    m_candidatesTable->setHorizontalHeaderLabels({tr("ID"), tr("Type"), tr("Text/Info"), tr("Score")});
    m_candidatesTable->horizontalHeader()->setStretchLastSection(true);
    m_candidatesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_candidatesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_candidatesTable->setMaximumHeight(150);
    
    connect(m_candidatesTable, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (row >= 0 && row < m_currentCandidates.size()) {
            const auto& cand = m_currentCandidates[row];
            emit candidateClicked(cand.candidateId, cand.type);
        }
    });
    
    candLayout->addWidget(m_candidatesTable);
    
    // Add all groups to main layout
    mainLayout->addWidget(m_tokenGroup);
    mainLayout->addWidget(m_dimensionGroup);
    mainLayout->addWidget(m_qualityGroup);
    mainLayout->addWidget(m_segmentationGroup);
    mainLayout->addWidget(m_candidatesGroup);
    mainLayout->addStretch();
    
    // Wrap in scroll area
    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidget(m_contentWidget);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    
    setWidget(m_scrollArea);
    setMinimumWidth(280);
    
    // Initially hide candidates section
    m_candidatesGroup->setVisible(false);
}

void TokenInspectorDock::showToken(const TokenInfo& info)
{
    m_currentToken = info;
    updateDisplay();
}

void TokenInspectorDock::showCandidates(const QVector<CandidateInfo>& candidates)
{
    m_currentCandidates = candidates;
    
    m_candidatesTable->setRowCount(candidates.size());
    for (int i = 0; i < candidates.size(); ++i) {
        const auto& cand = candidates[i];
        m_candidatesTable->setItem(i, 0, new QTableWidgetItem(QString::number(cand.candidateId)));
        m_candidatesTable->setItem(i, 1, new QTableWidgetItem(cand.type));
        m_candidatesTable->setItem(i, 2, new QTableWidgetItem(cand.text));
        m_candidatesTable->setItem(i, 3, new QTableWidgetItem(QString::number(cand.score, 'f', 3)));
    }
    
    m_candidatesGroup->setVisible(!candidates.isEmpty());
}

void TokenInspectorDock::clear()
{
    m_currentToken = TokenInfo();
    m_currentCandidates.clear();
    
    m_tokenIdLabel->setText(tr("ID: -"));
    m_textLabel->setText(tr("Text: -"));
    m_rawTextLabel->setText(tr("Raw: -"));
    m_normalizedTextLabel->setText(tr("Normalized: -"));
    m_bboxLabel->setText(tr("BBox: -"));
    m_angleLabel->setText(tr("Angle: -"));
    
    m_isDimensionLabel->setText(tr("Is Dimension: -"));
    m_parsedInchesLabel->setText(tr("Parsed Inches: -"));
    m_matchedPatternLabel->setText(tr("Pattern: -"));
    m_rejectionLabel->setText(tr("Rejection: -"));
    
    m_digitCountLabel->setText(tr("Digits: -"));
    m_dashCountLabel->setText(tr("Dashes: -"));
    m_repeatedRunsLabel->setText(tr("Repeated Runs: -"));
    m_lengthLabel->setText(tr("Length: -"));
    m_hasLettersLabel->setText(tr("Has Letters: -"));
    m_hasQuotesLabel->setText(tr("Has Quotes: -"));
    
    m_charCountLabel->setText(tr("Char Count: -"));
    m_medianWidthLabel->setText(tr("Median Char W: -"));
    m_medianHeightLabel->setText(tr("Median Char H: -"));
    m_splitReasonLabel->setText(tr("Split Reason: -"));
    m_splitReasonLabel->setStyleSheet("font-weight: bold;");
    
    m_candidatesTable->setRowCount(0);
    m_candidatesGroup->setVisible(false);
}

void TokenInspectorDock::updateDisplay()
{
    const auto& t = m_currentToken;
    
    m_tokenIdLabel->setText(tr("ID: %1").arg(t.tokenId));
    m_textLabel->setText(tr("Text: \"%1\"").arg(t.text));
    m_rawTextLabel->setText(tr("Raw: \"%1\"").arg(t.rawText));
    m_normalizedTextLabel->setText(tr("Normalized: \"%1\"").arg(t.normalizedText));
    m_bboxLabel->setText(tr("BBox: %1").arg(bboxToString(t.bbox)));
    m_angleLabel->setText(tr("Angle: %1").arg(angleToString(t.angle)));
    
    // Dimension info
    QString isDimStr = t.isDimension ? tr("YES") : tr("NO");
    if (t.isDimension) {
        m_isDimensionLabel->setStyleSheet("color: #080; font-weight: bold;");
    } else {
        m_isDimensionLabel->setStyleSheet("");
    }
    m_isDimensionLabel->setText(tr("Is Dimension: %1").arg(isDimStr));
    
    if (t.isDimension) {
        m_parsedInchesLabel->setText(tr("Parsed Inches: %1\" (%2')").arg(
            QString::number(t.parsedInches, 'f', 2),
            QString::number(t.parsedInches / 12.0, 'f', 2)));
        m_matchedPatternLabel->setText(tr("Pattern: %1").arg(t.matchedPattern));
    } else {
        m_parsedInchesLabel->setText(tr("Parsed Inches: -"));
        m_matchedPatternLabel->setText(tr("Pattern: -"));
    }
    
    if (!t.rejectionReason.isEmpty()) {
        m_rejectionLabel->setText(tr("REJECTED: %1").arg(t.rejectionReason));
        m_rejectionLabel->setVisible(true);
    } else {
        m_rejectionLabel->setVisible(false);
    }
    
    // Quality metrics
    m_digitCountLabel->setText(tr("Digits: %1").arg(t.digitCount));
    m_dashCountLabel->setText(tr("Dashes: %1").arg(t.dashCount));
    m_repeatedRunsLabel->setText(tr("Repeated Runs: %1").arg(t.repeatedCharRuns));
    m_lengthLabel->setText(tr("Length: %1 chars").arg(t.length));
    m_hasLettersLabel->setText(tr("Has Letters: %1").arg(t.hasLetters ? tr("YES") : tr("NO")));
    m_hasQuotesLabel->setText(tr("Has Quotes: %1").arg(t.hasQuotes ? tr("YES") : tr("NO")));
    
    // Segmentation info
    m_charCountLabel->setText(tr("Char Count: %1").arg(t.charCount));
    m_medianWidthLabel->setText(tr("Median Char W: %1 px").arg(QString::number(t.medianCharWidth, 'f', 1)));
    m_medianHeightLabel->setText(tr("Median Char H: %1 px").arg(QString::number(t.medianCharHeight, 'f', 1)));
    
    if (!t.splitReason.isEmpty()) {
        m_splitReasonLabel->setText(tr("Split Reason: %1").arg(t.splitReason));
        // Color code the split reason
        if (t.splitReason == "AngleMismatch") {
            m_splitReasonLabel->setStyleSheet("font-weight: bold; color: #f80;");
        } else if (t.splitReason == "LargeGap") {
            m_splitReasonLabel->setStyleSheet("font-weight: bold; color: #08f;");
        } else if (t.splitReason == "JitterJump") {
            m_splitReasonLabel->setStyleSheet("font-weight: bold; color: #f0f;");
        } else if (t.splitReason == "AreaExpansion") {
            m_splitReasonLabel->setStyleSheet("font-weight: bold; color: #f00;");
        } else {
            m_splitReasonLabel->setStyleSheet("font-weight: bold;");
        }
    } else {
        m_splitReasonLabel->setText(tr("Split Reason: -"));
        m_splitReasonLabel->setStyleSheet("font-weight: bold;");
    }
}

QString TokenInspectorDock::angleToString(double radians) const
{
    double degrees = radians * 180.0 / M_PI;
    QString bucket;
    
    if (std::abs(radians) < 0.1) {
        bucket = tr("horizontal");
    } else if (std::abs(radians - M_PI / 2.0) < 0.1 || std::abs(radians + M_PI / 2.0) < 0.1) {
        bucket = tr("vertical");
    } else {
        bucket = tr("rotated");
    }
    
    return tr("%1° (%2 rad) [%3]").arg(
        QString::number(degrees, 'f', 1),
        QString::number(radians, 'f', 3),
        bucket);
}

QString TokenInspectorDock::bboxToString(const QRectF& bbox) const
{
    return tr("(%1, %2) %3×%4").arg(
        QString::number(bbox.x(), 'f', 1),
        QString::number(bbox.y(), 'f', 1),
        QString::number(bbox.width(), 'f', 1),
        QString::number(bbox.height(), 'f', 1));
}

