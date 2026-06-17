#include "OcrCorrectionDialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QTextEdit>
#include <QListWidget>
#include <QPushButton>
#include <QGroupBox>
#include <QDialogButtonBox>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

OcrCorrectionDialog::OcrCorrectionDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle("Correct OCR Detection");
    setMinimumSize(500, 600);
    setupUi();
}

void OcrCorrectionDialog::setupUi()
{
    auto* mainLayout = new QVBoxLayout(this);

    // ---- Measurement Info ----
    auto* infoGroup = new QGroupBox("Measurement Info");
    auto* infoLayout = new QVBoxLayout(infoGroup);
    m_measurementInfoLabel = new QLabel("No measurement selected");
    m_measurementInfoLabel->setWordWrap(true);
    infoLayout->addWidget(m_measurementInfoLabel);
    mainLayout->addWidget(infoGroup);

    // ---- System Result ----
    auto* systemGroup = new QGroupBox("System Detection (What OCR Found)");
    auto* systemLayout = new QVBoxLayout(systemGroup);
    m_systemResultLabel = new QLabel("No OCR result");
    m_systemResultLabel->setWordWrap(true);
    m_systemResultLabel->setStyleSheet("QLabel { background-color: #fff3cd; padding: 8px; border-radius: 4px; }");
    systemLayout->addWidget(m_systemResultLabel);
    mainLayout->addWidget(systemGroup);

    // ---- Candidates Found ----
    m_candidatesGroup = new QGroupBox("All Candidates Found (click to highlight)");
    auto* candLayout = new QVBoxLayout(m_candidatesGroup);
    m_candidatesList = new QListWidget();
    m_candidatesList->setMaximumHeight(120);
    connect(m_candidatesList, &QListWidget::currentRowChanged, this, &OcrCorrectionDialog::onCandidateSelected);
    candLayout->addWidget(m_candidatesList);
    
    m_highlightBtn = new QPushButton("Highlight Selected on PDF");
    m_highlightBtn->setEnabled(false);
    connect(m_highlightBtn, &QPushButton::clicked, this, [this]() {
        int row = m_candidatesList->currentRow();
        if (row >= 0 && row < m_candidates.size()) {
            emit highlightCandidate(m_candidates[row].bboxPx);
        }
    });
    candLayout->addWidget(m_highlightBtn);
    mainLayout->addWidget(m_candidatesGroup);

    // ---- Correct Value Input ----
    auto* correctGroup = new QGroupBox("Enter Correct Value");
    auto* correctLayout = new QGridLayout(correctGroup);

    // Feet + Inches input
    correctLayout->addWidget(new QLabel("Feet-Inches:"), 0, 0);
    auto* ftInLayout = new QHBoxLayout();
    m_feetEdit = new QLineEdit();
    m_feetEdit->setPlaceholderText("ft");
    m_feetEdit->setMaximumWidth(60);
    connect(m_feetEdit, &QLineEdit::textChanged, this, &OcrCorrectionDialog::onFeetInchesChanged);
    ftInLayout->addWidget(m_feetEdit);
    ftInLayout->addWidget(new QLabel("'"));
    
    m_inchesEdit = new QLineEdit();
    m_inchesEdit->setPlaceholderText("in");
    m_inchesEdit->setMaximumWidth(60);
    connect(m_inchesEdit, &QLineEdit::textChanged, this, &OcrCorrectionDialog::onFeetInchesChanged);
    ftInLayout->addWidget(m_inchesEdit);
    ftInLayout->addWidget(new QLabel("\""));
    ftInLayout->addStretch();
    correctLayout->addLayout(ftInLayout, 0, 1);

    // OR inches only
    correctLayout->addWidget(new QLabel("OR Total Inches:"), 1, 0);
    m_inchesOnlyEdit = new QLineEdit();
    m_inchesOnlyEdit->setPlaceholderText("total inches");
    m_inchesOnlyEdit->setMaximumWidth(100);
    connect(m_inchesOnlyEdit, &QLineEdit::textChanged, this, &OcrCorrectionDialog::onInchesOnlyChanged);
    correctLayout->addWidget(m_inchesOnlyEdit, 1, 1);

    // Display computed inches
    correctLayout->addWidget(new QLabel("= Total:"), 2, 0);
    m_correctInchesLabel = new QLabel("0 inches");
    m_correctInchesLabel->setStyleSheet("font-weight: bold; color: green;");
    correctLayout->addWidget(m_correctInchesLabel, 2, 1);

    // Correct text (what it should read as)
    correctLayout->addWidget(new QLabel("Text shown:"), 3, 0);
    m_correctTextEdit = new QLineEdit();
    m_correctTextEdit->setPlaceholderText("e.g., 19'-2\"");
    correctLayout->addWidget(m_correctTextEdit, 3, 1);

    mainLayout->addWidget(correctGroup);

    // ---- Error Type ----
    auto* errorLayout = new QHBoxLayout();
    errorLayout->addWidget(new QLabel("Error Type:"));
    m_errorTypeCombo = new QComboBox();
    m_errorTypeCombo->addItem("Wrong pattern picked", "wrong_pattern");
    m_errorTypeCombo->addItem("Wrong parse/interpretation", "wrong_parse");
    m_errorTypeCombo->addItem("Missed completely", "missed");
    m_errorTypeCombo->addItem("Wrong instance/location", "location");
    m_errorTypeCombo->addItem("Other", "other");
    errorLayout->addWidget(m_errorTypeCombo);
    errorLayout->addStretch();
    mainLayout->addLayout(errorLayout);

    // ---- Notes ----
    auto* notesGroup = new QGroupBox("Additional Notes (optional)");
    auto* notesLayout = new QVBoxLayout(notesGroup);
    m_notesEdit = new QTextEdit();
    m_notesEdit->setMaximumHeight(60);
    m_notesEdit->setPlaceholderText("Any additional context about why OCR failed...");
    notesLayout->addWidget(m_notesEdit);
    mainLayout->addWidget(notesGroup);

    // ---- Buttons ----
    auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    m_saveBtn = buttonBox->button(QDialogButtonBox::Save);
    m_cancelBtn = buttonBox->button(QDialogButtonBox::Cancel);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    mainLayout->addWidget(buttonBox);
}

void OcrCorrectionDialog::setMeasurementInfo(int measurementId, const QString& pageSource,
                                              double measuredLengthIn, const QRectF& searchRegion)
{
    m_measurementId = measurementId;
    m_pageSource = pageSource;
    m_measuredLengthIn = measuredLengthIn;
    m_searchRegion = searchRegion;

    int feet = static_cast<int>(measuredLengthIn) / 12;
    int inches = static_cast<int>(measuredLengthIn) % 12;
    
    m_measurementInfoLabel->setText(
        QString("ID: %1\nMeasured: %2 in (%3' %4\")\nSearch region: (%5, %6) %7x%8")
            .arg(measurementId)
            .arg(measuredLengthIn, 0, 'f', 1)
            .arg(feet).arg(inches)
            .arg(searchRegion.x(), 0, 'f', 0)
            .arg(searchRegion.y(), 0, 'f', 0)
            .arg(searchRegion.width(), 0, 'f', 0)
            .arg(searchRegion.height(), 0, 'f', 0)
    );
}

void OcrCorrectionDialog::setSystemResult(double systemInches, const QString& systemText, double confidence)
{
    m_systemInches = systemInches;
    m_systemText = systemText;
    m_systemConfidence = confidence;

    if (systemInches <= 0) {
        m_systemResultLabel->setText("❌ No OCR dimension detected");
        m_systemResultLabel->setStyleSheet("QLabel { background-color: #f8d7da; padding: 8px; border-radius: 4px; }");
    } else {
        int feet = static_cast<int>(systemInches) / 12;
        int inches = static_cast<int>(systemInches) % 12;
        m_systemResultLabel->setText(
            QString("System found: %1 (%2' %3\")\nText: \"%4\"\nConfidence: %5%")
                .arg(systemInches, 0, 'f', 1)
                .arg(feet).arg(inches)
                .arg(systemText)
                .arg(confidence * 100, 0, 'f', 0)
        );
    }
}

void OcrCorrectionDialog::setCandidates(const QVector<Candidate>& candidates)
{
    m_candidates = candidates;
    m_candidatesList->clear();

    if (candidates.isEmpty()) {
        m_candidatesGroup->setTitle("All Candidates Found (none)");
        return;
    }

    m_candidatesGroup->setTitle(QString("All Candidates Found (%1)").arg(candidates.size()));
    
    for (const Candidate& c : candidates) {
        int feet = static_cast<int>(c.parsedInches) / 12;
        int inches = static_cast<int>(c.parsedInches) % 12;
        QString text = QString("%1 → %2 in (%3' %4\") dist=%5 score=%6")
            .arg(c.patternText)
            .arg(c.parsedInches, 0, 'f', 1)
            .arg(feet).arg(inches)
            .arg(c.distance, 0, 'f', 0)
            .arg(c.score, 0, 'f', 1);
        
        if (!c.inRegion) {
            text += " [outside region]";
        }
        
        auto* item = new QListWidgetItem(text);
        if (!c.inRegion) {
            item->setForeground(Qt::gray);
        }
        m_candidatesList->addItem(item);
    }
}

void OcrCorrectionDialog::onCandidateSelected()
{
    int row = m_candidatesList->currentRow();
    m_highlightBtn->setEnabled(row >= 0 && row < m_candidates.size());
    
    // Auto-fill the correct value from selected candidate
    if (row >= 0 && row < m_candidates.size()) {
        const Candidate& c = m_candidates[row];
        int feet = static_cast<int>(c.parsedInches) / 12;
        int inches = static_cast<int>(c.parsedInches) % 12;
        m_feetEdit->setText(QString::number(feet));
        m_inchesEdit->setText(QString::number(inches));
        m_correctTextEdit->setText(c.patternText);
        updateCorrectInchesDisplay();
    }
}

void OcrCorrectionDialog::onFeetInchesChanged()
{
    // Clear the inches-only field to avoid conflict
    m_inchesOnlyEdit->blockSignals(true);
    m_inchesOnlyEdit->clear();
    m_inchesOnlyEdit->blockSignals(false);
    updateCorrectInchesDisplay();
}

void OcrCorrectionDialog::onInchesOnlyChanged()
{
    // Clear feet/inches fields to avoid conflict
    m_feetEdit->blockSignals(true);
    m_inchesEdit->blockSignals(true);
    m_feetEdit->clear();
    m_inchesEdit->clear();
    m_feetEdit->blockSignals(false);
    m_inchesEdit->blockSignals(false);
    updateCorrectInchesDisplay();
}

void OcrCorrectionDialog::updateCorrectInchesDisplay()
{
    double total = correctInches();
    int feet = static_cast<int>(total) / 12;
    int inches = static_cast<int>(total) % 12;
    m_correctInchesLabel->setText(QString("%1 inches (%2' %3\")").arg(total, 0, 'f', 1).arg(feet).arg(inches));
}

double OcrCorrectionDialog::correctInches() const
{
    // Check inches-only first
    if (!m_inchesOnlyEdit->text().isEmpty()) {
        return m_inchesOnlyEdit->text().toDouble();
    }
    
    // Otherwise use feet + inches
    double feet = m_feetEdit->text().toDouble();
    double inches = m_inchesEdit->text().toDouble();
    return feet * 12.0 + inches;
}

QString OcrCorrectionDialog::correctText() const
{
    return m_correctTextEdit->text();
}

QString OcrCorrectionDialog::errorType() const
{
    return m_errorTypeCombo->currentData().toString();
}

QString OcrCorrectionDialog::userNotes() const
{
    return m_notesEdit->toPlainText();
}

QString OcrCorrectionDialog::candidatesJson() const
{
    QJsonArray arr;
    for (const Candidate& c : m_candidates) {
        QJsonObject obj;
        obj["pattern_text"] = c.patternText;
        obj["parsed_inches"] = c.parsedInches;
        obj["bbox"] = QJsonObject{
            {"x", c.bboxPx.x()}, {"y", c.bboxPx.y()},
            {"w", c.bboxPx.width()}, {"h", c.bboxPx.height()}
        };
        obj["distance"] = c.distance;
        obj["priority"] = c.priority;
        obj["score"] = c.score;
        obj["in_region"] = c.inRegion;
        arr.append(obj);
    }
    return QJsonDocument(arr).toJson(QJsonDocument::Compact);
}











