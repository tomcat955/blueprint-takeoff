#ifndef PARAMETRICMODELINGWINDOW_H
#define PARAMETRICMODELINGWINDOW_H

#include <QMainWindow>
#include <QWidget>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QTextEdit>
#include <QPushButton>
#include <QLabel>
#include <QGroupBox>
#include <QProcess>
#include <QToolBar>
#include <QComboBox>
#include <QListWidget>

// Forward declarations
class HandrailPreviewWidget;
class Handrail3DWidget;
class HandrailCAD;
class OCCTViewerWidget;
struct HandrailPreviewData;
struct HandrailPreset;
struct ComplianceResult;

/**
 * @brief Window for parametric modeling integration.
 * 
 * Provides UI for configuring handrail parameters and generating
 * cut lists, DXF layouts, and reports via the external modeler.
 * Features live 2D preview with plan and elevation views.
 * 
 * Supports preset styles with USA code compliance:
 * - IBC (Commercial)
 * - ADA (Accessible)
 * - OSHA (Industrial)
 * - IRC (Residential)
 */
class ParametricModelingWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit ParametricModelingWindow(QWidget* parent = nullptr);
    ~ParametricModelingWindow();

private slots:
    void onGenerate();
    void onOpenOutput();
    void onModelerFinished(int exitCode, QProcess::ExitStatus exitStatus);
    
private:
    void generateCADOutput(const QString& outputDir);
    void updatePreview();
    
    // Preset handling
    void onPresetChanged(int index);
    void applyPreset(const QString& presetId);
    void updateComplianceStatus();
    
    // View controls
    void onZoomIn();
    void onZoomOut();
    void onZoomFit();
    void onZoomChanged(double zoom);
    
    // Export
    void onExportPNG();
    void onExportSVG();
    void onCopyToClipboard();
    
    // Selection and dragging
    void onElementSelected(const struct HitTestResult& element);
    void onPostDragged(int index, double newPosition);
    void onRunLengthDragged(double newLength);

private:
    void setupUI();
    void setupMenuBar();
    void setupToolBar();
    void populatePresetCombo();
    void lockParametersForPreset(const HandrailPreset& preset);
    void unlockAllParameters();
    QString generateBuildSpec();
    QString findModelerExe();
    HandrailPreviewData calculatePreviewData();
    void generateCopeProfiles(const QString& outputDir);
    double getProfileOD(const QString& profileId) const;
    
    // Preset selector
    QComboBox* m_presetCombo = nullptr;
    QString m_currentPresetId;
    
    // Compliance status
    QLabel* m_complianceIcon = nullptr;
    QLabel* m_complianceLabel = nullptr;
    QListWidget* m_complianceList = nullptr;
    QWidget* m_compliancePanel = nullptr;
    
    // Handrail inputs
    QLineEdit* m_nameEdit = nullptr;
    QDoubleSpinBox* m_runLengthSpin = nullptr;
    QDoubleSpinBox* m_railHeightSpin = nullptr;
    QDoubleSpinBox* m_maxPostSpacingSpin = nullptr;
    QDoubleSpinBox* m_endPostOffsetSpin = nullptr;
    
    // Post config
    QComboBox* m_postProfileCombo = nullptr;
    QDoubleSpinBox* m_postCutLengthSpin = nullptr;
    
    // Rail config
    QCheckBox* m_topRailEnabledCheck = nullptr;
    QComboBox* m_topRailProfileCombo = nullptr;
    QCheckBox* m_midRailEnabledCheck = nullptr;
    QComboBox* m_midRailProfileCombo = nullptr;
    QDoubleSpinBox* m_midRailHeightSpin = nullptr;
    QComboBox* m_cornerMethodCombo = nullptr;
    
    // Picket config
    QCheckBox* m_picketsEnabledCheck = nullptr;
    QComboBox* m_picketProfileCombo = nullptr;
    QDoubleSpinBox* m_picketWidthSpin = nullptr;
    QDoubleSpinBox* m_maxClearSpacingSpin = nullptr;
    
    // Base plate config
    QCheckBox* m_basePlateEnabledCheck = nullptr;
    QComboBox* m_basePlateCombo = nullptr;
    
    // Preview widgets
    HandrailPreviewWidget* m_planView = nullptr;
    HandrailPreviewWidget* m_elevationView = nullptr;
    Handrail3DWidget* m_3dView = nullptr;
    
    // Toolbar and zoom
    QToolBar* m_viewToolBar = nullptr;
    QLabel* m_zoomLabel = nullptr;
    
    // Selection info
    QLabel* m_selectionInfoLabel = nullptr;
    
    // Output
    QTextEdit* m_outputLog = nullptr;
    QPushButton* m_generateBtn = nullptr;
    QPushButton* m_openOutputBtn = nullptr;
    QLabel* m_statusLabel = nullptr;
    
    // Process
    QProcess* m_modelerProcess = nullptr;
    QString m_outputDir;
    
    // CAD builder (OpenCASCADE)
    HandrailCAD* m_cadBuilder = nullptr;
    OCCTViewerWidget* m_occtViewer = nullptr;
};

#endif // PARAMETRICMODELINGWINDOW_H
