#ifndef SAVEHIGHLIGHTDIALOG_H
#define SAVEHIGHLIGHTDIALOG_H

#include <QDialog>
#include <QLineEdit>
#include <QComboBox>
#include <QTextEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QRectF>

/**
 * @brief Dialog for saving a highlight as a bookmark.
 */
class SaveHighlightDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SaveHighlightDialog(QWidget* parent = nullptr);
    ~SaveHighlightDialog();

    /**
     * @brief Set the rectangle being saved (for display).
     */
    void setRect(const QRectF& rect);

    /**
     * @brief Set available categories (from existing bookmarks).
     */
    void setCategories(const QStringList& categories);

    /**
     * @brief Set initial values for editing.
     */
    void setName(const QString& name);
    void setCategory(const QString& category);
    void setNotes(const QString& notes);
    void setColor(const QString& color);
    void setIsTodo(bool isTodo);

    /**
     * @brief Get the entered values.
     */
    QString name() const;
    QString category() const;
    QString notes() const;
    QString color() const;
    bool isTodo() const;

private slots:
    void onOkClicked();
    void onCancelClicked();
    void onNewCategory();

private:
    void setupUi();
    void validate();

    QLineEdit* m_nameEdit;
    QComboBox* m_categoryCombo;
    QPushButton* m_newCategoryButton;
    QTextEdit* m_notesEdit;
    QComboBox* m_colorCombo;
    QCheckBox* m_todoCheck;
    QPushButton* m_okButton;
    QPushButton* m_cancelButton;
};

#endif // SAVEHIGHLIGHTDIALOG_H











