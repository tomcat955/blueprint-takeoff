#include "ParametricModelingWindow.h"
#include "HandrailPreviewWidget.h"
#include "Handrail3DWidget.h"
#include "HandrailPresets.h"
#include "ComplianceValidator.h"
#include "../model/CopeSpec.h"
#include "../model/CopeSolver.h"
#include "../export/DxfWriter.h"
#include "../cad/HandrailCAD.h"
#include "../cad/OCCTViewerWidget.h"
#ifdef HAS_OPENCASCADE
#include <TopoDS_Shape.hxx>
#endif

#include <QCoreApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QSplitter>
#include <QGroupBox>
#include <QTabWidget>
#include <QMenuBar>
#include <QMenu>
#include <QAction>
#include <QMessageBox>
#include <QFileDialog>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFont>
#include <QFrame>
#include <QToolBar>
#include <QToolButton>
#include <QClipboard>
#include <QApplication>
#include <QSvgGenerator>
#include <QDebug>
#include <cmath>

ParametricModelingWindow::ParametricModelingWindow(QWidget* parent)
    : QMainWindow(parent)
{
    qDebug() << "[ParametricModelingWindow] Constructor starting";
    
    setWindowTitle("Parametric Modeling - Handrail Generator");
    setMinimumSize(1200, 800);
    
    qDebug() << "[ParametricModelingWindow] Setting up menu bar";
    setupMenuBar();
    
    qDebug() << "[ParametricModelingWindow] Setting up tool bar";
    setupToolBar();
    
    qDebug() << "[ParametricModelingWindow] Setting up UI";
    setupUI();
    
    qDebug() << "[ParametricModelingWindow] Applying default preset";
    // Apply default preset
    if (m_presetCombo && m_presetCombo->count() > 0) {
        onPresetChanged(0);
    }
    
    qDebug() << "[ParametricModelingWindow] Updating preview";
    updatePreview();
    
    qDebug() << "[ParametricModelingWindow] Constructor complete";
}

ParametricModelingWindow::~ParametricModelingWindow()
{
    if (m_modelerProcess) {
        // Disconnect signals to prevent callbacks during destruction
        disconnect(m_modelerProcess, nullptr, this, nullptr);
        m_modelerProcess->kill();
        m_modelerProcess->waitForFinished(1000);
        // Don't deleteLater() in destructor, just let Qt clean up via parent
    }
}

void ParametricModelingWindow::setupMenuBar()
{
    QMenuBar* menuBar = new QMenuBar(this);
    setMenuBar(menuBar);
    
    // File menu
    QMenu* fileMenu = menuBar->addMenu("&File");
    
    QAction* generateAction = new QAction("&Generate", this);
    generateAction->setShortcut(QKeySequence("Ctrl+G"));
    connect(generateAction, &QAction::triggered, this, &ParametricModelingWindow::onGenerate);
    fileMenu->addAction(generateAction);
    
    fileMenu->addSeparator();
    
    QAction* exportPngAction = new QAction("Export as &PNG...", this);
    exportPngAction->setShortcut(QKeySequence("Ctrl+E"));
    connect(exportPngAction, &QAction::triggered, this, &ParametricModelingWindow::onExportPNG);
    fileMenu->addAction(exportPngAction);
    
    QAction* exportSvgAction = new QAction("Export as &SVG...", this);
    connect(exportSvgAction, &QAction::triggered, this, &ParametricModelingWindow::onExportSVG);
    fileMenu->addAction(exportSvgAction);
    
    QAction* copyAction = new QAction("&Copy to Clipboard", this);
    copyAction->setShortcut(QKeySequence::Copy);
    connect(copyAction, &QAction::triggered, this, &ParametricModelingWindow::onCopyToClipboard);
    fileMenu->addAction(copyAction);
    
    fileMenu->addSeparator();
    
    QAction* closeAction = new QAction("&Close", this);
    closeAction->setShortcut(QKeySequence::Close);
    connect(closeAction, &QAction::triggered, this, &QMainWindow::close);
    fileMenu->addAction(closeAction);
    
    // View menu
    QMenu* viewMenu = menuBar->addMenu("&View");
    
    QAction* zoomInAction = new QAction("Zoom &In", this);
    zoomInAction->setShortcut(QKeySequence::ZoomIn);
    connect(zoomInAction, &QAction::triggered, this, &ParametricModelingWindow::onZoomIn);
    viewMenu->addAction(zoomInAction);
    
    QAction* zoomOutAction = new QAction("Zoom &Out", this);
    zoomOutAction->setShortcut(QKeySequence::ZoomOut);
    connect(zoomOutAction, &QAction::triggered, this, &ParametricModelingWindow::onZoomOut);
    viewMenu->addAction(zoomOutAction);
    
    QAction* zoomFitAction = new QAction("Zoom to &Fit", this);
    zoomFitAction->setShortcut(QKeySequence("Ctrl+0"));
    connect(zoomFitAction, &QAction::triggered, this, &ParametricModelingWindow::onZoomFit);
    viewMenu->addAction(zoomFitAction);
}

void ParametricModelingWindow::setupToolBar()
{
    m_viewToolBar = new QToolBar("View Controls", this);
    m_viewToolBar->setMovable(false);
    m_viewToolBar->setIconSize(QSize(20, 20));
    addToolBar(Qt::TopToolBarArea, m_viewToolBar);
    
    // Zoom controls
    QToolButton* zoomOutBtn = new QToolButton();
    zoomOutBtn->setText("-");
    zoomOutBtn->setToolTip("Zoom Out (Ctrl+-)");
    zoomOutBtn->setFixedSize(28, 28);
    connect(zoomOutBtn, &QToolButton::clicked, this, &ParametricModelingWindow::onZoomOut);
    m_viewToolBar->addWidget(zoomOutBtn);
    
    m_zoomLabel = new QLabel("100%");
    m_zoomLabel->setFixedWidth(50);
    m_zoomLabel->setAlignment(Qt::AlignCenter);
    m_zoomLabel->setStyleSheet("font-weight: bold; color: #555;");
    m_viewToolBar->addWidget(m_zoomLabel);
    
    QToolButton* zoomInBtn = new QToolButton();
    zoomInBtn->setText("+");
    zoomInBtn->setToolTip("Zoom In (Ctrl++)");
    zoomInBtn->setFixedSize(28, 28);
    connect(zoomInBtn, &QToolButton::clicked, this, &ParametricModelingWindow::onZoomIn);
    m_viewToolBar->addWidget(zoomInBtn);
    
    QToolButton* zoomFitBtn = new QToolButton();
    zoomFitBtn->setText("Fit");
    zoomFitBtn->setToolTip("Zoom to Fit (Ctrl+0)");
    zoomFitBtn->setFixedSize(36, 28);
    connect(zoomFitBtn, &QToolButton::clicked, this, &ParametricModelingWindow::onZoomFit);
    m_viewToolBar->addWidget(zoomFitBtn);
    
    m_viewToolBar->addSeparator();
    
    // Compliance indicator
    m_complianceIcon = new QLabel();
    m_complianceIcon->setFixedSize(20, 20);
    m_complianceIcon->setStyleSheet("font-size: 14px;");
    m_viewToolBar->addWidget(m_complianceIcon);
    
    m_complianceLabel = new QLabel("Compliant");
    m_complianceLabel->setStyleSheet("color: #27ae60; font-weight: bold; padding: 0 8px;");
    m_viewToolBar->addWidget(m_complianceLabel);
    
    m_viewToolBar->addSeparator();
    
    // Export buttons
    QToolButton* exportPngBtn = new QToolButton();
    exportPngBtn->setText("PNG");
    exportPngBtn->setToolTip("Export as PNG");
    connect(exportPngBtn, &QToolButton::clicked, this, &ParametricModelingWindow::onExportPNG);
    m_viewToolBar->addWidget(exportPngBtn);
    
    QToolButton* copyBtn = new QToolButton();
    copyBtn->setText("Copy");
    copyBtn->setToolTip("Copy to Clipboard (Ctrl+C)");
    connect(copyBtn, &QToolButton::clicked, this, &ParametricModelingWindow::onCopyToClipboard);
    m_viewToolBar->addWidget(copyBtn);
    
    m_viewToolBar->addSeparator();
    
    // Selection info
    m_selectionInfoLabel = new QLabel("");
    m_selectionInfoLabel->setStyleSheet("color: #666; padding: 0 10px;");
    m_viewToolBar->addWidget(m_selectionInfoLabel);
    
    // Spacer
    QWidget* spacer = new QWidget();
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_viewToolBar->addWidget(spacer);
    
    // Help text
    QLabel* helpLabel = new QLabel("Scroll to zoom | Ctrl+drag to pan | Click to select");
    helpLabel->setStyleSheet("color: #888; font-size: 11px;");
    m_viewToolBar->addWidget(helpLabel);
}

void ParametricModelingWindow::populatePresetCombo()
{
    if (!m_presetCombo) return;
    
    m_presetCombo->clear();
    
    HandrailPresetLibrary& library = HandrailPresetLibrary::instance();
    QStringList categories = library.presetCategories();
    
    for (const QString& category : categories) {
        // Add category header (disabled)
        m_presetCombo->addItem(QString("--- %1 ---").arg(category), "");
        int idx = m_presetCombo->count() - 1;
        m_presetCombo->setItemData(idx, QVariant(0), Qt::UserRole - 1);  // Disable
        
        // Add presets in this category
        QList<HandrailPreset> presets = library.presetsInCategory(category);
        for (const HandrailPreset& preset : presets) {
            m_presetCombo->addItem(preset.name, preset.id);
        }
    }
    
    // Select first actual preset (skip header)
    if (m_presetCombo->count() > 1) {
        m_presetCombo->setCurrentIndex(1);
    }
}

void ParametricModelingWindow::onPresetChanged(int index)
{
    if (!m_presetCombo || index < 0) return;
    
    QString presetId = m_presetCombo->itemData(index).toString();
    if (presetId.isEmpty()) return;  // Category header
    
    applyPreset(presetId);
}

void ParametricModelingWindow::applyPreset(const QString& presetId)
{
    HandrailPresetLibrary& library = HandrailPresetLibrary::instance();
    auto presetOpt = library.presetById(presetId);
    
    if (!presetOpt) return;
    
    // Guard against null widgets (can happen during construction)
    if (!m_railHeightSpin || !m_maxPostSpacingSpin || !m_endPostOffsetSpin ||
        !m_midRailHeightSpin || !m_maxClearSpacingSpin || !m_topRailEnabledCheck ||
        !m_midRailEnabledCheck || !m_picketsEnabledCheck) {
        qWarning() << "[ParametricModelingWindow] applyPreset called before widgets initialized";
        return;
    }
    
    const HandrailPreset& preset = *presetOpt;
    m_currentPresetId = presetId;
    
    // Block signals during preset application
    m_railHeightSpin->blockSignals(true);
    m_maxPostSpacingSpin->blockSignals(true);
    m_endPostOffsetSpin->blockSignals(true);
    m_midRailHeightSpin->blockSignals(true);
    m_maxClearSpacingSpin->blockSignals(true);
    m_topRailEnabledCheck->blockSignals(true);
    m_midRailEnabledCheck->blockSignals(true);
    m_picketsEnabledCheck->blockSignals(true);
    
    // Apply default values
    m_railHeightSpin->setValue(preset.defaultHeight);
    m_railHeightSpin->setRange(preset.heightRange.min, preset.heightRange.max);
    
    m_maxPostSpacingSpin->setValue(preset.postSpacingRange.defaultValue);
    m_maxPostSpacingSpin->setRange(preset.postSpacingRange.min, preset.postSpacingRange.max);
    
    m_endPostOffsetSpin->setValue(preset.defaultEndPostOffset);
    
    m_midRailHeightSpin->setValue(preset.defaultMidRailHeight);
    
    m_maxClearSpacingSpin->setValue(preset.picketSpacingRange.defaultValue);
    m_maxClearSpacingSpin->setRange(preset.picketSpacingRange.min, preset.picketSpacingRange.max);
    
    m_topRailEnabledCheck->setChecked(preset.topRailEnabled);
    m_midRailEnabledCheck->setChecked(preset.midRailEnabled);
    m_picketsEnabledCheck->setChecked(preset.picketsEnabled);
    
    // Apply profile selections from preset
    if (m_postProfileCombo) {
        int idx = m_postProfileCombo->findData(preset.defaultPostProfile);
        if (idx >= 0) m_postProfileCombo->setCurrentIndex(idx);
    }
    if (m_topRailProfileCombo) {
        int idx = m_topRailProfileCombo->findData(preset.defaultTopRailProfile);
        if (idx >= 0) m_topRailProfileCombo->setCurrentIndex(idx);
    }
    if (m_midRailProfileCombo) {
        int idx = m_midRailProfileCombo->findData(preset.defaultMidRailProfile);
        if (idx >= 0) m_midRailProfileCombo->setCurrentIndex(idx);
    }
    if (m_picketProfileCombo) {
        int idx = m_picketProfileCombo->findData(preset.defaultPicketProfile);
        if (idx >= 0) m_picketProfileCombo->setCurrentIndex(idx);
    }
    if (m_basePlateCombo) {
        int idx = m_basePlateCombo->findData(preset.defaultBasePlateTemplate);
        if (idx >= 0) m_basePlateCombo->setCurrentIndex(idx);
    }
    
    // Restore signals
    m_railHeightSpin->blockSignals(false);
    m_maxPostSpacingSpin->blockSignals(false);
    m_endPostOffsetSpin->blockSignals(false);
    m_midRailHeightSpin->blockSignals(false);
    m_maxClearSpacingSpin->blockSignals(false);
    m_topRailEnabledCheck->blockSignals(false);
    m_midRailEnabledCheck->blockSignals(false);
    m_picketsEnabledCheck->blockSignals(false);
    
    // Lock/unlock parameters based on preset
    lockParametersForPreset(preset);
    
    // Update preview and compliance
    updatePreview();
    updateComplianceStatus();
}

void ParametricModelingWindow::lockParametersForPreset(const HandrailPreset& preset)
{
    if (!m_railHeightSpin || !m_midRailEnabledCheck) return;
    
    // Lock height if specified
    m_railHeightSpin->setEnabled(!preset.heightLocked);
    if (preset.heightLocked) {
        m_railHeightSpin->setStyleSheet("background-color: #f0f0f0;");
        m_railHeightSpin->setToolTip("Locked by code requirement");
    } else {
        m_railHeightSpin->setStyleSheet("");
        m_railHeightSpin->setToolTip("");
    }
    
    // For OSHA, mid-rail is required
    HandrailPresetLibrary& library = HandrailPresetLibrary::instance();
    for (const QString& codeId : preset.appliedCodes) {
        auto ruleOpt = library.codeRuleById(codeId);
        if (ruleOpt && ruleOpt->requiresMidRail) {
            m_midRailEnabledCheck->setEnabled(false);
            m_midRailEnabledCheck->setChecked(true);
            m_midRailEnabledCheck->setToolTip("Required by " + ruleOpt->name);
        }
    }
}

void ParametricModelingWindow::unlockAllParameters()
{
    m_railHeightSpin->setEnabled(true);
    m_railHeightSpin->setStyleSheet("");
    m_railHeightSpin->setToolTip("");
    
    m_midRailEnabledCheck->setEnabled(true);
    m_midRailEnabledCheck->setToolTip("");
}

void ParametricModelingWindow::updateComplianceStatus()
{
    // Guard against null widgets
    if (!m_complianceIcon || !m_complianceLabel) {
        return;
    }
    
    if (m_currentPresetId.isEmpty()) {
        m_complianceIcon->setText("");
        m_complianceLabel->setText("No preset");
        m_complianceLabel->setStyleSheet("color: #888;");
        return;
    }
    
    ComplianceValidator validator;
    HandrailPreviewData data = calculatePreviewData();
    ComplianceResult result = validator.validateAgainstPreset(data, m_currentPresetId);
    
    // Update toolbar indicators
    if (result.hasErrors) {
        m_complianceIcon->setText("\u26A0");  // Warning sign
        m_complianceLabel->setText("Non-Compliant");
        m_complianceLabel->setStyleSheet("color: #e74c3c; font-weight: bold;");
    } else if (result.hasWarnings) {
        m_complianceIcon->setText("\u26A0");
        m_complianceLabel->setText("Warnings");
        m_complianceLabel->setStyleSheet("color: #f39c12; font-weight: bold;");
    } else {
        m_complianceIcon->setText("\u2713");  // Checkmark
        m_complianceLabel->setText("Compliant");
        m_complianceLabel->setStyleSheet("color: #27ae60; font-weight: bold;");
    }
    
    // Update compliance list
    if (m_complianceList) {
        m_complianceList->clear();
        
        for (const ComplianceIssue& issue : result.issues) {
            QListWidgetItem* item = new QListWidgetItem();
            
            QString icon;
            QColor textColor;
            switch (issue.severity) {
                case ComplianceIssue::Error:
                    icon = "\u2716 ";  // X mark
                    textColor = QColor("#e74c3c");
                    break;
                case ComplianceIssue::Warning:
                    icon = "\u26A0 ";  // Warning
                    textColor = QColor("#f39c12");
                    break;
                default:
                    icon = "\u2139 ";  // Info
                    textColor = QColor("#3498db");
                    break;
            }
            
            item->setText(icon + issue.message);
            item->setForeground(textColor);
            item->setToolTip(issue.recommendation);
            m_complianceList->addItem(item);
        }
        
        // Show/hide compliance panel based on issues
        if (m_compliancePanel) {
            m_compliancePanel->setVisible(!result.issues.isEmpty());
        }
    }
}

void ParametricModelingWindow::setupUI()
{
    QWidget* centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);
    
    QHBoxLayout* mainLayout = new QHBoxLayout(centralWidget);
    mainLayout->setContentsMargins(10, 10, 10, 10);
    mainLayout->setSpacing(10);
    
    // Left side - Input panel
    QWidget* inputPanel = new QWidget();
    inputPanel->setMaximumWidth(380);
    inputPanel->setMinimumWidth(320);
    QVBoxLayout* inputLayout = new QVBoxLayout(inputPanel);
    inputLayout->setContentsMargins(0, 0, 0, 0);
    inputLayout->setSpacing(6);
    
    // === Preset Selector (at top) ===
    QGroupBox* presetGroup = new QGroupBox("Style Preset");
    presetGroup->setStyleSheet(
        "QGroupBox { font-weight: bold; background-color: #e8f4f8; border: 1px solid #b8d4e3; border-radius: 4px; margin-top: 8px; padding-top: 8px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; }"
    );
    QVBoxLayout* presetLayout = new QVBoxLayout(presetGroup);
    
    m_presetCombo = new QComboBox();
    m_presetCombo->setMinimumHeight(28);
    m_presetCombo->setStyleSheet("QComboBox { font-size: 12px; }");
    connect(m_presetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ParametricModelingWindow::onPresetChanged);
    presetLayout->addWidget(m_presetCombo);
    
    populatePresetCombo();
    
    inputLayout->addWidget(presetGroup);
    
    // Scroll area for inputs
    QScrollArea* scrollArea = new QScrollArea();
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    
    QWidget* scrollContent = new QWidget();
    QVBoxLayout* scrollLayout = new QVBoxLayout(scrollContent);
    scrollLayout->setSpacing(8);
    
    // === Basic Parameters ===
    QGroupBox* basicGroup = new QGroupBox("Dimensions");
    basicGroup->setStyleSheet("QGroupBox { font-weight: bold; }");
    QFormLayout* basicForm = new QFormLayout(basicGroup);
    basicForm->setSpacing(5);
    
    m_nameEdit = new QLineEdit("HR-1");
    basicForm->addRow("Name:", m_nameEdit);
    
    m_runLengthSpin = new QDoubleSpinBox();
    m_runLengthSpin->setRange(12, 9999);
    m_runLengthSpin->setValue(240);
    m_runLengthSpin->setSuffix(" in");
    m_runLengthSpin->setDecimals(2);
    connect(m_runLengthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &ParametricModelingWindow::updatePreview);
    basicForm->addRow("Run Length:", m_runLengthSpin);
    
    m_railHeightSpin = new QDoubleSpinBox();
    m_railHeightSpin->setRange(24, 60);
    m_railHeightSpin->setValue(42);
    m_railHeightSpin->setSuffix(" in");
    connect(m_railHeightSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), [this](double) {
        updatePreview();
        updateComplianceStatus();
    });
    basicForm->addRow("Rail Height:", m_railHeightSpin);
    
    m_maxPostSpacingSpin = new QDoubleSpinBox();
    m_maxPostSpacingSpin->setRange(12, 96);
    m_maxPostSpacingSpin->setValue(48);
    m_maxPostSpacingSpin->setSuffix(" in");
    connect(m_maxPostSpacingSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &ParametricModelingWindow::updatePreview);
    basicForm->addRow("Max Post Spacing:", m_maxPostSpacingSpin);
    
    m_endPostOffsetSpin = new QDoubleSpinBox();
    m_endPostOffsetSpin->setRange(0, 24);
    m_endPostOffsetSpin->setValue(4);
    m_endPostOffsetSpin->setSuffix(" in");
    connect(m_endPostOffsetSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &ParametricModelingWindow::updatePreview);
    basicForm->addRow("End Post Offset:", m_endPostOffsetSpin);
    
    scrollLayout->addWidget(basicGroup);
    
    // === Post Configuration ===
    QGroupBox* postGroup = new QGroupBox("Post");
    QFormLayout* postForm = new QFormLayout(postGroup);
    postForm->setSpacing(5);
    
    m_postProfileCombo = new QComboBox();
    HandrailPresetLibrary& lib = HandrailPresetLibrary::instance();
    // Include both HSS tubes and pipes for posts - wider range for various applications
    for (const auto& profile : lib.allProfiles()) {
        if ((profile.type == "HSS" || profile.type == "PIPE") && 
            profile.nominalSize >= 1.0 && profile.nominalSize <= 3.0) {
            m_postProfileCombo->addItem(profile.displayName, profile.id);
        }
    }
    connect(m_postProfileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ParametricModelingWindow::updatePreview);
    postForm->addRow("Profile:", m_postProfileCombo);
    
    m_postCutLengthSpin = new QDoubleSpinBox();
    m_postCutLengthSpin->setRange(24, 120);
    m_postCutLengthSpin->setValue(42);
    m_postCutLengthSpin->setSuffix(" in");
    postForm->addRow("Cut Length:", m_postCutLengthSpin);
    
    scrollLayout->addWidget(postGroup);
    
    // === Rails Configuration ===
    QGroupBox* railGroup = new QGroupBox("Rails");
    QVBoxLayout* railLayout = new QVBoxLayout(railGroup);
    
    QHBoxLayout* topRailRow = new QHBoxLayout();
    m_topRailEnabledCheck = new QCheckBox("Top Rail");
    m_topRailEnabledCheck->setChecked(true);
    connect(m_topRailEnabledCheck, &QCheckBox::toggled, this, &ParametricModelingWindow::updatePreview);
    topRailRow->addWidget(m_topRailEnabledCheck);
    m_topRailProfileCombo = new QComboBox();
    for (const auto& profile : lib.profilesByType("PIPE")) {
        m_topRailProfileCombo->addItem(profile.displayName, profile.id);
    }
    topRailRow->addWidget(m_topRailProfileCombo);
    railLayout->addLayout(topRailRow);
    
    QHBoxLayout* midRailRow = new QHBoxLayout();
    m_midRailEnabledCheck = new QCheckBox("Mid Rail");
    m_midRailEnabledCheck->setChecked(false);
    connect(m_midRailEnabledCheck, &QCheckBox::toggled, [this](bool) {
        updatePreview();
        updateComplianceStatus();
    });
    midRailRow->addWidget(m_midRailEnabledCheck);
    m_midRailProfileCombo = new QComboBox();
    for (const auto& profile : lib.allProfiles()) {
        // Include HSS tubes and pipes suitable for mid rail (1" to 1.5" nominal)
        if ((profile.type == "HSS" || profile.type == "PIPE") && 
            profile.nominalSize >= 1.0 && profile.nominalSize <= 1.5) {
            m_midRailProfileCombo->addItem(profile.displayName, profile.id);
        }
    }
    midRailRow->addWidget(m_midRailProfileCombo);
    railLayout->addLayout(midRailRow);
    
    QHBoxLayout* midHeightRow = new QHBoxLayout();
    midHeightRow->addSpacing(20);
    QLabel* midHeightLabel = new QLabel("Height:");
    midHeightRow->addWidget(midHeightLabel);
    m_midRailHeightSpin = new QDoubleSpinBox();
    m_midRailHeightSpin->setRange(12, 36);
    m_midRailHeightSpin->setValue(21);
    m_midRailHeightSpin->setSuffix(" in");
    connect(m_midRailHeightSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &ParametricModelingWindow::updatePreview);
    midHeightRow->addWidget(m_midRailHeightSpin);
    midHeightRow->addStretch();
    railLayout->addLayout(midHeightRow);
    
    // Corner/Connection Method
    QHBoxLayout* cornerMethodRow = new QHBoxLayout();
    QLabel* cornerMethodLabel = new QLabel("Corner Method:");
    cornerMethodLabel->setToolTip("How rail sections connect at posts and corners");
    cornerMethodRow->addWidget(cornerMethodLabel);
    m_cornerMethodCombo = new QComboBox();
    m_cornerMethodCombo->addItem("Weld-in 45° Elbows", static_cast<int>(RailCornerMethod::WELD_ELBOWS));
    m_cornerMethodCombo->addItem("Bent Pipe", static_cast<int>(RailCornerMethod::BENT_PIPE));
    m_cornerMethodCombo->addItem("Miter & Weld", static_cast<int>(RailCornerMethod::MITER_WELD));
    m_cornerMethodCombo->setToolTip(
        "Corner connection methods for top rail:\n"
        "• Weld-in Elbows: Prefabricated 45° elbows (factory fittings)\n"
        "• Bent Pipe: Pipe bent on bender - no weld at corner\n"
        "• Miter & Weld: Cut mitered angles and weld\n\n"
        "Note: Mid-rail to post connections are always coped (fishmouth cut)"
    );
    connect(m_cornerMethodCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ParametricModelingWindow::updatePreview);
    cornerMethodRow->addWidget(m_cornerMethodCombo);
    cornerMethodRow->addStretch();
    railLayout->addLayout(cornerMethodRow);
    
    scrollLayout->addWidget(railGroup);
    
    // === Pickets Configuration ===
    QGroupBox* picketGroup = new QGroupBox("Pickets / Infill");
    QVBoxLayout* picketLayout = new QVBoxLayout(picketGroup);
    
    m_picketsEnabledCheck = new QCheckBox("Enable Pickets");
    m_picketsEnabledCheck->setChecked(true);
    connect(m_picketsEnabledCheck, &QCheckBox::toggled, [this](bool) {
        updatePreview();
        updateComplianceStatus();
    });
    picketLayout->addWidget(m_picketsEnabledCheck);
    
    QFormLayout* picketForm = new QFormLayout();
    picketForm->setSpacing(5);
    
    m_picketProfileCombo = new QComboBox();
    for (const auto& profile : lib.profilesByType("SQUARE")) {
        m_picketProfileCombo->addItem(profile.displayName, profile.id);
    }
    picketForm->addRow("Profile:", m_picketProfileCombo);
    
    m_picketWidthSpin = new QDoubleSpinBox();
    m_picketWidthSpin->setRange(0.25, 2);
    m_picketWidthSpin->setValue(0.5);
    m_picketWidthSpin->setSuffix(" in");
    m_picketWidthSpin->setDecimals(3);
    connect(m_picketWidthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), [this](double) {
        updatePreview();
        updateComplianceStatus();
    });
    picketForm->addRow("Width:", m_picketWidthSpin);
    
    m_maxClearSpacingSpin = new QDoubleSpinBox();
    m_maxClearSpacingSpin->setRange(1, 6);
    m_maxClearSpacingSpin->setValue(4);
    m_maxClearSpacingSpin->setSuffix(" in");
    connect(m_maxClearSpacingSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), [this](double) {
        updatePreview();
        updateComplianceStatus();
    });
    picketForm->addRow("Max Clear:", m_maxClearSpacingSpin);
    
    picketLayout->addLayout(picketForm);
    scrollLayout->addWidget(picketGroup);
    
    // === Base Plate Configuration ===
    QGroupBox* basePlateGroup = new QGroupBox("Base Plates");
    QVBoxLayout* basePlateLayout = new QVBoxLayout(basePlateGroup);
    
    m_basePlateEnabledCheck = new QCheckBox("Enable Base Plates");
    m_basePlateEnabledCheck->setChecked(true);
    connect(m_basePlateEnabledCheck, &QCheckBox::toggled, this, &ParametricModelingWindow::updatePreview);
    basePlateLayout->addWidget(m_basePlateEnabledCheck);
    
    QFormLayout* basePlateForm = new QFormLayout();
    m_basePlateCombo = new QComboBox();
    for (const auto& bp : lib.allBasePlates()) {
        m_basePlateCombo->addItem(bp.displayName, bp.id);
    }
    basePlateForm->addRow("Template:", m_basePlateCombo);
    basePlateLayout->addLayout(basePlateForm);
    
    scrollLayout->addWidget(basePlateGroup);
    
    // === Compliance Panel ===
    m_compliancePanel = new QWidget();
    QVBoxLayout* compliancePanelLayout = new QVBoxLayout(m_compliancePanel);
    compliancePanelLayout->setContentsMargins(0, 0, 0, 0);
    
    QLabel* complianceTitle = new QLabel("Code Compliance Issues");
    complianceTitle->setStyleSheet("font-weight: bold; color: #c0392b; padding: 4px;");
    compliancePanelLayout->addWidget(complianceTitle);
    
    m_complianceList = new QListWidget();
    m_complianceList->setMaximumHeight(100);
    m_complianceList->setStyleSheet(
        "QListWidget { border: 1px solid #e74c3c; background-color: #fdf2f2; }"
        "QListWidget::item { padding: 4px; }"
    );
    compliancePanelLayout->addWidget(m_complianceList);
    
    m_compliancePanel->setVisible(false);  // Hidden by default
    scrollLayout->addWidget(m_compliancePanel);
    
    scrollLayout->addStretch();
    scrollArea->setWidget(scrollContent);
    inputLayout->addWidget(scrollArea);
    
    // Generate button
    m_generateBtn = new QPushButton("Generate Cut List && DXF");
    m_generateBtn->setStyleSheet(
        "QPushButton {"
        "  background-color: #27ae60;"
        "  color: white;"
        "  font-size: 13px;"
        "  font-weight: bold;"
        "  padding: 10px;"
        "  border: none;"
        "  border-radius: 5px;"
        "}"
        "QPushButton:hover { background-color: #219a52; }"
        "QPushButton:pressed { background-color: #1e8449; }"
    );
    connect(m_generateBtn, &QPushButton::clicked, this, &ParametricModelingWindow::onGenerate);
    inputLayout->addWidget(m_generateBtn);
    
    mainLayout->addWidget(inputPanel);
    
    // Right side - Preview and Output
    QSplitter* rightSplitter = new QSplitter(Qt::Vertical);
    
    // Top: Preview views in tabs (2D and 3D)
    QTabWidget* previewTabs = new QTabWidget();
    previewTabs->setTabPosition(QTabWidget::South);
    previewTabs->setStyleSheet(
        "QTabWidget::pane { border: 1px solid #ccc; }"
        "QTabBar::tab { padding: 6px 16px; }"
        "QTabBar::tab:selected { background: white; border-bottom: 2px solid #3498db; }"
    );
    
    // 2D Views Tab
    QWidget* views2DContainer = new QWidget();
    QVBoxLayout* views2DLayout = new QVBoxLayout(views2DContainer);
    views2DLayout->setContentsMargins(0, 0, 0, 0);
    views2DLayout->setSpacing(0);
    
    QSplitter* viewSplitter = new QSplitter(Qt::Vertical);
    viewSplitter->setStyleSheet("QSplitter::handle { background: #ddd; height: 3px; }");
    
    // Plan View (top-down)
    m_planView = new HandrailPreviewWidget(HandrailPreviewWidget::PlanView);
    m_planView->setMinimumHeight(150);
    connect(m_planView, &HandrailPreviewWidget::zoomChanged, this, &ParametricModelingWindow::onZoomChanged);
    connect(m_planView, &HandrailPreviewWidget::elementSelected, this, &ParametricModelingWindow::onElementSelected);
    connect(m_planView, &HandrailPreviewWidget::postDragged, this, &ParametricModelingWindow::onPostDragged);
    connect(m_planView, &HandrailPreviewWidget::runLengthChanged, this, &ParametricModelingWindow::onRunLengthDragged);
    viewSplitter->addWidget(m_planView);
    
    // Elevation View (side)
    m_elevationView = new HandrailPreviewWidget(HandrailPreviewWidget::ElevationView);
    m_elevationView->setMinimumHeight(200);
    connect(m_elevationView, &HandrailPreviewWidget::zoomChanged, this, &ParametricModelingWindow::onZoomChanged);
    connect(m_elevationView, &HandrailPreviewWidget::elementSelected, this, &ParametricModelingWindow::onElementSelected);
    viewSplitter->addWidget(m_elevationView);
    
    viewSplitter->setSizes({180, 320});
    views2DLayout->addWidget(viewSplitter);
    
    previewTabs->addTab(views2DContainer, "2D Views");
    
    // 3D View Tab
    m_3dView = new Handrail3DWidget();
    previewTabs->addTab(m_3dView, "3D Preview");
    
    // Add OpenCASCADE viewer if available
    m_cadBuilder = new HandrailCAD();
    if (m_cadBuilder->initialize()) {
        m_occtViewer = new OCCTViewerWidget();
        m_occtViewer->initialize();
        previewTabs->addTab(m_occtViewer, "CAD View (OCCT)");
    } else {
        m_outputLog->append("OpenCASCADE not available - CAD features disabled");
    }
    
    rightSplitter->addWidget(previewTabs);
    
    // Bottom: Output log
    QWidget* outputPanel = new QWidget();
    QVBoxLayout* outputLayout = new QVBoxLayout(outputPanel);
    outputLayout->setContentsMargins(0, 0, 0, 0);
    outputLayout->setSpacing(4);
    
    QLabel* outputLabel = new QLabel("Output Log");
    outputLabel->setStyleSheet("font-weight: bold; color: #666; padding: 4px;");
    outputLayout->addWidget(outputLabel);
    
    m_outputLog = new QTextEdit();
    m_outputLog->setReadOnly(true);
    m_outputLog->setFont(QFont("Consolas", 9));
    m_outputLog->setStyleSheet("background-color: #1e1e1e; color: #d4d4d4; border: 1px solid #333;");
    m_outputLog->setMaximumHeight(180);
    outputLayout->addWidget(m_outputLog);
    
    // Status bar area
    QHBoxLayout* statusLayout = new QHBoxLayout();
    
    m_statusLabel = new QLabel("Ready");
    m_statusLabel->setStyleSheet("color: #666; padding: 5px;");
    statusLayout->addWidget(m_statusLabel);
    
    statusLayout->addStretch();
    
    m_openOutputBtn = new QPushButton("Open Output Folder");
    m_openOutputBtn->setEnabled(false);
    connect(m_openOutputBtn, &QPushButton::clicked, this, &ParametricModelingWindow::onOpenOutput);
    statusLayout->addWidget(m_openOutputBtn);
    
    outputLayout->addLayout(statusLayout);
    
    rightSplitter->addWidget(outputPanel);
    rightSplitter->setSizes({520, 180});
    
    mainLayout->addWidget(rightSplitter, 1);
}

void ParametricModelingWindow::onZoomIn()
{
    if (m_planView) m_planView->zoomIn();
    if (m_elevationView) m_elevationView->zoomIn();
}

void ParametricModelingWindow::onZoomOut()
{
    if (m_planView) m_planView->zoomOut();
    if (m_elevationView) m_elevationView->zoomOut();
}

void ParametricModelingWindow::onZoomFit()
{
    if (m_planView) m_planView->zoomToFit();
    if (m_elevationView) m_elevationView->zoomToFit();
}

void ParametricModelingWindow::onZoomChanged(double zoom)
{
    if (m_zoomLabel) {
        m_zoomLabel->setText(QString("%1%").arg(static_cast<int>(zoom * 100)));
    }
}

void ParametricModelingWindow::onExportPNG()
{
    QString fileName = QFileDialog::getSaveFileName(this, "Export as PNG",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/handrail_preview.png",
        "PNG Images (*.png)");
    
    if (fileName.isEmpty()) return;
    
    int width = 1600;
    int planHeight = 400;
    int elevHeight = 600;
    int totalHeight = planHeight + elevHeight + 20;
    
    QPixmap combined(width, totalHeight);
    combined.fill(Qt::white);
    
    QPainter painter(&combined);
    
    if (m_planView) {
        QPixmap planPixmap = m_planView->renderToPixmap(width, planHeight, 150);
        painter.drawPixmap(0, 0, planPixmap);
    }
    
    painter.setPen(QPen(QColor(200, 200, 200), 2));
    painter.drawLine(0, planHeight + 10, width, planHeight + 10);
    
    if (m_elevationView) {
        QPixmap elevPixmap = m_elevationView->renderToPixmap(width, elevHeight, 150);
        painter.drawPixmap(0, planHeight + 20, elevPixmap);
    }
    
    painter.end();
    
    if (combined.save(fileName)) {
        m_statusLabel->setText("Exported: " + fileName);
        m_statusLabel->setStyleSheet("color: #27ae60; font-weight: bold;");
    } else {
        QMessageBox::warning(this, "Export Failed", "Could not save image to:\n" + fileName);
    }
}

void ParametricModelingWindow::onExportSVG()
{
    QString fileName = QFileDialog::getSaveFileName(this, "Export as SVG",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/handrail_preview.svg",
        "SVG Files (*.svg)");
    
    if (fileName.isEmpty()) return;
    
    QSvgGenerator generator;
    generator.setFileName(fileName);
    generator.setSize(QSize(800, 500));
    generator.setViewBox(QRect(0, 0, 800, 500));
    generator.setTitle("Handrail Elevation View");
    
    QPainter painter(&generator);
    painter.setRenderHint(QPainter::Antialiasing);
    
    if (m_elevationView) {
        QPixmap pixmap = m_elevationView->renderToPixmap(800, 500, 96);
        painter.drawPixmap(0, 0, pixmap);
    }
    
    painter.end();
    
    m_statusLabel->setText("Exported: " + fileName);
    m_statusLabel->setStyleSheet("color: #27ae60; font-weight: bold;");
}

void ParametricModelingWindow::onCopyToClipboard()
{
    if (!m_elevationView) return;
    
    QPixmap pixmap = m_elevationView->renderToPixmap(800, 500, 96);
    QApplication::clipboard()->setPixmap(pixmap);
    
    m_statusLabel->setText("Copied to clipboard");
    m_statusLabel->setStyleSheet("color: #27ae60; font-weight: bold;");
}

void ParametricModelingWindow::onElementSelected(const HitTestResult& element)
{
    if (m_selectionInfoLabel) {
        if (element.type != HitTestResult::None) {
            QString typeStr;
            switch (element.type) {
                case HitTestResult::Post: typeStr = QString("Post %1").arg(element.index + 1); break;
                case HitTestResult::TopRail: typeStr = "Top Rail"; break;
                case HitTestResult::MidRail: typeStr = "Mid Rail"; break;
                case HitTestResult::Picket: typeStr = QString("Picket %1").arg(element.index + 1); break;
                case HitTestResult::BasePlate: typeStr = "Base Plate"; break;
                case HitTestResult::Baseline: typeStr = "Run End"; break;
                default: typeStr = ""; break;
            }
            m_selectionInfoLabel->setText("Selected: " + typeStr);
        } else {
            m_selectionInfoLabel->setText("");
        }
    }
}

void ParametricModelingWindow::onPostDragged(int index, double newPosition)
{
    if (m_selectionInfoLabel) {
        m_selectionInfoLabel->setText(QString("Post %1: %2\"").arg(index + 1).arg(newPosition, 0, 'f', 1));
    }
    
    if (index == 0) {
        m_endPostOffsetSpin->blockSignals(true);
        m_endPostOffsetSpin->setValue(newPosition);
        m_endPostOffsetSpin->blockSignals(false);
    }
}

void ParametricModelingWindow::onRunLengthDragged(double newLength)
{
    m_runLengthSpin->blockSignals(true);
    m_runLengthSpin->setValue(newLength);
    m_runLengthSpin->blockSignals(false);
    
    if (m_elevationView) {
        HandrailPreviewData data = calculatePreviewData();
        m_elevationView->setData(data);
    }
    
    if (m_selectionInfoLabel) {
        m_selectionInfoLabel->setText(QString("Run Length: %1\"").arg(newLength, 0, 'f', 1));
    }
}

HandrailPreviewData ParametricModelingWindow::calculatePreviewData()
{
    HandrailPreviewData data;
    
    // Guard against null widgets
    if (!m_runLengthSpin || !m_endPostOffsetSpin || !m_maxPostSpacingSpin ||
        !m_railHeightSpin || !m_topRailEnabledCheck || !m_midRailEnabledCheck ||
        !m_midRailHeightSpin || !m_picketsEnabledCheck || !m_basePlateEnabledCheck ||
        !m_picketWidthSpin || !m_maxClearSpacingSpin) {
        qWarning() << "[ParametricModelingWindow] calculatePreviewData called before widgets initialized";
        return data;
    }
    
    double L = m_runLengthSpin->value();
    double E = m_endPostOffsetSpin->value();
    double Smax = m_maxPostSpacingSpin->value();
    
    data.runLengthIn = L;
    data.railHeightIn = m_railHeightSpin->value();
    data.endPostOffsetIn = E;
    data.topRailEnabled = m_topRailEnabledCheck->isChecked();
    data.midRailEnabled = m_midRailEnabledCheck->isChecked();
    data.midRailHeightIn = m_midRailHeightSpin->value();
    data.picketsEnabled = m_picketsEnabledCheck->isChecked();
    data.basePlatesEnabled = m_basePlateEnabledCheck->isChecked();
    data.picketWidth = m_picketWidthSpin->value();
    
    // Get profile dimensions from library
    HandrailPresetLibrary& lib = HandrailPresetLibrary::instance();
    
    // Post profile
    if (m_postProfileCombo) {
        QString postProfileId = m_postProfileCombo->currentData().toString();
        auto postProfile = lib.profileById(postProfileId);
        if (postProfile) {
            data.postWidth = postProfile->outerDimension;
            data.postWallThickness = postProfile->wallThickness;
        } else {
            data.postWidth = 2.0;
            data.postWallThickness = 0.154;
        }
    }
    
    // Top rail profile
    if (m_topRailProfileCombo) {
        QString topRailProfileId = m_topRailProfileCombo->currentData().toString();
        auto topRailProfile = lib.profileById(topRailProfileId);
        if (topRailProfile) {
            data.topRailDiameter = topRailProfile->outerDimension;
        } else {
            data.topRailDiameter = 1.9;  // Default 1.5" Sch40
        }
    }
    
    // Mid rail profile
    if (m_midRailProfileCombo) {
        QString midRailProfileId = m_midRailProfileCombo->currentData().toString();
        auto midRailProfile = lib.profileById(midRailProfileId);
        if (midRailProfile) {
            data.midRailDiameter = midRailProfile->outerDimension;
        } else {
            data.midRailDiameter = 1.66;  // Default 1.25" Sch40
        }
    }
    
    // Construction type flags - ALL sections are separate parts
    data.topRailSectioned = true;    // Top rail sections are separate (joined at posts)
    data.midRailSectioned = true;    // Mid rail sections are separate (coped between posts)
    
    // Corner/connection method
    if (m_cornerMethodCombo) {
        data.cornerMethod = static_cast<RailCornerMethod>(m_cornerMethodCombo->currentData().toInt());
    } else {
        data.cornerMethod = RailCornerMethod::WELD_ELBOWS;
    }
    
    // Calculate post positions
    double Lspan = L - 2 * E;
    int bays = qMax(1, static_cast<int>(std::ceil(Lspan / Smax)));
    double actualSpacing = Lspan / bays;
    int postCount = bays + 1;
    
    data.postPositions.clear();
    for (int i = 0; i < postCount; i++) {
        data.postPositions.push_back(E + i * actualSpacing);
    }
    
    // Calculate picket count
    if (data.picketsEnabled && postCount >= 2) {
        double topRailLen = data.postPositions.back() - data.postPositions.front();
        double Pw = m_picketWidthSpin->value();
        double Cmax = m_maxClearSpacingSpin->value();
        
        int picketCount = static_cast<int>(std::floor((topRailLen + Cmax) / (Pw + Cmax)));
        if (picketCount > 0) {
            double actualClear = (topRailLen - picketCount * Pw) / (picketCount + 1);
            data.picketCount = picketCount;
            data.picketSpacing = actualClear;
        }
    }
    
    return data;
}

void ParametricModelingWindow::updatePreview()
{
    HandrailPreviewData data = calculatePreviewData();
    
    if (m_planView) {
        m_planView->setData(data);
    }
    if (m_elevationView) {
        m_elevationView->setData(data);
    }
    if (m_3dView) {
        m_3dView->setData(data);
    }
}

QString ParametricModelingWindow::generateBuildSpec()
{
    QJsonObject root;
    root["schemaVersion"] = "2.0.0";
    root["jobId"] = "JOB-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    root["revision"] = 1;
    root["units"] = "in";
    root["preset"] = m_currentPresetId;
    
    QJsonArray items;
    QJsonObject item;
    
    item["type"] = "handrail";
    item["name"] = m_nameEdit->text();
    item["runLengthIn"] = m_runLengthSpin->value();
    item["railHeightIn"] = m_railHeightSpin->value();
    item["maxPostSpacingIn"] = m_maxPostSpacingSpin->value();
    item["endPostOffsetIn"] = m_endPostOffsetSpin->value();
    
    QJsonObject post;
    post["profile"] = m_postProfileCombo->currentData().toString();
    post["cutLengthIn"] = m_postCutLengthSpin->value();
    item["post"] = post;
    
    QJsonObject topRail;
    topRail["profile"] = m_topRailProfileCombo->currentData().toString();
    topRail["enabled"] = m_topRailEnabledCheck->isChecked();
    item["topRail"] = topRail;
    
    QJsonObject midRail;
    midRail["profile"] = m_midRailProfileCombo->currentData().toString();
    midRail["enabled"] = m_midRailEnabledCheck->isChecked();
    midRail["heightIn"] = m_midRailHeightSpin->value();
    item["midRail"] = midRail;
    
    QJsonObject pickets;
    pickets["enabled"] = m_picketsEnabledCheck->isChecked();
    pickets["profile"] = m_picketProfileCombo->currentData().toString();
    pickets["widthIn"] = m_picketWidthSpin->value();
    pickets["maxClearSpacingIn"] = m_maxClearSpacingSpin->value();
    item["pickets"] = pickets;
    
    QJsonObject basePlate;
    basePlate["enabled"] = m_basePlateEnabledCheck->isChecked();
    basePlate["template"] = m_basePlateCombo->currentData().toString();
    basePlate["qtyPerPost"] = 1;
    item["basePlate"] = basePlate;
    
    // Fabrication specifications (especially for S-463 pipe rail)
    QJsonObject fabrication;
    
    // Determine finish based on preset
    bool isS463 = (m_currentPresetId == "la_s463_guardrail");
    bool isOSHA = (m_currentPresetId == "industrial_osha");
    
    if (isS463) {
        fabrication["finish"] = "HDG";  // Hot-dip galvanize required
        fabrication["finishStandard"] = "ASTM A123";
    } else if (isOSHA) {
        fabrication["finish"] = "HDG";  // Recommended for industrial
        fabrication["finishStandard"] = "ASTM A123";
    } else {
        fabrication["finish"] = "PC";   // Powder coat for commercial/residential
        fabrication["finishStandard"] = "AAMA 2604";
    }
    
    fabrication["weldSpec"] = "AWS D1.1";
    
    // Corner/connection method
    QString cornerMethodStr;
    RailCornerMethod cornerMethod = RailCornerMethod::WELD_ELBOWS;
    if (m_cornerMethodCombo) {
        cornerMethod = static_cast<RailCornerMethod>(m_cornerMethodCombo->currentData().toInt());
    }
    switch (cornerMethod) {
        case RailCornerMethod::WELD_ELBOWS:
            cornerMethodStr = "WELD_45_ELBOWS";
            break;
        case RailCornerMethod::BENT_PIPE:
            cornerMethodStr = "BENT_PIPE";
            break;
        case RailCornerMethod::MITER_WELD:
            cornerMethodStr = "MITER_WELD";
            break;
    }
    fabrication["cornerMethod"] = cornerMethodStr;
    
    // Vent holes for galvanization
    QJsonObject ventHoles;
    ventHoles["required"] = isS463 || isOSHA;
    ventHoles["diameterIn"] = 0.375;  // 3/8"
    ventHoles["nearWeld"] = true;
    fabrication["ventHoles"] = ventHoles;
    
    // Expansion joints (required for runs > 40' per S-463)
    double runLength = m_runLengthSpin->value();
    QJsonArray expansionJoints;
    if (isS463 && runLength > 480.0) {  // 40' = 480"
        int jointCount = static_cast<int>(runLength / 480.0);
        for (int i = 1; i <= jointCount; i++) {
            QJsonObject joint;
            joint["positionIn"] = i * 480.0;
            joint["type"] = "slip";
            joint["maxMovementIn"] = 0.5;
            expansionJoints.append(joint);
        }
    }
    fabrication["expansionJoints"] = expansionJoints;
    
    // End caps
    QJsonObject endCaps;
    endCaps["style"] = isS463 ? "domed" : "flat";
    endCaps["material"] = "steel";
    endCaps["quantity"] = 2;  // One per end of top rail
    fabrication["endCaps"] = endCaps;
    
    // Cope angles for pipe-to-pipe connections
    QJsonObject copeSpec;
    copeSpec["topRailToPost"] = true;
    copeSpec["midRailToPost"] = m_midRailEnabledCheck->isChecked();
    copeSpec["notes"] = "Saddle cope both ends of mid rails to fit post OD";
    fabrication["cope"] = copeSpec;
    
    item["fabrication"] = fabrication;
    
    // Generate CUT LIST with all SEPARATE parts
    QJsonArray cutList;
    HandrailPreviewData previewData = calculatePreviewData();
    int bayCount = previewData.bayCount();
    double postRadius = previewData.postWidth / 2;
    
    // Posts (each is a separate part)
    for (size_t i = 0; i < previewData.postPositions.size(); i++) {
        QJsonObject part;
        part["partId"] = QString("P%1").arg(i + 1);
        part["category"] = "POST";
        part["description"] = QString("Post %1").arg(i + 1);
        part["profile"] = m_postProfileCombo->currentData().toString();
        part["lengthIn"] = m_postCutLengthSpin->value();
        part["quantity"] = 1;
        part["leftEnd"] = "SQUARE_CUT";
        part["rightEnd"] = "SQUARE_CUT";
        cutList.append(part);
    }
    
    // Top Rail sections (each bay is a SEPARATE part)
    if (m_topRailEnabledCheck->isChecked()) {
        for (int i = 0; i < bayCount; i++) {
            double x1 = previewData.postPositions[i];
            double x2 = previewData.postPositions[i + 1];
            double sectionLength = x2 - x1;  // Post center to post center
            
            QJsonObject part;
            part["partId"] = QString("TR%1").arg(i + 1);
            part["category"] = "TOP_RAIL";
            part["description"] = QString("Top Rail Section %1 (Bay %1)").arg(i + 1);
            part["profile"] = m_topRailProfileCombo->currentData().toString();
            part["lengthIn"] = sectionLength;
            part["quantity"] = 1;
            part["bayNumber"] = i + 1;
            
            // Connection types
            if (i == 0) {
                part["leftEnd"] = "END_CAP";
            } else {
                part["leftEnd"] = "BUTT_WELD";  // Welded to previous section at post
            }
            if (i == bayCount - 1) {
                part["rightEnd"] = "END_CAP";
            } else {
                part["rightEnd"] = "BUTT_WELD";  // Welded to next section at post
            }
            
            cutList.append(part);
        }
    }
    
    // Mid Rail sections (each bay is a SEPARATE part, coped at each end)
    if (m_midRailEnabledCheck->isChecked()) {
        for (int i = 0; i < bayCount; i++) {
            double x1 = previewData.postPositions[i] + postRadius;
            double x2 = previewData.postPositions[i + 1] - postRadius;
            double sectionLength = x2 - x1;  // Clear span between posts
            
            QJsonObject part;
            part["partId"] = QString("MR%1").arg(i + 1);
            part["category"] = "MID_RAIL";
            part["description"] = QString("Mid Rail Section %1 (Bay %1)").arg(i + 1);
            part["profile"] = m_midRailProfileCombo->currentData().toString();
            part["lengthIn"] = sectionLength;
            part["quantity"] = 1;
            part["bayNumber"] = i + 1;
            
            // Mid rails are always coped to fit posts
            part["leftEnd"] = "SADDLE_COPE";
            part["rightEnd"] = "SADDLE_COPE";
            part["copeToProfile"] = m_postProfileCombo->currentData().toString();
            
            cutList.append(part);
        }
    }
    
    // Fittings
    QJsonArray fittings;
    
    // End caps for top rail
    if (m_topRailEnabledCheck->isChecked()) {
        QJsonObject leftCap;
        leftCap["type"] = "END_CAP";
        leftCap["profile"] = m_topRailProfileCombo->currentData().toString();
        leftCap["style"] = isS463 ? "domed" : "flat";
        leftCap["position"] = "start";
        fittings.append(leftCap);
        
        QJsonObject rightCap;
        rightCap["type"] = "END_CAP";
        rightCap["profile"] = m_topRailProfileCombo->currentData().toString();
        rightCap["style"] = isS463 ? "domed" : "flat";
        rightCap["position"] = "end";
        fittings.append(rightCap);
    }
    
    // Base plates
    if (m_basePlateEnabledCheck->isChecked()) {
        for (size_t i = 0; i < previewData.postPositions.size(); i++) {
            QJsonObject bp;
            bp["partId"] = QString("BP%1").arg(i + 1);
            bp["category"] = "BASE_PLATE";
            bp["template"] = m_basePlateCombo->currentData().toString();
            bp["forPost"] = static_cast<int>(i + 1);
            cutList.append(bp);
        }
    }
    
    item["cutList"] = cutList;
    item["fittings"] = fittings;
    
    // Summary counts
    QJsonObject summary;
    summary["postCount"] = static_cast<int>(previewData.postPositions.size());
    summary["topRailSectionCount"] = m_topRailEnabledCheck->isChecked() ? bayCount : 0;
    summary["midRailSectionCount"] = m_midRailEnabledCheck->isChecked() ? bayCount : 0;
    summary["basePlateCount"] = m_basePlateEnabledCheck->isChecked() ? static_cast<int>(previewData.postPositions.size()) : 0;
    summary["endCapCount"] = m_topRailEnabledCheck->isChecked() ? 2 : 0;
    summary["bayCount"] = bayCount;
    item["summary"] = summary;
    
    items.append(item);
    root["items"] = items;
    
    QJsonDocument doc(root);
    return doc.toJson(QJsonDocument::Indented);
}

QString ParametricModelingWindow::findModelerExe()
{
    QStringList searchPaths = {
        "C:/Users/User/parametric-modeler/build/modeler.exe",
        QCoreApplication::applicationDirPath() + "/modeler.exe",
        QCoreApplication::applicationDirPath() + "/../parametric-modeler/build/modeler.exe",
    };
    
    for (const QString& path : searchPaths) {
        if (QFile::exists(path)) {
            return path;
        }
    }
    
    return QString();
}

void ParametricModelingWindow::onGenerate()
{
    QString modelerExe = findModelerExe();
    if (modelerExe.isEmpty()) {
        QMessageBox::warning(this, "Modeler Not Found",
            "Could not find modeler.exe.\n\n"
            "Expected location:\n"
            "C:/Users/User/parametric-modeler/build/modeler.exe\n\n"
            "Please build the parametric-modeler project first.");
        return;
    }
    
    m_outputLog->clear();
    m_outputLog->append("=== Parametric Modeler ===\n");
    m_outputLog->append("Preset: " + m_currentPresetId + "\n");
    m_outputLog->append("Executable: " + modelerExe + "\n");
    
    QString tempBase = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    m_outputDir = tempBase + "/parametric-modeler-output-" + 
                  QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    QDir().mkpath(m_outputDir);
    
    m_outputLog->append("Output: " + m_outputDir + "\n\n");
    
    QString buildspecPath = m_outputDir + "/buildspec.json";
    QString buildspec = generateBuildSpec();
    
    QFile file(buildspecPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_outputLog->append("ERROR: Could not write buildspec.json\n");
        return;
    }
    file.write(buildspec.toUtf8());
    file.close();
    
    m_outputLog->append("Running modeler...\n");
    
    m_generateBtn->setEnabled(false);
    m_statusLabel->setText("Generating...");
    m_statusLabel->setStyleSheet("color: #3498db; font-weight: bold;");
    
    if (m_modelerProcess) {
        // Disconnect signals before deleting to prevent crashes
        disconnect(m_modelerProcess, nullptr, this, nullptr);
        m_modelerProcess->kill();
        m_modelerProcess->waitForFinished(1000);
        m_modelerProcess->deleteLater();
        m_modelerProcess = nullptr;
    }
    
    m_modelerProcess = new QProcess(this);
    connect(m_modelerProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &ParametricModelingWindow::onModelerFinished);
    connect(m_modelerProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        qWarning() << "[ParametricModelingWindow] Process error:" << error;
        if (m_generateBtn) {
            m_generateBtn->setEnabled(true);
        }
        if (m_statusLabel && m_modelerProcess) {
            m_statusLabel->setText("Process error: " + m_modelerProcess->errorString());
            m_statusLabel->setStyleSheet("color: #e74c3c; font-weight: bold;");
        }
        if (m_outputLog && m_modelerProcess) {
            m_outputLog->append("\nERROR: Process failed to start: " + m_modelerProcess->errorString() + "\n");
        }
    });
    
    QStringList args;
    args << "build" << "--in" << buildspecPath << "--out" << m_outputDir;
    
    m_modelerProcess->start(modelerExe, args);
    
    // Check if process started successfully
    if (!m_modelerProcess->waitForStarted(5000)) {
        QString errorMsg = m_modelerProcess ? m_modelerProcess->errorString() : "Unknown error";
        if (m_generateBtn) {
            m_generateBtn->setEnabled(true);
        }
        if (m_statusLabel) {
            m_statusLabel->setText("Failed to start process");
            m_statusLabel->setStyleSheet("color: #e74c3c; font-weight: bold;");
        }
        if (m_outputLog) {
            m_outputLog->append("\nERROR: Failed to start modeler process: " + errorMsg + "\n");
        }
        if (m_modelerProcess) {
            m_modelerProcess->deleteLater();
            m_modelerProcess = nullptr;
        }
    }
}

void ParametricModelingWindow::onModelerFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_generateBtn) {
        m_generateBtn->setEnabled(true);
    }
    
    // Use sender() to safely identify which process finished
    // This prevents crashes if the process was deleted or replaced
    QProcess* finishedProcess = qobject_cast<QProcess*>(sender());
    if (!finishedProcess) {
        // Process was already deleted, ignore this signal
        qWarning() << "[ParametricModelingWindow] onModelerFinished called but sender is invalid";
        return;
    }
    
    // Verify this is still the current process (not a stale one)
    if (finishedProcess != m_modelerProcess) {
        qWarning() << "[ParametricModelingWindow] Ignoring finished signal from old process";
        return;
    }
    
    QString stdout_output = finishedProcess->readAllStandardOutput();
    QString stderr_output = finishedProcess->readAllStandardError();
    
    if (m_outputLog) {
        if (!stdout_output.isEmpty()) {
            m_outputLog->append("STDOUT:\n" + stdout_output + "\n");
        }
        if (!stderr_output.isEmpty()) {
            m_outputLog->append("STDERR:\n" + stderr_output + "\n");
        }
    }
    
    if (exitCode == 0 && exitStatus == QProcess::NormalExit) {
        if (m_statusLabel) {
            m_statusLabel->setText("Generation complete!");
            m_statusLabel->setStyleSheet("color: #27ae60; font-weight: bold;");
        }
        if (m_openOutputBtn) {
            m_openOutputBtn->setEnabled(true);
        }
        
        if (m_outputLog) {
            m_outputLog->append("\nSuccess!\n");
            m_outputLog->append("Generated files:\n");
            
            QDir outDir(m_outputDir);
            QStringList files = outDir.entryList(QDir::Files);
            for (const QString& f : files) {
                QFileInfo fi(outDir.filePath(f));
                m_outputLog->append(QString("  - %1 (%2 bytes)\n").arg(f).arg(fi.size()));
            }
            
            QString cutlistPath = m_outputDir + "/cutlist.csv";
            QFile cutlistFile(cutlistPath);
            if (cutlistFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                m_outputLog->append("\n=== Cut List ===\n");
                m_outputLog->append(cutlistFile.readAll());
                cutlistFile.close();
            }
        }
        
        // Generate cope profiles for pipe-to-pipe joints
        generateCopeProfiles(m_outputDir);
        
        // Generate CAD output if OpenCASCADE is available
        if (m_cadBuilder && m_cadBuilder->isAvailable()) {
            generateCADOutput(m_outputDir);
        }
        
    } else {
        if (m_statusLabel) {
            m_statusLabel->setText("Generation failed (exit code: " + QString::number(exitCode) + ")");
            m_statusLabel->setStyleSheet("color: #e74c3c; font-weight: bold;");
        }
        
        if (m_outputLog) {
            m_outputLog->append("\nFailed with exit code: " + QString::number(exitCode) + "\n");
            
            QString logPath = m_outputDir + "/modeler.log";
            QFile logFile(logPath);
            if (logFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                m_outputLog->append("\n=== Modeler Log ===\n");
                m_outputLog->append(logFile.readAll());
                logFile.close();
            }
        }
    }
}

void ParametricModelingWindow::onOpenOutput()
{
    if (!m_outputDir.isEmpty() && QDir(m_outputDir).exists()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_outputDir));
    }
}

double ParametricModelingWindow::getProfileOD(const QString& profileId) const
{
    // Standard pipe OD values (Schedule 40)
    static const QMap<QString, double> pipeODs = {
        {"0.5SCH40",  0.840},   // 1/2" pipe
        {"0.75SCH40", 1.050},   // 3/4" pipe
        {"1.0SCH40",  1.315},   // 1" pipe
        {"1.25SCH40", 1.660},   // 1-1/4" pipe
        {"1.5SCH40",  1.900},   // 1-1/2" pipe
        {"2.0SCH40",  2.375},   // 2" pipe
        {"2.5SCH40",  2.875},   // 2-1/2" pipe
        {"3.0SCH40",  3.500},   // 3" pipe
        {"4.0SCH40",  4.500},   // 4" pipe
    };
    
    // Check if it's a known pipe profile
    if (pipeODs.contains(profileId)) {
        return pipeODs[profileId];
    }
    
    // For HSS profiles, parse the size (e.g., "2x2x.125")
    if (profileId.contains("x")) {
        QStringList parts = profileId.split("x");
        if (!parts.isEmpty()) {
            bool ok;
            double size = parts[0].toDouble(&ok);
            if (ok) {
                return size;  // Use the first dimension as the "OD"
            }
        }
    }
    
    // Default fallback
    return 2.0;
}

void ParametricModelingWindow::generateCADOutput(const QString& outputDir)
{
    if (!m_cadBuilder || !m_cadBuilder->isAvailable()) {
        return;
    }
    
    HandrailPreviewData data = calculatePreviewData();
    
    // Build complete handrail assembly
    #ifdef HAS_OPENCASCADE
    TopoDS_Shape assembly = m_cadBuilder->buildHandrail(data);
    
    // Export to STEP
    QString stepPath = outputDir + "/handrail_assembly.step";
    if (m_cadBuilder->exportSTEP(assembly, stepPath)) {
        if (m_outputLog) {
            m_outputLog->append(QString("CAD: Exported STEP file: %1\n").arg(stepPath));
        }
    }
    
    // Export individual parts
    std::vector<HandrailCAD::Part> parts = m_cadBuilder->buildPartsList(data);
    for (const auto& part : parts) {
        QString labelCopy = part.label;
        QString partStepPath = outputDir + "/" + labelCopy.replace(" ", "_") + ".step";
        m_cadBuilder->exportSTEP(part.shape(), partStepPath);
    }
    
    // Update 3D viewer
    if (m_occtViewer) {
        m_occtViewer->clear();
        m_occtViewer->displayShape(assembly);
        m_occtViewer->fitAll();
    }
    #else
    Q_UNUSED(data);
    Q_UNUSED(outputDir);
    #endif
}

void ParametricModelingWindow::generateCopeProfiles(const QString& outputDir)
{
    // Get the profile ODs
    QString postProfile = m_postProfileCombo ? m_postProfileCombo->currentData().toString() : "";
    QString topRailProfile = m_topRailProfileCombo ? m_topRailProfileCombo->currentData().toString() : "";
    QString midRailProfile = m_midRailProfileCombo ? m_midRailProfileCombo->currentData().toString() : "";
    
    // Only generate copes for pipe profiles (post must be pipe)
    if (!postProfile.contains("SCH")) {
        if (m_outputLog) {
            m_outputLog->append("\nCope profiles: Skipped (post is not pipe)\n");
        }
        return;
    }
    
    double postOD = getProfileOD(postProfile);
    double topRailOD = getProfileOD(topRailProfile);
    double midRailOD = getProfileOD(midRailProfile);
    
    bool topRailEnabled = m_topRailEnabledCheck && m_topRailEnabledCheck->isChecked() && topRailProfile.contains("SCH");
    bool midRailEnabled = m_midRailEnabledCheck && m_midRailEnabledCheck->isChecked() && midRailProfile.contains("SCH");
    
    if (!topRailEnabled && !midRailEnabled) {
        if (m_outputLog) {
            m_outputLog->append("\nCope profiles: Skipped (no pipe rails enabled)\n");
        }
        return;
    }
    
    if (m_outputLog) {
        m_outputLog->append(QString("\n=== Generating Cope Profiles ===\n"));
        m_outputLog->append(QString("Post OD: %1\"\n").arg(postOD, 0, 'f', 3));
        if (topRailEnabled) {
            m_outputLog->append(QString("Top Rail OD: %1\" (posts cope to this)\n").arg(topRailOD, 0, 'f', 3));
        }
        if (midRailEnabled) {
            m_outputLog->append(QString("Mid Rail OD: %1\" (copes to posts)\n").arg(midRailOD, 0, 'f', 3));
        }
    }
    
    // Calculate bay count
    HandrailPreviewData previewData = calculatePreviewData();
    int bayCount = previewData.bayCount();
    
    // Create copes subdirectory
    QString copesDir = outputDir + "/copes";
    QDir().mkpath(copesDir);
    
    // Generate cope report data
    QJsonArray copesArray;
    int copeCount = 0;
    int warningCount = 0;
    
    // Helper lambda to generate and write a cope
    auto generateCope = [&](const QString& name, double branchOD) {
        CopeSpec spec;
        spec.mainOD = postOD;
        spec.branchOD = branchOD;
        spec.angleDeg = 90.0;
        spec.axisOffsetIn = 0.0;
        spec.clearanceIn = 0.0625;  // 1/16" standard fit
        spec.samples = 360;
        spec.name = name;
        
        QString validationError;
        if (!spec.isValid(&validationError)) {
            if (m_outputLog) {
                m_outputLog->append(QString("Warning: Invalid cope spec for %1: %2\n")
                                       .arg(name).arg(validationError));
            }
            return;
        }
        
        CopeResult result = CopeSolver::generateUnwrappedCopeProfile(spec);
        if (!result.success) return;
        
        QString dxfPath = copesDir + "/" + name + ".dxf";
        if (DxfWriter::writeCopeProfile(dxfPath, result, spec)) {
            copeCount++;
            
            QJsonObject copeJson;
            copeJson["name"] = name;
            copeJson["mainOD"] = spec.mainOD;
            copeJson["branchOD"] = spec.branchOD;
            copeJson["angleDeg"] = spec.angleDeg;
            copeJson["axisOffsetIn"] = spec.axisOffsetIn;
            copeJson["clearanceIn"] = spec.clearanceIn;
            copeJson["maxDepthIn"] = result.maxDepthIn;
            
            QJsonArray warningsArray;
            for (const QString& w : result.warnings) {
                warningsArray.append(w);
                warningCount++;
            }
            copeJson["warnings"] = warningsArray;
            copesArray.append(copeJson);
        }
    };
    
    // Generate copes for posts (tops cope to top rail)
    int postCount = static_cast<int>(previewData.postPositions.size());
    if (topRailEnabled) {
        // Posts cope UP to meet the top rail
        // Main = top rail OD, Branch = post OD
        for (int i = 0; i < postCount; i++) {
            CopeSpec spec;
            spec.mainOD = topRailOD;      // Top rail is the main member
            spec.branchOD = postOD;        // Post copes to fit around it
            spec.angleDeg = 90.0;
            spec.axisOffsetIn = 0.0;
            spec.clearanceIn = 0.0625;
            spec.samples = 360;
            spec.name = QString("P%1_top").arg(i + 1);
            
            QString validationError;
            if (spec.isValid(&validationError)) {
                CopeResult result = CopeSolver::generateUnwrappedCopeProfile(spec);
                if (result.success) {
                    QString dxfPath = copesDir + "/" + spec.name + ".dxf";
                    if (DxfWriter::writeCopeProfile(dxfPath, result, spec)) {
                        copeCount++;
                        
                        QJsonObject copeJson;
                        copeJson["name"] = spec.name;
                        copeJson["description"] = "Post top cope to top rail";
                        copeJson["mainOD"] = spec.mainOD;
                        copeJson["branchOD"] = spec.branchOD;
                        copeJson["angleDeg"] = spec.angleDeg;
                        copeJson["maxDepthIn"] = result.maxDepthIn;
                        copesArray.append(copeJson);
                    }
                }
            }
        }
    }
    
    // Generate copes for mid-rail sections (both ends cope to posts)
    if (midRailEnabled) {
        for (int i = 0; i < bayCount; i++) {
            // Mid rail copes to posts at both ends
            generateCope(QString("MR%1_left").arg(i + 1), midRailOD);
            generateCope(QString("MR%1_right").arg(i + 1), midRailOD);
        }
    }
    
    // Write cope report to JSON
    if (copeCount > 0) {
        QString reportPath = outputDir + "/cope_report.json";
        QFile reportFile(reportPath);
        if (reportFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QJsonObject reportRoot;
            reportRoot["copeCount"] = copeCount;
            reportRoot["warningCount"] = warningCount;
            reportRoot["copes"] = copesArray;
            
            QJsonDocument doc(reportRoot);
            reportFile.write(doc.toJson(QJsonDocument::Indented));
            reportFile.close();
        }
        
        if (m_outputLog) {
            m_outputLog->append(QString("\nGenerated %1 cope profiles in /copes/\n").arg(copeCount));
            if (warningCount > 0) {
                m_outputLog->append(QString("  (%1 warnings)\n").arg(warningCount));
            }
        }
    }
}
