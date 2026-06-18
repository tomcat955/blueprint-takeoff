#ifndef PROPERTIESDOCK_H
#define PROPERTIESDOCK_H

#include <QDockWidget>
#include <QLineEdit>
#include <QTextEdit>
#include <QFormLayout>
#include <QLabel>
#include <QWidget>
#include <QPushButton>
#include <QCompleter>
#include <QStringListModel>
#include <QRadioButton>
#include <QButtonGroup>
#include <QSpinBox>

#include "../models/TakeoffItem.h"

/**
 * @brief Dock widget for editing takeoff item properties.
 * 
 * Simplified properties panel showing:
 * - Designation (with autocomplete)
 * - Qty (spinbox)
 * - Notes
 * - Computed: Length, Weight, Cost
 */
class PropertiesDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit PropertiesDock(QWidget* parent = nullptr);
    ~PropertiesDock();

    /**
     * @brief Set the takeoff item to display/edit.
     * @param item Pointer to item (nullptr to clear)
     * @param id Item ID (for signal emission)
     */
    void setTakeoffItem(const TakeoffItem* item, int id);

    /**
     * @brief Clear the properties panel (no selection).
     */
    void clearSelection();

    /**
     * @brief Update fields from item without emitting signals.
     * Used when item is updated externally (e.g., undo/redo).
     */
    void updateFromItem(const TakeoffItem* item);

    /**
     * @brief Update the computed values display.
     * @param wLbPerFt Weight per foot for the assigned shape
     * @param pricePerLb Price per pound for material cost
     */
    void updateComputedValues(double wLbPerFt, double pricePerLb);

    /**
     * @brief Focus the designation field and select all text.
     * Called after a new item is created.
     */
    void focusDesignationField();

    /**
     * @brief Set the list of designations for autocomplete.
     */
    void setDesignationList(const QStringList& designations);

    /**
     * @brief Returns true when the user has typed values that haven't been
     *        committed yet (Update button is the only thing that commits).
     */
    bool hasUnsavedEdits() const { return m_hasUnsavedEdits; }

    /**
     * @brief Commit every pending field change. Fires the matching change
     *        signals (designationChanged / qtyChanged / notesChanged) for any
     *        field that differs from the loaded item's saved value.
     */
    void applyEdits();

    /**
     * @brief Discard every pending field change. Repaints the form from the
     *        last saved cached values.
     */
    void revertEdits();

signals:
    // Emitted when user changes designation
    void designationChanged(int itemId, const QString& oldValue, const QString& newValue,
                           int oldShapeId, int newShapeId);
    
    // Emitted when user changes notes
    void notesChanged(int itemId, const QString& oldValue, const QString& newValue);

    // Emitted when user changes quantity
    void qtyChanged(int itemId, int oldValue, int newValue);
    
    // Emitted when user clicks Pick button
    void pickShapeRequested(int itemId);
    
    // Emitted when user requests nearby text suggestions
    void suggestFromNearbyTextRequested(int itemId);
    
    // Emitted when user changes length source (Measured vs OCR)
    void lengthSourceChanged(int itemId, LengthSource oldSource, LengthSource newSource);
    
    // Emitted when user wants to highlight OCR bounding box on the page
    void highlightOcrBboxRequested(int itemId, const QRectF& bboxPx);
    
    // Emitted when user wants to correct OCR detection
    void correctOcrRequested(int itemId, double measuredLengthIn, double systemInches, 
                             const QString& systemText, double confidence, const QRectF& searchRegion);

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private slots:
    // Field-change slots are now just "mark dirty" hooks. They no longer fire
    // the *Changed signals — those only fire from applyEdits() (Update button
    // or Enter on designation).
    void onDesignationTextEdited(const QString& text);
    void onDesignationSelected(const QString& text);
    void onNotesEdited();
    void onQtyEdited(int value);
    void onApplyClicked();
    void onRevertClicked();
    void onPickShapeClicked();
    void onSuggestFromNearbyClicked();
    void onLengthSourceChanged();
    void onHighlightOcrClicked();
    void onCorrectOcrClicked();

private:
    void setupUi();
    void setFieldsEnabled(bool enabled);
    void recomputeDirty();
    void applyDirtyStyling();

    // Container widget
    QWidget* m_container;
    QFormLayout* m_formLayout;

    // "No selection" label
    QLabel* m_noSelectionLabel;

    // Fields
    QLineEdit* m_designationEdit;
    QCompleter* m_designationCompleter;
    QStringListModel* m_designationModel;
    QStringList m_allDesignations;   // full list, re-ranked into the model as the user types
    QPushButton* m_pickShapeButton;
    QPushButton* m_suggestButton;
    QSpinBox* m_qtySpinBox;
    QTextEdit* m_notesEdit;

    // Commit/revert controls for the draft buffer
    QPushButton* m_applyButton = nullptr;
    QPushButton* m_revertButton = nullptr;
    QLabel* m_dirtyHintLabel = nullptr;

    // Info label showing measurement type and length
    QLabel* m_infoLabel;

    // OCR Length section
    QLabel* m_measuredLengthLabel;
    QLabel* m_ocrLengthLabel;
    QLabel* m_ocrConfidenceLabel;
    QRadioButton* m_useMeasuredRadio;
    QRadioButton* m_useOcrRadio;
    QButtonGroup* m_lengthSourceGroup;
    QPushButton* m_highlightOcrButton;
    QPushButton* m_correctOcrButton;  // "Wrong?" button
    QWidget* m_ocrSection;

    // Computed values
    QLabel* m_lengthLabel;
    QLabel* m_weightLabel;
    QLabel* m_costLabel;

    // Current item ID (-1 if none)
    int m_currentItemId;
    int m_currentShapeId;

    // Cached values for detecting changes
    QString m_cachedDesignation;
    QString m_cachedNotes;
    int m_cachedQty;
    double m_cachedLengthFeet;
    LengthSource m_cachedLengthSource;
    QRectF m_cachedOcrBbox;
    
    // Cached OCR data for correction dialog
    double m_cachedMeasuredLengthIn;
    double m_cachedOcrInches;
    QString m_cachedOcrText;
    double m_cachedOcrConfidence;

    // Flag to prevent signal emission during programmatic updates
    bool m_updatingFields;

    // Tracks whether any field has been edited but not yet committed via the
    // Update button. Field background goes yellow when true.
    bool m_hasUnsavedEdits = false;
};

#endif // PROPERTIESDOCK_H
