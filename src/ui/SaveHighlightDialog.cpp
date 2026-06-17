#include "SaveHighlightDialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QInputDialog>
#include <QMessageBox>

SaveHighlightDialog::SaveHighlightDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle("Save Bookmark");
    setMinimumWidth(350);
    setupUi();
}

SaveHighlightDialog::~SaveHighlightDialog()
{
}

void SaveHighlightDialog::setupUi()
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    
    QFormLayout* formLayout = new QFormLayout();
    formLayout->setSpacing(8);
    
    // Name
    m_nameEdit = new QLineEdit(this);
    m_nameEdit->setPlaceholderText("Enter bookmark name...");
    formLayout->addRow("Name:", m_nameEdit);
    
    // Category with New button
    QHBoxLayout* categoryLayout = new QHBoxLayout();
    m_categoryCombo = new QComboBox(this);
    m_categoryCombo->setEditable(false);
    m_categoryCombo->addItem("General");
    m_categoryCombo->addItem("Structural Details");
    m_categoryCombo->addItem("MEP Specs");
    m_categoryCombo->addItem("Questions");
    categoryLayout->addWidget(m_categoryCombo, 1);
    
    m_newCategoryButton = new QPushButton("New...", this);
    m_newCategoryButton->setFixedWidth(60);
    categoryLayout->addWidget(m_newCategoryButton);
    formLayout->addRow("Category:", categoryLayout);
    
    // Color
    m_colorCombo = new QComboBox(this);
    m_colorCombo->addItem("Yellow", "yellow");
    m_colorCombo->addItem("Green", "green");
    m_colorCombo->addItem("Blue", "blue");
    m_colorCombo->addItem("Pink", "pink");
    m_colorCombo->addItem("Orange", "orange");
    formLayout->addRow("Color:", m_colorCombo);
    
    // Notes
    m_notesEdit = new QTextEdit(this);
    m_notesEdit->setPlaceholderText("Optional notes...");
    m_notesEdit->setMaximumHeight(80);
    formLayout->addRow("Notes:", m_notesEdit);
    
    // To-Do checkbox
    m_todoCheck = new QCheckBox("Mark as To-Do item", this);
    formLayout->addRow("", m_todoCheck);
    
    mainLayout->addLayout(formLayout);
    mainLayout->addSpacing(12);
    
    // Buttons
    QHBoxLayout* buttonLayout = new QHBoxLayout();
    buttonLayout->addStretch();
    
    m_okButton = new QPushButton("Save", this);
    m_okButton->setDefault(true);
    buttonLayout->addWidget(m_okButton);
    
    m_cancelButton = new QPushButton("Cancel", this);
    buttonLayout->addWidget(m_cancelButton);
    
    mainLayout->addLayout(buttonLayout);
    
    // Connections
    connect(m_nameEdit, &QLineEdit::textChanged, this, &SaveHighlightDialog::validate);
    connect(m_newCategoryButton, &QPushButton::clicked, this, &SaveHighlightDialog::onNewCategory);
    connect(m_okButton, &QPushButton::clicked, this, &SaveHighlightDialog::onOkClicked);
    connect(m_cancelButton, &QPushButton::clicked, this, &SaveHighlightDialog::onCancelClicked);
    
    validate();
}

void SaveHighlightDialog::setRect(const QRectF& rect)
{
    Q_UNUSED(rect);
    // Could display the rect coordinates if needed
}

void SaveHighlightDialog::setCategories(const QStringList& categories)
{
    QString current = m_categoryCombo->currentText();
    m_categoryCombo->clear();
    
    // Add default categories
    QStringList allCategories = {"General", "Structural Details", "MEP Specs", "Questions"};
    
    // Add user categories
    for (const QString& cat : categories) {
        if (!allCategories.contains(cat)) {
            allCategories.append(cat);
        }
    }
    
    m_categoryCombo->addItems(allCategories);
    
    // Restore selection
    int index = m_categoryCombo->findText(current);
    if (index >= 0) {
        m_categoryCombo->setCurrentIndex(index);
    }
}

void SaveHighlightDialog::setName(const QString& name)
{
    m_nameEdit->setText(name);
}

void SaveHighlightDialog::setCategory(const QString& category)
{
    int index = m_categoryCombo->findText(category);
    if (index >= 0) {
        m_categoryCombo->setCurrentIndex(index);
    } else {
        m_categoryCombo->addItem(category);
        m_categoryCombo->setCurrentText(category);
    }
}

void SaveHighlightDialog::setNotes(const QString& notes)
{
    m_notesEdit->setPlainText(notes);
}

void SaveHighlightDialog::setColor(const QString& color)
{
    int index = m_colorCombo->findData(color);
    if (index >= 0) {
        m_colorCombo->setCurrentIndex(index);
    }
}

void SaveHighlightDialog::setIsTodo(bool isTodo)
{
    m_todoCheck->setChecked(isTodo);
}

QString SaveHighlightDialog::name() const
{
    return m_nameEdit->text().trimmed();
}

QString SaveHighlightDialog::category() const
{
    return m_categoryCombo->currentText();
}

QString SaveHighlightDialog::notes() const
{
    return m_notesEdit->toPlainText().trimmed();
}

QString SaveHighlightDialog::color() const
{
    return m_colorCombo->currentData().toString();
}

bool SaveHighlightDialog::isTodo() const
{
    return m_todoCheck->isChecked();
}

void SaveHighlightDialog::onOkClicked()
{
    if (name().isEmpty()) {
        QMessageBox::warning(this, "Missing Name", "Please enter a name for the bookmark.");
        m_nameEdit->setFocus();
        return;
    }
    accept();
}

void SaveHighlightDialog::onCancelClicked()
{
    reject();
}

void SaveHighlightDialog::onNewCategory()
{
    bool ok;
    QString newCategory = QInputDialog::getText(this, "New Category",
                                                 "Category name:",
                                                 QLineEdit::Normal,
                                                 QString(), &ok);
    if (ok && !newCategory.isEmpty()) {
        newCategory = newCategory.trimmed();
        if (m_categoryCombo->findText(newCategory) < 0) {
            m_categoryCombo->addItem(newCategory);
        }
        m_categoryCombo->setCurrentText(newCategory);
    }
}

void SaveHighlightDialog::validate()
{
    m_okButton->setEnabled(!m_nameEdit->text().trimmed().isEmpty());
}











