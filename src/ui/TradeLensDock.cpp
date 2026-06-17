#include "TradeLensDock.h"
#include "../core/CrashHandler.h"

#include <QVBoxLayout>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFile>
#include <QJsonDocument>
#include <QMessageBox>
#include <QDebug>
#include <QThread>

TradeLensDock::TradeLensDock(QWidget* parent)
    : QDockWidget("Keyword Search", parent)
    , m_engine(new TradeLensEngine(this))
{
    setupUi();
    loadKeywordLists();
    
    // Connect engine signals (queued for thread safety)
    connect(m_engine, &TradeLensEngine::progressChanged,
            this, &TradeLensDock::onProgressChanged, Qt::QueuedConnection);
    connect(m_engine, &TradeLensEngine::searchComplete,
            this, &TradeLensDock::onSearchComplete, Qt::QueuedConnection);
    connect(m_engine, &TradeLensEngine::searchError,
            this, &TradeLensDock::onSearchError, Qt::QueuedConnection);
}

TradeLensDock::~TradeLensDock()
{
    m_engine->cancelSearch();
    
    // Wait briefly for search to stop
    int waitCount = 0;
    while (m_engine->isSearching() && waitCount < 50) {
        QThread::msleep(10);
        waitCount++;
    }
    
    disconnect(m_engine, nullptr, this, nullptr);
}

void TradeLensDock::setupUi()
{
    QWidget* container = new QWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);
    
    // Keyword list selection row
    QHBoxLayout* listRow = new QHBoxLayout();
    QLabel* listLabel = new QLabel("Keywords:", container);
    m_listCombo = new QComboBox(container);
    m_listCombo->setMinimumWidth(200);
    
    listRow->addWidget(listLabel);
    listRow->addWidget(m_listCombo, 1);
    layout->addLayout(listRow);
    
    // Hint label
    QLabel* hintLabel = new QLabel("(Tools > Manage Keyword Lists to edit)", container);
    hintLabel->setStyleSheet("color: gray; font-size: 10px;");
    layout->addWidget(hintLabel);
    
    // Search button and progress
    QHBoxLayout* searchRow = new QHBoxLayout();
    m_searchButton = new QPushButton("Search", container);
    m_searchButton->setEnabled(false);
    m_progressBar = new QProgressBar(container);
    m_progressBar->setVisible(false);
    m_progressBar->setTextVisible(true);
    
    searchRow->addWidget(m_searchButton);
    searchRow->addWidget(m_progressBar, 1);
    layout->addLayout(searchRow);
    
    // Status label
    m_statusLabel = new QLabel("Load a PDF to search", container);
    m_statusLabel->setStyleSheet("color: gray; font-style: italic;");
    layout->addWidget(m_statusLabel);
    
    // Results table - simple: Page | Keyword
    m_resultsTable = new QTableWidget(container);
    m_resultsTable->setColumnCount(2);
    m_resultsTable->setHorizontalHeaderLabels({"Page", "Keyword Found"});
    m_resultsTable->horizontalHeader()->setStretchLastSection(true);
    m_resultsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_resultsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_resultsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_resultsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_resultsTable->setAlternatingRowColors(true);
    layout->addWidget(m_resultsTable, 1);
    
    setWidget(container);
    
    // Connect signals
    connect(m_listCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &TradeLensDock::onKeywordListChanged);
    connect(m_searchButton, &QPushButton::clicked,
            this, &TradeLensDock::onSearchClicked);
    connect(m_resultsTable, &QTableWidget::cellClicked,
            this, &TradeLensDock::onMatchClicked);
}

void TradeLensDock::loadKeywordLists()
{
    m_keywordLists.clear();
    m_listCombo->clear();
    
    // Built-in: Railings
    KeywordList railings;
    railings.id = "railings";
    railings.name = "Railings";
    railings.keywords = {"RAILING", "GUARDRAIL", "HANDRAIL", "RAIL", "BALUSTER", 
                         "NEWEL", "POST", "GRAB BAR", "STANCHION"};
    m_keywordLists.append(railings);
    m_listCombo->addItem(railings.name, railings.id);
    
    // Built-in: Structural Steel
    KeywordList structural;
    structural.id = "structural";
    structural.name = "Structural Steel";
    structural.keywords = {"BEAM", "COLUMN", "GIRDER", "JOIST", "BRACE", 
                           "HSS", "WIDE FLANGE", "ANGLE", "CHANNEL", "PLATE",
                           "BASE PLATE", "EMBED", "CONNECTION", "WELD", "BOLT"};
    m_keywordLists.append(structural);
    m_listCombo->addItem(structural.name, structural.id);
    
    // Built-in: Stairs
    KeywordList stairs;
    stairs.id = "stairs";
    stairs.name = "Stairs";
    stairs.keywords = {"STAIR", "STAIRS", "TREAD", "RISER", "LANDING", 
                       "STRINGER", "NOSING", "STEP"};
    m_keywordLists.append(stairs);
    m_listCombo->addItem(stairs.name, stairs.id);
    
    // Built-in: Misc Metals
    KeywordList miscMetals;
    miscMetals.id = "misc_metals";
    miscMetals.name = "Misc Metals";
    miscMetals.keywords = {"LADDER", "GRATING", "FLOOR PLATE", "CHECKERED PLATE",
                           "BOLLARD", "PIPE GUARD", "CORNER GUARD", "ANGLE IRON"};
    m_keywordLists.append(miscMetals);
    m_listCombo->addItem(miscMetals.name, miscMetals.id);
    
    // Load any user-saved lists
    QString userPath = TradeLensEngine::userKeywordListsPath();
    QDir userDir(userPath);
    if (userDir.exists()) {
        QStringList jsonFiles = userDir.entryList({"*.json"}, QDir::Files);
        for (const QString& fileName : jsonFiles) {
            KeywordList userList = TradeLensEngine::loadKeywordList(userDir.filePath(fileName));
            if (!userList.id.isEmpty()) {
                m_keywordLists.append(userList);
                m_listCombo->addItem(userList.name + " (Custom)", userList.id);
            }
        }
    }
}

void TradeLensDock::setPdfInfo(const QString& pdfPath, int pageCount)
{
    bool pdfChanged = (pdfPath != m_pdfPath);
    
    m_pdfPath = pdfPath;
    m_pageCount = pageCount;
    
    bool hasPdf = !pdfPath.isEmpty() && pageCount > 0;
    m_searchButton->setEnabled(hasPdf);
    
    if (hasPdf) {
        if (m_matches.isEmpty() || pdfChanged) {
            m_statusLabel->setText(QString("Ready to search %1 pages").arg(pageCount));
        }
    } else {
        m_statusLabel->setText("Load a PDF to search");
    }
    
    // Only clear matches when switching PDFs
    if (pdfChanged) {
        m_matches.clear();
        m_resultsTable->setRowCount(0);
    }
}

void TradeLensDock::clear()
{
    m_pdfPath.clear();
    m_pageCount = 0;
    m_matches.clear();
    m_resultsTable->setRowCount(0);
    m_searchButton->setEnabled(false);
    m_statusLabel->setText("Load a PDF to search");
    m_progressBar->setVisible(false);
}

KeywordList TradeLensDock::currentKeywordList() const
{
    int idx = m_listCombo->currentIndex();
    if (idx >= 0 && idx < m_keywordLists.size()) {
        return m_keywordLists[idx];
    }
    return KeywordList();
}

void TradeLensDock::onKeywordListChanged(int index)
{
    Q_UNUSED(index)
    // Clear results when switching lists
    m_matches.clear();
    m_resultsTable->setRowCount(0);
    m_statusLabel->setText(QString("Ready to search %1 pages").arg(m_pageCount));
}

void TradeLensDock::refreshKeywordLists()
{
    // Save current selection
    QString currentId;
    int idx = m_listCombo->currentIndex();
    if (idx >= 0 && idx < m_keywordLists.size()) {
        currentId = m_keywordLists[idx].id;
    }
    
    // Reload lists
    loadKeywordLists();
    
    // Restore selection if possible
    if (!currentId.isEmpty()) {
        for (int i = 0; i < m_keywordLists.size(); ++i) {
            if (m_keywordLists[i].id == currentId) {
                m_listCombo->setCurrentIndex(i);
                break;
            }
        }
    }
}

void TradeLensDock::onSearchClicked()
{
    startSearch();
}

void TradeLensDock::startSearch()
{
    CrashHandler::setLastAction("TradeLensDock::startSearch - entry");
    
    if (m_pdfPath.isEmpty() || m_pageCount <= 0) {
        return;
    }
    
    if (m_engine->isSearching()) {
        m_engine->cancelSearch();
        m_searchButton->setText("Search");
        m_progressBar->setVisible(false);
        m_statusLabel->setText("Search cancelled");
        m_isScanning = false;
        return;
    }
    
    m_isScanning = true;
    
    KeywordList keywords = currentKeywordList();
    if (keywords.keywords.isEmpty()) {
        QMessageBox::warning(this, "No Keywords", 
                            "Please add some keywords to search for.");
        return;
    }
    
    qDebug() << "[TradeLens] Starting search for" << keywords.keywords.size() << "keywords";
    
    // Update UI
    m_searchButton->setText("Cancel");
    m_progressBar->setVisible(true);
    m_progressBar->setRange(0, m_pageCount);
    m_progressBar->setValue(0);
    m_statusLabel->setText("Searching...");
    m_resultsTable->setRowCount(0);
    m_matches.clear();
    
    // Start search
    m_engine->searchAsync(m_pdfPath, m_pageCount, keywords);
}

void TradeLensDock::onProgressChanged(int current, int total)
{
    m_progressBar->setMaximum(total);
    m_progressBar->setValue(current);
    m_statusLabel->setText(QString("Searching page %1 of %2...").arg(current).arg(total));
}

void TradeLensDock::onSearchComplete(QVector<KeywordMatch> matches)
{
    CrashHandler::setLastAction("TradeLensDock::onSearchComplete");
    qDebug() << "[TradeLens] Search complete, found" << matches.size() << "matches";
    
    m_isScanning = false;
    m_matches = matches;
    
    // Reset UI
    m_searchButton->setText("Search");
    m_progressBar->setVisible(false);
    
    if (matches.isEmpty()) {
        m_statusLabel->setText("No matches found");
    } else {
        m_statusLabel->setText(QString("Found %1 matches").arg(matches.size()));
    }
    
    populateResultsTable();
}

void TradeLensDock::onSearchError(QString error)
{
    CrashHandler::setLastAction("TradeLensDock::onSearchError");
    qWarning() << "[TradeLens] Search error:" << error;
    
    m_isScanning = false;
    m_searchButton->setText("Search");
    m_progressBar->setVisible(false);
    m_statusLabel->setText("Error: " + error);
}

void TradeLensDock::populateResultsTable()
{
    m_resultsTable->setRowCount(m_matches.size());
    
    for (int i = 0; i < m_matches.size(); ++i) {
        const KeywordMatch& m = m_matches[i];
        
        // Page number (1-based for display)
        QTableWidgetItem* pageItem = new QTableWidgetItem(QString::number(m.page + 1));
        pageItem->setTextAlignment(Qt::AlignCenter);
        m_resultsTable->setItem(i, 0, pageItem);
        
        // Keyword found
        m_resultsTable->setItem(i, 1, new QTableWidgetItem(m.keyword));
    }
}

void TradeLensDock::onMatchClicked(int row, int column)
{
    Q_UNUSED(column)
    
    if (row >= 0 && row < m_matches.size()) {
        const KeywordMatch& m = m_matches[row];
        // Signal includes the keyword as a single-item list for compatibility
        emit findingSelected(m.page, m.bbox, QStringList{m.keyword});
    }
}
