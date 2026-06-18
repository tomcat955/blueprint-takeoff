#include "PropertiesDock.h"
#include "../core/DesignationRank.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QKeyEvent>

PropertiesDock::PropertiesDock(QWidget* parent)
    : QDockWidget("Properties", parent)
    , m_container(nullptr)
    , m_formLayout(nullptr)
    , m_noSelectionLabel(nullptr)
    , m_designationEdit(nullptr)
    , m_designationCompleter(nullptr)
    , m_designationModel(nullptr)
    , m_pickShapeButton(nullptr)
    , m_suggestButton(nullptr)
    , m_qtySpinBox(nullptr)
    , m_notesEdit(nullptr)
    , m_infoLabel(nullptr)
    , m_measuredLengthLabel(nullptr)
    , m_ocrLengthLabel(nullptr)
    , m_ocrConfidenceLabel(nullptr)
    , m_useMeasuredRadio(nullptr)
    , m_useOcrRadio(nullptr)
    , m_lengthSourceGroup(nullptr)
    , m_highlightOcrButton(nullptr)
    , m_correctOcrButton(nullptr)
    , m_ocrSection(nullptr)
    , m_lengthLabel(nullptr)
    , m_weightLabel(nullptr)
    , m_costLabel(nullptr)
    , m_currentItemId(-1)
    , m_currentShapeId(-1)
    , m_cachedQty(1)
    , m_cachedLengthFeet(0.0)
    , m_cachedLengthSource(LengthSource::Measured)
    , m_cachedMeasuredLengthIn(0.0)
    , m_cachedOcrInches(0.0)
    , m_cachedOcrConfidence(0.0)
    , m_updatingFields(false)
{
    setupUi();
    clearSelection();
}

PropertiesDock::~PropertiesDock()
{
}

void PropertiesDock::setupUi()
{
    // Main container
    m_container = new QWidget(this);
    QVBoxLayout* mainLayout = new QVBoxLayout(m_container);
    mainLayout->setContentsMargins(10, 10, 10, 10);

    // "No selection" label
    m_noSelectionLabel = new QLabel("No item selected", m_container);
    m_noSelectionLabel->setAlignment(Qt::AlignCenter);
    m_noSelectionLabel->setStyleSheet("color: gray; font-style: italic;");
    mainLayout->addWidget(m_noSelectionLabel);

    // Form layout for fields
    m_formLayout = new QFormLayout();
    m_formLayout->setLabelAlignment(Qt::AlignRight);
    mainLayout->addLayout(m_formLayout);

    // Info label
    m_infoLabel = new QLabel(m_container);
    m_infoLabel->setStyleSheet("font-weight: bold; margin-bottom: 10px;");
    m_formLayout->addRow(m_infoLabel);

    // Designation with autocomplete and Pick button
    QWidget* designationWidget = new QWidget(m_container);
    QHBoxLayout* designationLayout = new QHBoxLayout(designationWidget);
    designationLayout->setContentsMargins(0, 0, 0, 0);
    designationLayout->setSpacing(4);
    
    m_designationEdit = new QLineEdit(designationWidget);
    m_designationEdit->setPlaceholderText("e.g. W14X90");
    
    // Setup autocomplete
    m_designationModel = new QStringListModel(this);
    m_designationCompleter = new QCompleter(m_designationModel, this);
    m_designationCompleter->setCaseSensitivity(Qt::CaseInsensitive);
    // We feed the model an already relevance-ranked, already-filtered list as the
    // user types (see onDesignationTextEdited), so the completer must NOT re-sort
    // or re-filter it — Unfiltered shows the model rows in our order, closest first.
    m_designationCompleter->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    m_designationCompleter->setMaxVisibleItems(12);
    m_designationEdit->setCompleter(m_designationCompleter);
    
    designationLayout->addWidget(m_designationEdit, 1);
    
    m_pickShapeButton = new QPushButton("Pick...", designationWidget);
    m_pickShapeButton->setToolTip("Pick from AISC shapes database");
    m_pickShapeButton->setMaximumWidth(50);
    designationLayout->addWidget(m_pickShapeButton);
    
    m_formLayout->addRow("Designation:", designationWidget);
    // textEdited = user-driven only (no signals from setText programmatic).
    connect(m_designationEdit, &QLineEdit::textEdited,
            this, &PropertiesDock::onDesignationTextEdited);
    connect(m_designationCompleter, QOverload<const QString&>::of(&QCompleter::activated),
            this, &PropertiesDock::onDesignationSelected);
    connect(m_pickShapeButton, &QPushButton::clicked,
            this, &PropertiesDock::onPickShapeClicked);
    // Catch Enter (= Apply) and Escape (= Revert) directly in the line edit.
    m_designationEdit->installEventFilter(this);

    // Suggest from nearby text button
    m_suggestButton = new QPushButton("Suggest from PDF text...", m_container);
    m_suggestButton->setToolTip("Find steel callouts near this measurement on the PDF");
    m_formLayout->addRow("", m_suggestButton);
    connect(m_suggestButton, &QPushButton::clicked,
            this, &PropertiesDock::onSuggestFromNearbyClicked);

    // Quantity spinbox (multiplier for total length / weight / cost)
    m_qtySpinBox = new QSpinBox(m_container);
    m_qtySpinBox->setRange(1, 9999);
    m_qtySpinBox->setValue(1);
    m_qtySpinBox->setToolTip("Number of identical pieces this measurement represents.\n"
                             "Total length, weight, and cost in the quote are multiplied by this.\n"
                             "Press the Update button below to commit changes.");
    m_formLayout->addRow("Qty:", m_qtySpinBox);
    connect(m_qtySpinBox, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &PropertiesDock::onQtyEdited);
    m_qtySpinBox->installEventFilter(this);

    // Notes (multiline)
    m_notesEdit = new QTextEdit(m_container);
    m_notesEdit->setPlaceholderText("Enter notes...");
    m_notesEdit->setMaximumHeight(60);
    m_formLayout->addRow("Notes:", m_notesEdit);
    connect(m_notesEdit, &QTextEdit::textChanged, this, &PropertiesDock::onNotesEdited);

    // --- Update / Revert controls for the draft buffer ---
    QHBoxLayout* commitRow = new QHBoxLayout();
    commitRow->setSpacing(6);
    m_applyButton = new QPushButton("Update", m_container);
    m_applyButton->setToolTip("Commit your edits to the selected item. (Enter)");
    m_applyButton->setEnabled(false);
    m_applyButton->setDefault(true);
    m_applyButton->setStyleSheet(
        "QPushButton:enabled { background-color: #2a7; color: white; font-weight: bold; }"
        "QPushButton:disabled { color: #888; }");
    connect(m_applyButton, &QPushButton::clicked, this, &PropertiesDock::onApplyClicked);

    m_revertButton = new QPushButton("Revert", m_container);
    m_revertButton->setToolTip("Discard your edits and reload the last saved values. (Esc)");
    m_revertButton->setEnabled(false);
    connect(m_revertButton, &QPushButton::clicked, this, &PropertiesDock::onRevertClicked);

    m_dirtyHintLabel = new QLabel("", m_container);
    m_dirtyHintLabel->setStyleSheet("color: #856404; font-style: italic;");
    commitRow->addWidget(m_dirtyHintLabel, 1);
    commitRow->addWidget(m_applyButton);
    commitRow->addWidget(m_revertButton);
    m_formLayout->addRow("", commitRow);

    // Separator line
    QFrame* line = new QFrame(m_container);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    mainLayout->addWidget(line);

    // ========================================================================
    // Length Source Section (OCR vs Measured)
    // ========================================================================
    QLabel* lengthHeader = new QLabel("Length for Pricing", m_container);
    lengthHeader->setStyleSheet("font-weight: bold; color: #555;");
    mainLayout->addWidget(lengthHeader);

    m_ocrSection = new QWidget(m_container);
    QVBoxLayout* ocrLayout = new QVBoxLayout(m_ocrSection);
    ocrLayout->setContentsMargins(0, 0, 0, 0);
    ocrLayout->setSpacing(4);

    // Measured length display with radio
    QHBoxLayout* measuredRow = new QHBoxLayout();
    m_useMeasuredRadio = new QRadioButton("Use Measured:", m_ocrSection);
    m_useMeasuredRadio->setChecked(true);
    m_measuredLengthLabel = new QLabel("--", m_ocrSection);
    measuredRow->addWidget(m_useMeasuredRadio);
    measuredRow->addWidget(m_measuredLengthLabel, 1);
    ocrLayout->addLayout(measuredRow);

    // OCR length display with radio
    QHBoxLayout* ocrRow = new QHBoxLayout();
    m_useOcrRadio = new QRadioButton("Use OCR:", m_ocrSection);
    m_ocrLengthLabel = new QLabel("--", m_ocrSection);
    m_ocrLengthLabel->setStyleSheet("color: #2a7;");
    ocrRow->addWidget(m_useOcrRadio);
    ocrRow->addWidget(m_ocrLengthLabel, 1);
    ocrLayout->addLayout(ocrRow);

    // OCR confidence and buttons
    QHBoxLayout* ocrInfoRow = new QHBoxLayout();
    m_ocrConfidenceLabel = new QLabel("", m_ocrSection);
    m_ocrConfidenceLabel->setStyleSheet("color: gray; font-size: 10px;");
    m_highlightOcrButton = new QPushButton("Highlight", m_ocrSection);
    m_highlightOcrButton->setToolTip("Highlight OCR text location on the page");
    m_highlightOcrButton->setMaximumWidth(60);
    m_highlightOcrButton->setMaximumHeight(20);
    m_correctOcrButton = new QPushButton("Wrong?", m_ocrSection);
    m_correctOcrButton->setToolTip("Report incorrect OCR detection (helps improve accuracy)");
    m_correctOcrButton->setMaximumWidth(50);
    m_correctOcrButton->setMaximumHeight(20);
    m_correctOcrButton->setStyleSheet("QPushButton { color: #856404; background-color: #fff3cd; border: 1px solid #ffc107; } QPushButton:hover { background-color: #ffe69c; }");
    connect(m_correctOcrButton, &QPushButton::clicked, this, &PropertiesDock::onCorrectOcrClicked);
    ocrInfoRow->addWidget(m_ocrConfidenceLabel, 1);
    ocrInfoRow->addWidget(m_highlightOcrButton);
    ocrInfoRow->addWidget(m_correctOcrButton);
    ocrLayout->addLayout(ocrInfoRow);

    mainLayout->addWidget(m_ocrSection);

    // Button group for radio buttons
    m_lengthSourceGroup = new QButtonGroup(this);
    m_lengthSourceGroup->addButton(m_useMeasuredRadio, static_cast<int>(LengthSource::Measured));
    m_lengthSourceGroup->addButton(m_useOcrRadio, static_cast<int>(LengthSource::OCR));
    connect(m_lengthSourceGroup, &QButtonGroup::idClicked,
            this, &PropertiesDock::onLengthSourceChanged);
    connect(m_highlightOcrButton, &QPushButton::clicked,
            this, &PropertiesDock::onHighlightOcrClicked);

    // Separator line 2
    QFrame* line2 = new QFrame(m_container);
    line2->setFrameShape(QFrame::HLine);
    line2->setFrameShadow(QFrame::Sunken);
    mainLayout->addWidget(line2);

    // Computed values section
    QLabel* computedHeader = new QLabel("Computed Values", m_container);
    computedHeader->setStyleSheet("font-weight: bold; color: #555;");
    mainLayout->addWidget(computedHeader);

    QFormLayout* computedLayout = new QFormLayout();
    mainLayout->addLayout(computedLayout);

    m_lengthLabel = new QLabel("--", m_container);
    computedLayout->addRow("Length:", m_lengthLabel);

    m_weightLabel = new QLabel("--", m_container);
    computedLayout->addRow("Weight:", m_weightLabel);

    m_costLabel = new QLabel("--", m_container);
    m_costLabel->setStyleSheet("font-weight: bold; color: #2a7;");
    computedLayout->addRow("Material Cost:", m_costLabel);

    // Spacer
    mainLayout->addStretch();

    setWidget(m_container);
    setMinimumWidth(220);
}

void PropertiesDock::setFieldsEnabled(bool enabled)
{
    m_designationEdit->setEnabled(enabled);
    m_pickShapeButton->setEnabled(enabled);
    m_suggestButton->setEnabled(enabled);
    m_qtySpinBox->setEnabled(enabled);
    m_notesEdit->setEnabled(enabled);
    m_infoLabel->setVisible(enabled);
    m_ocrSection->setVisible(enabled);
    m_lengthLabel->setVisible(enabled);
    m_weightLabel->setVisible(enabled);
    m_costLabel->setVisible(enabled);
}

void PropertiesDock::setTakeoffItem(const TakeoffItem* item, int id)
{
    // Selecting a different item silently drops any pending unsaved edits —
    // the user has to press Update to commit. This is the whole point of the
    // dirty-buffer pattern: no silent mutations.
    if (m_hasUnsavedEdits) {
        m_hasUnsavedEdits = false;
        applyDirtyStyling();
    }

    if (!item || id < 0) {
        clearSelection();
        return;
    }

    m_currentItemId = id;
    m_currentShapeId = item->shapeId();
    m_noSelectionLabel->hide();
    setFieldsEnabled(true);

    updateFromItem(item);
}

void PropertiesDock::clearSelection()
{
    m_currentItemId = -1;
    m_currentShapeId = -1;
    m_noSelectionLabel->show();
    setFieldsEnabled(false);

    m_updatingFields = true;
    m_designationEdit->clear();
    m_qtySpinBox->setValue(1);
    m_cachedQty = 1;
    m_notesEdit->clear();
    m_infoLabel->clear();
    m_measuredLengthLabel->setText("--");
    m_ocrLengthLabel->setText("--");
    m_ocrConfidenceLabel->setText("");
    m_useMeasuredRadio->setChecked(true);
    m_useOcrRadio->setEnabled(false);
    m_highlightOcrButton->setEnabled(false);
    m_correctOcrButton->setEnabled(false);
    m_cachedOcrBbox = QRectF();
    m_cachedLengthSource = LengthSource::Measured;
    m_cachedMeasuredLengthIn = 0;
    m_cachedOcrInches = 0;
    m_cachedOcrText.clear();
    m_cachedOcrConfidence = 0;
    m_lengthLabel->setText("--");
    m_weightLabel->setText("--");
    m_costLabel->setText("--");
    m_updatingFields = false;
    m_hasUnsavedEdits = false;
    applyDirtyStyling();
}

void PropertiesDock::updateFromItem(const TakeoffItem* item)
{
    if (!item) {
        return;
    }

    m_updatingFields = true;

    // Update fields
    m_designationEdit->setText(item->designation());
    m_qtySpinBox->setValue(item->qty() > 0 ? item->qty() : 1);
    m_cachedQty = m_qtySpinBox->value();
    m_notesEdit->setPlainText(item->notes());

    // Info label
    m_infoLabel->setText(QString("%1: %2 in (%3 ft)")
        .arg(item->kindString())
        .arg(item->lengthInches(), 0, 'f', 2)
        .arg(item->lengthFeet(), 0, 'f', 2));

    // Update OCR length section
    double measuredIn = item->measuredLengthIn() > 0 ? item->measuredLengthIn() : item->lengthInches();
    m_measuredLengthLabel->setText(QString("%1 in (%2 ft)")
        .arg(measuredIn, 0, 'f', 2)
        .arg(measuredIn / 12.0, 0, 'f', 2));

    if (item->hasOcrLength()) {
        // Update label based on whether detection came from embedded PDF text or OCR
        QString labelText = item->isEmbeddedTextDetection() ? "Use PDF Text:" : "Use OCR:";
        m_useOcrRadio->setText(labelText);
        
        m_ocrLengthLabel->setText(QString("%1 in (%2 ft) \"%3\"")
            .arg(item->ocrLengthIn(), 0, 'f', 2)
            .arg(item->ocrLengthIn() / 12.0, 0, 'f', 2)
            .arg(item->ocrLengthText()));
        m_ocrConfidenceLabel->setText(QString("Confidence: %1%")
            .arg(item->ocrConfidence() * 100, 0, 'f', 0));
        m_useOcrRadio->setEnabled(true);
        m_highlightOcrButton->setEnabled(true);
        m_correctOcrButton->setEnabled(true);
        m_cachedOcrBbox = item->ocrLengthBboxPx();
        m_cachedOcrInches = item->ocrLengthIn();
        m_cachedOcrText = item->ocrLengthText();
        m_cachedOcrConfidence = item->ocrConfidence();
    } else {
        m_useOcrRadio->setText("Use PDF Text:");  // Updated label
        m_ocrLengthLabel->setText("(searching...)");
        m_ocrConfidenceLabel->setText("");
        m_useOcrRadio->setEnabled(false);
        m_highlightOcrButton->setEnabled(false);
        m_correctOcrButton->setEnabled(true);  // Still enable - user can report "missed"
        m_cachedOcrBbox = QRectF();
        m_cachedOcrInches = 0;
        m_cachedOcrText.clear();
        m_cachedOcrConfidence = 0;
    }
    
    // Cache measured length
    m_cachedMeasuredLengthIn = item->measuredLengthIn() > 0 ? item->measuredLengthIn() : item->lengthInches();

    // Set radio button based on current source
    m_cachedLengthSource = item->lengthSource();
    if (item->lengthSource() == LengthSource::OCR && item->hasOcrLength()) {
        m_useOcrRadio->setChecked(true);
    } else {
        m_useMeasuredRadio->setChecked(true);
    }

    // Cache values for change detection
    m_cachedDesignation = item->designation();
    m_cachedNotes = item->notes();
    m_cachedLengthFeet = item->getLengthForPricing() / 12.0;
    m_currentShapeId = item->shapeId();

    // Update length display to show the one being used for pricing
    m_lengthLabel->setText(QString("%1 ft").arg(m_cachedLengthFeet, 0, 'f', 2));

    m_updatingFields = false;
    m_hasUnsavedEdits = false;
    applyDirtyStyling();
}

void PropertiesDock::updateComputedValues(double wLbPerFt, double pricePerLb)
{
    if (m_currentItemId < 0) {
        return;
    }

    const int qty = m_cachedQty > 0 ? m_cachedQty : 1;
    const double totalLengthFt = m_cachedLengthFeet * qty;
    if (qty > 1) {
        m_lengthLabel->setText(QString("%1 ft (%2 ft \u00D7 %3)")
            .arg(totalLengthFt, 0, 'f', 2)
            .arg(m_cachedLengthFeet, 0, 'f', 2)
            .arg(qty));
    } else {
        m_lengthLabel->setText(QString("%1 ft").arg(totalLengthFt, 0, 'f', 2));
    }

    if (wLbPerFt > 0) {
        double weight = totalLengthFt * wLbPerFt;
        m_weightLabel->setText(QString("%1 lb @ %2 lb/ft")
            .arg(weight, 0, 'f', 1)
            .arg(wLbPerFt, 0, 'f', 2));

        if (pricePerLb > 0) {
            double cost = weight * pricePerLb;
            m_costLabel->setText(QString("$%1 @ $%2/lb")
                .arg(cost, 0, 'f', 2)
                .arg(pricePerLb, 0, 'f', 2));
        } else {
            m_costLabel->setText("Set $/lb in Quote");
        }
    } else {
        m_weightLabel->setText("Assign shape for weight");
        m_costLabel->setText("--");
    }
}

void PropertiesDock::focusDesignationField()
{
    m_designationEdit->setFocus();
    m_designationEdit->selectAll();
}

void PropertiesDock::setDesignationList(const QStringList& designations)
{
    m_allDesignations = designations;
    // Seed the model with the head of the list; it gets re-ranked to the closest
    // matches as soon as the user types (onDesignationTextEdited).
    m_designationModel->setStringList(designations.mid(0, 50));
}

// ============================================================================
// Slots
// ============================================================================

void PropertiesDock::onDesignationTextEdited(const QString& text)
{
    if (m_updatingFields || m_currentItemId < 0) return;
    // Re-rank the autocomplete so the CLOSEST match leads (exact > prefix >
    // group-prefix > substring > fuzzy) instead of the old alphabetical order
    // that buried e.g. L2X2X1/4 under the double-angle 2L2X2X1/4.
    if (m_designationModel) {
        m_designationModel->setStringList(desigrank::rank(m_allDesignations, text, 40));
    }
    recomputeDirty();
}

void PropertiesDock::onDesignationSelected(const QString& /*text*/)
{
    if (m_updatingFields || m_currentItemId < 0) return;
    // Autocomplete pick still goes into the draft — user must press Update.
    recomputeDirty();
}

void PropertiesDock::onNotesEdited()
{
    if (m_updatingFields || m_currentItemId < 0) return;
    recomputeDirty();
}

void PropertiesDock::onQtyEdited(int /*value*/)
{
    if (m_updatingFields || m_currentItemId < 0) return;
    recomputeDirty();
}

void PropertiesDock::recomputeDirty()
{
    if (m_currentItemId < 0) {
        m_hasUnsavedEdits = false;
    } else {
        const QString liveDes = m_designationEdit->text().trimmed().toUpper();
        const QString liveNotes = m_notesEdit->toPlainText();
        const int liveQty = m_qtySpinBox->value();
        m_hasUnsavedEdits =
            (liveDes != m_cachedDesignation)
            || (liveNotes != m_cachedNotes)
            || (liveQty != m_cachedQty);
    }
    applyDirtyStyling();
}

void PropertiesDock::applyDirtyStyling()
{
    // IMPORTANT: once a stylesheet sets background-color on these widgets, Qt's
    // stylesheet engine takes over their painting. We MUST also specify an
    // explicit, contrasting text color, otherwise the typed text can render in
    // an unreadable/near-invisible color against the yellow "dirty" background.
    const QString dirtyEditStyle  = "QLineEdit { background-color: #fff8c4; color: #000; }";
    const QString dirtySpinStyle  = "QSpinBox { background-color: #fff8c4; color: #000; }";
    const QString dirtyTextStyle  = "QTextEdit { background-color: #fff8c4; color: #000; }";
    const QString cleanEditStyle  = "";
    const QString cleanSpinStyle  = "";
    const QString cleanTextStyle  = "";

    const bool desDirty = m_designationEdit->text().trimmed().toUpper() != m_cachedDesignation;
    const bool qtyDirty = m_qtySpinBox->value() != m_cachedQty;
    const bool notesDirty = m_notesEdit->toPlainText() != m_cachedNotes;

    // Only re-apply a stylesheet when it actually changes. Calling setStyleSheet()
    // on every keystroke forces a full style re-polish of the widget, which (with
    // an active completer) can blank/reset the visible text mid-type.
    const QString wantEdit  = desDirty   ? dirtyEditStyle : cleanEditStyle;
    const QString wantSpin  = qtyDirty   ? dirtySpinStyle : cleanSpinStyle;
    const QString wantText  = notesDirty ? dirtyTextStyle : cleanTextStyle;

    if (m_designationEdit->styleSheet() != wantEdit) m_designationEdit->setStyleSheet(wantEdit);
    if (m_qtySpinBox->styleSheet()      != wantSpin) m_qtySpinBox->setStyleSheet(wantSpin);
    if (m_notesEdit->styleSheet()       != wantText) m_notesEdit->setStyleSheet(wantText);

    if (m_applyButton)  m_applyButton->setEnabled(m_hasUnsavedEdits);
    if (m_revertButton) m_revertButton->setEnabled(m_hasUnsavedEdits);
    if (m_dirtyHintLabel) {
        m_dirtyHintLabel->setText(m_hasUnsavedEdits ? "Unsaved edits" : QString());
    }
}

void PropertiesDock::onApplyClicked()
{
    applyEdits();
}

void PropertiesDock::onRevertClicked()
{
    revertEdits();
}

void PropertiesDock::applyEdits()
{
    if (m_currentItemId < 0 || !m_hasUnsavedEdits) return;

    // Snapshot what's about to change so we can update the cached values
    // after firing each signal. Order: designation first (changes shape too),
    // then qty, then notes.
    const QString newDesignation = m_designationEdit->text().trimmed().toUpper();
    const int newQty = m_qtySpinBox->value();
    const QString newNotes = m_notesEdit->toPlainText();

    // Normalize displayed text up front so the user sees the committed form.
    {
        m_updatingFields = true;
        m_designationEdit->setText(newDesignation);
        m_updatingFields = false;
    }

    if (newDesignation != m_cachedDesignation) {
        const QString oldDes = m_cachedDesignation;
        const int oldShapeId = m_currentShapeId;
        m_cachedDesignation = newDesignation;
        emit designationChanged(m_currentItemId, oldDes, newDesignation, oldShapeId, -1);
    }
    if (newQty != m_cachedQty) {
        const int oldQty = m_cachedQty;
        m_cachedQty = newQty;
        emit qtyChanged(m_currentItemId, oldQty, newQty);
    }
    if (newNotes != m_cachedNotes) {
        const QString oldNotes = m_cachedNotes;
        m_cachedNotes = newNotes;
        emit notesChanged(m_currentItemId, oldNotes, newNotes);
    }

    m_hasUnsavedEdits = false;
    applyDirtyStyling();
}

void PropertiesDock::revertEdits()
{
    if (m_currentItemId < 0) return;
    m_updatingFields = true;
    m_designationEdit->setText(m_cachedDesignation);
    m_qtySpinBox->setValue(m_cachedQty > 0 ? m_cachedQty : 1);
    m_notesEdit->setPlainText(m_cachedNotes);
    m_updatingFields = false;
    m_hasUnsavedEdits = false;
    applyDirtyStyling();
}

bool PropertiesDock::eventFilter(QObject* obj, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (m_hasUnsavedEdits) {
                applyEdits();
                return true;
            }
        } else if (ke->key() == Qt::Key_Escape) {
            if (m_hasUnsavedEdits) {
                revertEdits();
                return true;
            }
        }
    }
    return QDockWidget::eventFilter(obj, event);
}

void PropertiesDock::onPickShapeClicked()
{
    if (m_currentItemId >= 0) {
        emit pickShapeRequested(m_currentItemId);
    }
}

void PropertiesDock::onSuggestFromNearbyClicked()
{
    if (m_currentItemId >= 0) {
        emit suggestFromNearbyTextRequested(m_currentItemId);
    }
}

void PropertiesDock::onLengthSourceChanged()
{
    if (m_updatingFields || m_currentItemId < 0) return;

    LengthSource newSource = static_cast<LengthSource>(m_lengthSourceGroup->checkedId());
    
    if (newSource != m_cachedLengthSource) {
        LengthSource oldSource = m_cachedLengthSource;
        m_cachedLengthSource = newSource;
        emit lengthSourceChanged(m_currentItemId, oldSource, newSource);
    }
}

void PropertiesDock::onHighlightOcrClicked()
{
    if (m_currentItemId >= 0 && m_cachedOcrBbox.isValid()) {
        emit highlightOcrBboxRequested(m_currentItemId, m_cachedOcrBbox);
    }
}

void PropertiesDock::onCorrectOcrClicked()
{
    if (m_currentItemId < 0) return;
    
    // Emit signal with all the OCR context for the correction dialog
    // The search region is approximated from the OCR bbox (or use a default)
    QRectF searchRegion = m_cachedOcrBbox.isValid() 
        ? m_cachedOcrBbox.adjusted(-200, -200, 200, 200) 
        : QRectF();
    
    emit correctOcrRequested(m_currentItemId, m_cachedMeasuredLengthIn, 
                             m_cachedOcrInches, m_cachedOcrText, 
                             m_cachedOcrConfidence, searchRegion);
}
