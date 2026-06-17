#include "KeywordListManager.h"
#include "../core/TradeLensEngine.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QFileDialog>
#include <QJsonDocument>
#include <QFile>
#include <QDir>

KeywordListManager::KeywordListManager(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle("Keyword List Manager");
    setMinimumSize(600, 450);
    
    // Define built-in list IDs
    m_builtInIds = {"railings", "structural", "stairs", "misc_metals"};
    
    setupUi();
    loadLists();
    refreshListsWidget();
}

KeywordListManager::~KeywordListManager()
{
}

void KeywordListManager::setupUi()
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(12, 12, 12, 12);
    mainLayout->setSpacing(12);
    
    // Top section: two panels side by side
    QHBoxLayout* panelsLayout = new QHBoxLayout();
    panelsLayout->setSpacing(12);
    
    // Left panel: Lists
    QVBoxLayout* listsLayout = new QVBoxLayout();
    QLabel* listsLabel = new QLabel("Keyword Lists:", this);
    listsLabel->setStyleSheet("font-weight: bold;");
    m_listsWidget = new QListWidget(this);
    m_listsWidget->setMinimumWidth(180);
    
    QHBoxLayout* listButtonsLayout = new QHBoxLayout();
    m_newButton = new QPushButton("New List", this);
    m_deleteButton = new QPushButton("Delete", this);
    m_deleteButton->setEnabled(false);
    listButtonsLayout->addWidget(m_newButton);
    listButtonsLayout->addWidget(m_deleteButton);
    listButtonsLayout->addStretch();
    
    listsLayout->addWidget(listsLabel);
    listsLayout->addWidget(m_listsWidget, 1);
    listsLayout->addLayout(listButtonsLayout);
    
    // Right panel: Keywords in selected list
    QVBoxLayout* keywordsLayout = new QVBoxLayout();
    m_keywordsLabel = new QLabel("Keywords:", this);
    m_keywordsLabel->setStyleSheet("font-weight: bold;");
    m_keywordsWidget = new QListWidget(this);
    
    QHBoxLayout* keywordButtonsLayout = new QHBoxLayout();
    m_addKeywordButton = new QPushButton("Add", this);
    m_removeKeywordButton = new QPushButton("Remove", this);
    m_addKeywordButton->setEnabled(false);
    m_removeKeywordButton->setEnabled(false);
    keywordButtonsLayout->addWidget(m_addKeywordButton);
    keywordButtonsLayout->addWidget(m_removeKeywordButton);
    keywordButtonsLayout->addStretch();
    
    keywordsLayout->addWidget(m_keywordsLabel);
    keywordsLayout->addWidget(m_keywordsWidget, 1);
    keywordsLayout->addLayout(keywordButtonsLayout);
    
    panelsLayout->addLayout(listsLayout);
    panelsLayout->addLayout(keywordsLayout, 1);
    
    mainLayout->addLayout(panelsLayout, 1);
    
    // Bottom row: Import, Export, Close
    QHBoxLayout* bottomLayout = new QHBoxLayout();
    m_importButton = new QPushButton("Import...", this);
    m_exportButton = new QPushButton("Export...", this);
    m_exportButton->setEnabled(false);
    m_closeButton = new QPushButton("Close", this);
    
    bottomLayout->addWidget(m_importButton);
    bottomLayout->addWidget(m_exportButton);
    bottomLayout->addStretch();
    bottomLayout->addWidget(m_closeButton);
    
    mainLayout->addLayout(bottomLayout);
    
    // Connect signals
    connect(m_listsWidget, &QListWidget::currentRowChanged,
            this, &KeywordListManager::onListSelected);
    connect(m_newButton, &QPushButton::clicked,
            this, &KeywordListManager::onNewList);
    connect(m_deleteButton, &QPushButton::clicked,
            this, &KeywordListManager::onDeleteList);
    connect(m_addKeywordButton, &QPushButton::clicked,
            this, &KeywordListManager::onAddKeyword);
    connect(m_removeKeywordButton, &QPushButton::clicked,
            this, &KeywordListManager::onRemoveKeyword);
    connect(m_importButton, &QPushButton::clicked,
            this, &KeywordListManager::onImport);
    connect(m_exportButton, &QPushButton::clicked,
            this, &KeywordListManager::onExport);
    connect(m_closeButton, &QPushButton::clicked,
            this, &QDialog::accept);
}

void KeywordListManager::loadLists()
{
    m_lists.clear();
    
    // Built-in: Railings
    KeywordList railings;
    railings.id = "railings";
    railings.name = "Railings";
    railings.keywords = {"RAILING", "GUARDRAIL", "HANDRAIL", "RAIL", "BALUSTER", 
                         "NEWEL", "POST", "GRAB BAR", "STANCHION"};
    m_lists.append(railings);
    
    // Built-in: Structural Steel
    KeywordList structural;
    structural.id = "structural";
    structural.name = "Structural Steel";
    structural.keywords = {"BEAM", "COLUMN", "GIRDER", "JOIST", "BRACE", 
                           "HSS", "WIDE FLANGE", "ANGLE", "CHANNEL", "PLATE",
                           "BASE PLATE", "EMBED", "CONNECTION", "WELD", "BOLT"};
    m_lists.append(structural);
    
    // Built-in: Stairs
    KeywordList stairs;
    stairs.id = "stairs";
    stairs.name = "Stairs";
    stairs.keywords = {"STAIR", "STAIRS", "TREAD", "RISER", "LANDING", 
                       "STRINGER", "NOSING", "STEP"};
    m_lists.append(stairs);
    
    // Built-in: Misc Metals
    KeywordList miscMetals;
    miscMetals.id = "misc_metals";
    miscMetals.name = "Misc Metals";
    miscMetals.keywords = {"LADDER", "GRATING", "FLOOR PLATE", "CHECKERED PLATE",
                           "BOLLARD", "PIPE GUARD", "CORNER GUARD", "ANGLE IRON"};
    m_lists.append(miscMetals);
    
    // Load custom lists from user directory
    QString userPath = TradeLensEngine::userKeywordListsPath();
    QDir userDir(userPath);
    if (userDir.exists()) {
        QStringList jsonFiles = userDir.entryList({"*.json"}, QDir::Files);
        for (const QString& fileName : jsonFiles) {
            KeywordList userList = TradeLensEngine::loadKeywordList(userDir.filePath(fileName));
            if (!userList.id.isEmpty() && !m_builtInIds.contains(userList.id)) {
                m_lists.append(userList);
            }
        }
    }
}

void KeywordListManager::saveLists()
{
    // Save only custom lists (not built-in)
    QString userPath = TradeLensEngine::userKeywordListsPath();
    QDir userDir(userPath);
    userDir.mkpath(".");
    
    for (const KeywordList& list : m_lists) {
        if (!m_builtInIds.contains(list.id)) {
            QString filePath = userDir.filePath(list.id + ".json");
            TradeLensEngine::saveKeywordList(list, filePath);
        }
    }
}

void KeywordListManager::refreshListsWidget()
{
    m_listsWidget->clear();
    
    for (const KeywordList& list : m_lists) {
        QString displayName = list.name;
        if (m_builtInIds.contains(list.id)) {
            displayName += " (Built-in)";
        }
        m_listsWidget->addItem(displayName);
    }
    
    if (m_selectedIndex >= 0 && m_selectedIndex < m_listsWidget->count()) {
        m_listsWidget->setCurrentRow(m_selectedIndex);
    }
}

void KeywordListManager::refreshKeywordsWidget()
{
    m_keywordsWidget->clear();
    
    if (m_selectedIndex >= 0 && m_selectedIndex < m_lists.size()) {
        const KeywordList& list = m_lists[m_selectedIndex];
        m_keywordsLabel->setText(QString("Keywords in \"%1\":").arg(list.name));
        
        for (const QString& keyword : list.keywords) {
            m_keywordsWidget->addItem(keyword);
        }
        
        // Enable/disable buttons based on whether list is built-in
        bool isCustom = !m_builtInIds.contains(list.id);
        m_deleteButton->setEnabled(isCustom);
        m_addKeywordButton->setEnabled(true);  // Can add to any list
        m_removeKeywordButton->setEnabled(true);
        m_exportButton->setEnabled(true);
    } else {
        m_keywordsLabel->setText("Keywords:");
        m_deleteButton->setEnabled(false);
        m_addKeywordButton->setEnabled(false);
        m_removeKeywordButton->setEnabled(false);
        m_exportButton->setEnabled(false);
    }
}

bool KeywordListManager::isBuiltIn(const QString& listId) const
{
    return m_builtInIds.contains(listId);
}

void KeywordListManager::onListSelected(int row)
{
    m_selectedIndex = row;
    refreshKeywordsWidget();
}

void KeywordListManager::onNewList()
{
    bool ok;
    QString name = QInputDialog::getText(this, "New Keyword List",
                                         "Enter name for new list:",
                                         QLineEdit::Normal, "", &ok);
    if (!ok || name.trimmed().isEmpty()) return;
    
    name = name.trimmed();
    
    // Generate unique ID
    QString id = name.toLower().replace(" ", "_").replace(QRegularExpression("[^a-z0-9_]"), "");
    int suffix = 1;
    QString baseId = id;
    while (true) {
        bool exists = false;
        for (const KeywordList& list : m_lists) {
            if (list.id == id) {
                exists = true;
                break;
            }
        }
        if (!exists) break;
        id = baseId + "_" + QString::number(suffix++);
    }
    
    // Create new list
    KeywordList newList;
    newList.id = id;
    newList.name = name;
    m_lists.append(newList);
    
    m_selectedIndex = m_lists.size() - 1;
    refreshListsWidget();
    refreshKeywordsWidget();
    saveLists();
    
    emit listsChanged();
}

void KeywordListManager::onDeleteList()
{
    if (m_selectedIndex < 0 || m_selectedIndex >= m_lists.size()) return;
    
    const KeywordList& list = m_lists[m_selectedIndex];
    if (m_builtInIds.contains(list.id)) {
        QMessageBox::warning(this, "Cannot Delete",
                            "Built-in keyword lists cannot be deleted.");
        return;
    }
    
    int result = QMessageBox::question(this, "Delete List",
                                       QString("Delete keyword list \"%1\"?").arg(list.name),
                                       QMessageBox::Yes | QMessageBox::No);
    if (result != QMessageBox::Yes) return;
    
    // Delete the file
    QString userPath = TradeLensEngine::userKeywordListsPath();
    QDir userDir(userPath);
    QString filePath = userDir.filePath(list.id + ".json");
    QFile::remove(filePath);
    
    // Remove from list
    m_lists.removeAt(m_selectedIndex);
    m_selectedIndex = qMin(m_selectedIndex, m_lists.size() - 1);
    
    refreshListsWidget();
    refreshKeywordsWidget();
    
    emit listsChanged();
}

void KeywordListManager::onAddKeyword()
{
    if (m_selectedIndex < 0 || m_selectedIndex >= m_lists.size()) return;
    
    bool ok;
    QString keyword = QInputDialog::getText(this, "Add Keyword",
                                            "Enter keyword to add:",
                                            QLineEdit::Normal, "", &ok);
    if (!ok || keyword.trimmed().isEmpty()) return;
    
    keyword = keyword.trimmed().toUpper();
    
    KeywordList& list = m_lists[m_selectedIndex];
    
    // Check for duplicate
    if (list.keywords.contains(keyword)) {
        QMessageBox::information(this, "Duplicate",
                                QString("'%1' is already in this list.").arg(keyword));
        return;
    }
    
    list.keywords.append(keyword);
    list.keywords.sort();
    
    refreshKeywordsWidget();
    saveLists();
    
    emit listsChanged();
}

void KeywordListManager::onRemoveKeyword()
{
    if (m_selectedIndex < 0 || m_selectedIndex >= m_lists.size()) return;
    
    int keywordRow = m_keywordsWidget->currentRow();
    if (keywordRow < 0) {
        QMessageBox::information(this, "Select Keyword",
                                "Please select a keyword to remove.");
        return;
    }
    
    KeywordList& list = m_lists[m_selectedIndex];
    if (keywordRow < list.keywords.size()) {
        list.keywords.removeAt(keywordRow);
        refreshKeywordsWidget();
        saveLists();
        
        emit listsChanged();
    }
}

void KeywordListManager::onImport()
{
    QString filePath = QFileDialog::getOpenFileName(this, "Import Keyword List",
                                                    QString(), "JSON Files (*.json)");
    if (filePath.isEmpty()) return;
    
    KeywordList imported = TradeLensEngine::loadKeywordList(filePath);
    if (imported.id.isEmpty() || imported.keywords.isEmpty()) {
        QMessageBox::warning(this, "Import Failed",
                            "Could not read keyword list from file.\n\n"
                            "Make sure it's a valid JSON file with 'id', 'name', and 'keywords' fields.");
        return;
    }
    
    // Check for existing list with same ID
    for (int i = 0; i < m_lists.size(); ++i) {
        if (m_lists[i].id == imported.id) {
            int result = QMessageBox::question(this, "Replace List",
                                              QString("A list named '%1' already exists. Replace it?")
                                              .arg(m_lists[i].name),
                                              QMessageBox::Yes | QMessageBox::No);
            if (result == QMessageBox::Yes) {
                m_lists[i] = imported;
                m_selectedIndex = i;
                refreshListsWidget();
                refreshKeywordsWidget();
                saveLists();
                emit listsChanged();
            }
            return;
        }
    }
    
    // Add as new list
    m_lists.append(imported);
    m_selectedIndex = m_lists.size() - 1;
    refreshListsWidget();
    refreshKeywordsWidget();
    saveLists();
    
    emit listsChanged();
    
    QMessageBox::information(this, "Import Successful",
                            QString("Imported keyword list '%1' with %2 keywords.")
                            .arg(imported.name).arg(imported.keywords.size()));
}

void KeywordListManager::onExport()
{
    if (m_selectedIndex < 0 || m_selectedIndex >= m_lists.size()) return;
    
    const KeywordList& list = m_lists[m_selectedIndex];
    
    QString defaultName = list.id + ".json";
    QString filePath = QFileDialog::getSaveFileName(this, "Export Keyword List",
                                                    defaultName, "JSON Files (*.json)");
    if (filePath.isEmpty()) return;
    
    if (TradeLensEngine::saveKeywordList(list, filePath)) {
        QMessageBox::information(this, "Export Successful",
                                QString("Exported '%1' to:\n%2").arg(list.name, filePath));
    } else {
        QMessageBox::warning(this, "Export Failed",
                            "Could not save keyword list to file.");
    }
}











