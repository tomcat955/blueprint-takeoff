#ifndef OCRCORRECTIONDIALOG_H
#define OCRCORRECTIONDIALOG_H

#include <QDialog>
#include <QVector>
#include <QRectF>

class QLabel;
class QLineEdit;
class QComboBox;
class QTextEdit;
class QListWidget;
class QPushButton;
class QGroupBox;

/**
 * @brief Dialog for correcting OCR dimension detection errors.
 * 
 * Shows the system's detection result, all candidates found,
 * and allows user to input the correct value for training data.
 */
class OcrCorrectionDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Candidate that OCR system found.
     */
    struct Candidate {
        QString patternText;
        double parsedInches = 0;
        QRectF bboxPx;
        double distance = 0;
        int priority = 0;
        double score = 0;
        bool inRegion = false;
    };

    explicit OcrCorrectionDialog(QWidget* parent = nullptr);

    /**
     * @brief Set the measurement context.
     */
    void setMeasurementInfo(int measurementId, const QString& pageSource, 
                            double measuredLengthIn, const QRectF& searchRegion);

    /**
     * @brief Set the system's detection result.
     */
    void setSystemResult(double systemInches, const QString& systemText, double confidence);

    /**
     * @brief Set all candidates the system found.
     */
    void setCandidates(const QVector<Candidate>& candidates);

    /**
     * @brief Get the correct value entered by user (in inches).
     */
    double correctInches() const;

    /**
     * @brief Get the correct text entered by user.
     */
    QString correctText() const;

    /**
     * @brief Get the error type selected by user.
     */
    QString errorType() const;

    /**
     * @brief Get any notes entered by user.
     */
    QString userNotes() const;

    /**
     * @brief Get all candidates as JSON string.
     */
    QString candidatesJson() const;

signals:
    /**
     * @brief Emitted when user wants to highlight a candidate on the PDF.
     */
    void highlightCandidate(const QRectF& bbox);

private slots:
    void onCandidateSelected();
    void onFeetInchesChanged();
    void onInchesOnlyChanged();

private:
    void setupUi();
    void updateCorrectInchesDisplay();

    // Context info
    int m_measurementId = -1;
    QString m_pageSource;
    double m_measuredLengthIn = 0;
    QRectF m_searchRegion;
    double m_systemInches = 0;
    QString m_systemText;
    double m_systemConfidence = 0;
    QVector<Candidate> m_candidates;

    // UI elements
    QLabel* m_measurementInfoLabel;
    QLabel* m_systemResultLabel;
    QGroupBox* m_candidatesGroup;
    QListWidget* m_candidatesList;
    QPushButton* m_highlightBtn;
    
    // Correction input
    QLineEdit* m_feetEdit;
    QLineEdit* m_inchesEdit;
    QLineEdit* m_inchesOnlyEdit;
    QLabel* m_correctInchesLabel;
    QLineEdit* m_correctTextEdit;
    QComboBox* m_errorTypeCombo;
    QTextEdit* m_notesEdit;
    
    QPushButton* m_saveBtn;
    QPushButton* m_cancelBtn;
};

#endif // OCRCORRECTIONDIALOG_H











