#include "TextSearchDock.h"
#include "../core/DuplicateDiagnostics.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QShortcut>
#include <QKeySequence>
#include <QFile>
#include <QTextStream>
#include <QStandardPaths>

// Helper to write performance logs to a file
static void perfLog(const QString& msg) {
    static QString logPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/blueprint_perf.log";
    QFile file(logPath);
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream stream(&file);
        stream << msg << "\n";
    }
}

TextSearchDock::TextSearchDock(QWidget* parent)
    : QDockWidget("Text Search", parent)
    , m_db(nullptr)
    , m_searchEdit(nullptr)
    , m_searchButton(nullptr)
    , m_allPagesRadio(nullptr)
    , m_currentPageRadio(nullptr)
    , m_scopeGroup(nullptr)
    , m_colorCombo(nullptr)
    , m_resultCountLabel(nullptr)
    , m_prevButton(nullptr)
    , m_nextButton(nullptr)
    , m_resultsList(nullptr)
    , m_statusLabel(nullptr)
    , m_currentResultIndex(-1)
    , m_isNavigating(false)
    , m_navigationCooldown(nullptr)
{
    // Main container
    QWidget* container = new QWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    // Header
    QLabel* header = new QLabel("Search PDF Text", container);
    header->setStyleSheet("font-weight: bold;");
    layout->addWidget(header);

    // Search row
    QHBoxLayout* searchRow = new QHBoxLayout();
    searchRow->setSpacing(4);

    m_searchEdit = new QLineEdit(container);
    m_searchEdit->setPlaceholderText("Enter search term...");
    m_searchEdit->setClearButtonEnabled(true);
    searchRow->addWidget(m_searchEdit, 1);

    m_searchButton = new QPushButton("Go", container);
    m_searchButton->setEnabled(false);
    m_searchButton->setFixedWidth(40);
    searchRow->addWidget(m_searchButton);

    layout->addLayout(searchRow);

    // Scope selection row
    QHBoxLayout* scopeRow = new QHBoxLayout();
    scopeRow->setSpacing(8);
    
    m_allPagesRadio = new QRadioButton("All Pages", container);
    m_allPagesRadio->setChecked(true);
    m_currentPageRadio = new QRadioButton("Current Page", container);
    
    m_scopeGroup = new QButtonGroup(this);
    m_scopeGroup->addButton(m_allPagesRadio, 0);
    m_scopeGroup->addButton(m_currentPageRadio, 1);
    
    scopeRow->addWidget(m_allPagesRadio);
    scopeRow->addWidget(m_currentPageRadio);
    scopeRow->addStretch();
    
    layout->addLayout(scopeRow);

    // Color picker row
    QHBoxLayout* colorRow = new QHBoxLayout();
    colorRow->setSpacing(4);
    
    QLabel* colorLabel = new QLabel("Color:", container);
    colorRow->addWidget(colorLabel);
    
    m_colorCombo = new QComboBox(container);
    m_colorCombo->addItem("Yellow", "yellow");
    m_colorCombo->addItem("Green", "green");
    m_colorCombo->addItem("Blue", "blue");
    m_colorCombo->addItem("Pink", "pink");
    m_colorCombo->addItem("Orange", "orange");
    m_colorCombo->setCurrentIndex(0);
    colorRow->addWidget(m_colorCombo);
    colorRow->addStretch();
    
    layout->addLayout(colorRow);

    // Separator
    QFrame* separator = new QFrame(container);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);
    layout->addWidget(separator);

    // Result count and navigation row
    QHBoxLayout* navRow = new QHBoxLayout();
    navRow->setSpacing(4);
    
    m_resultCountLabel = new QLabel("", container);
    m_resultCountLabel->setStyleSheet("font-weight: bold;");
    navRow->addWidget(m_resultCountLabel);
    
    navRow->addStretch();
    
    m_prevButton = new QPushButton("< Prev", container);
    m_prevButton->setEnabled(false);
    m_prevButton->setFixedWidth(60);
    navRow->addWidget(m_prevButton);
    
    m_nextButton = new QPushButton("Next >", container);
    m_nextButton->setEnabled(false);
    m_nextButton->setFixedWidth(60);
    navRow->addWidget(m_nextButton);
    
    navRow->addSpacing(8);
    
    m_saveButton = new QPushButton("Save", container);
    m_saveButton->setEnabled(false);
    m_saveButton->setFixedWidth(50);
    m_saveButton->setToolTip("Save current highlight as bookmark");
    navRow->addWidget(m_saveButton);
    
    layout->addLayout(navRow);

    // Status label
    m_statusLabel = new QLabel("", container);
    m_statusLabel->setStyleSheet("color: gray; font-size: 11px;");
    layout->addWidget(m_statusLabel);

    // Results list
    m_resultsList = new QListWidget(container);
    m_resultsList->setAlternatingRowColors(true);
    m_resultsList->setWordWrap(true);
    layout->addWidget(m_resultsList, 1);

    // Hint
    QLabel* hint = new QLabel("Click result or use Prev/Next. F3 = Next, Shift+F3 = Prev", container);
    hint->setStyleSheet("color: gray; font-size: 10px;");
    hint->setWordWrap(true);
    layout->addWidget(hint);

    setWidget(container);
    setMinimumWidth(280);

    // Connections
    connect(m_searchEdit, &QLineEdit::textChanged,
            this, &TextSearchDock::onSearchTextChanged);
    connect(m_searchEdit, &QLineEdit::returnPressed,
            this, &TextSearchDock::onSearchClicked);
    connect(m_searchButton, &QPushButton::clicked,
            this, &TextSearchDock::onSearchClicked);
    connect(m_resultsList, &QListWidget::itemClicked,
            this, &TextSearchDock::onResultClicked);
    connect(m_resultsList, &QListWidget::itemDoubleClicked,
            this, &TextSearchDock::onResultDoubleClicked);
    connect(m_prevButton, &QPushButton::clicked,
            this, &TextSearchDock::onPrevClicked);
    connect(m_nextButton, &QPushButton::clicked,
            this, &TextSearchDock::onNextClicked);
    connect(m_saveButton, &QPushButton::clicked,
            this, &TextSearchDock::onSaveClicked);
    connect(m_scopeGroup, QOverload<QAbstractButton*>::of(&QButtonGroup::buttonClicked),
            this, [this](QAbstractButton*) { onScopeChanged(); });

    // Keyboard shortcuts (F3 = Next, Shift+F3 = Prev)
    QShortcut* nextShortcut = new QShortcut(QKeySequence(Qt::Key_F3), this);
    connect(nextShortcut, &QShortcut::activated, this, &TextSearchDock::navigateNext);
    
    QShortcut* prevShortcut = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F3), this);
    connect(prevShortcut, &QShortcut::activated, this, &TextSearchDock::navigatePrev);
    
    // Navigation cooldown timer to prevent rapid click spam
    m_navigationCooldown = new QTimer(this);
    m_navigationCooldown->setSingleShot(true);
    m_navigationCooldown->setInterval(100);  // 100ms cooldown between navigations
    connect(m_navigationCooldown, &QTimer::timeout, this, [this]() {
        m_isNavigating = false;
        updateNavigationState();
    });
}

void TextSearchDock::setDatabase(ProjectDatabase* db)
{
    m_db = db;
    clearResults();
}

void TextSearchDock::setCurrentPageId(const QString& pageId)
{
    m_currentPageId = pageId;
}

void TextSearchDock::clearResults()
{
    m_resultsList->clear();
    m_results.clear();
    m_itemToIndex.clear();
    m_currentResultIndex = -1;
    m_statusLabel->setText("");
    m_resultCountLabel->setText("");
    updateNavigationState();
}

QString TextSearchDock::highlightColor() const
{
    return m_colorCombo->currentData().toString();
}

void TextSearchDock::navigateNext()
{
    if (m_results.isEmpty()) return;
    
    int newIndex = m_currentResultIndex + 1;
    if (newIndex >= m_results.size()) {
        newIndex = 0;  // Wrap around
    }
    navigateToResult(newIndex);
}

void TextSearchDock::navigatePrev()
{
    if (m_results.isEmpty()) return;
    
    int newIndex = m_currentResultIndex - 1;
    if (newIndex < 0) {
        newIndex = m_results.size() - 1;  // Wrap around
    }
    navigateToResult(newIndex);
}

void TextSearchDock::onSearchClicked()
{
    performSearch();
}

void TextSearchDock::onSearchTextChanged(const QString& text)
{
    m_searchButton->setEnabled(!text.trimmed().isEmpty());
}

void TextSearchDock::onResultClicked(QListWidgetItem* item)
{
    if (m_itemToIndex.contains(item)) {
        int index = m_itemToIndex[item];
        navigateToResult(index);
    }
}

void TextSearchDock::onResultDoubleClicked(QListWidgetItem* item)
{
    // Same as single click - navigate to result
    onResultClicked(item);
}

void TextSearchDock::onPrevClicked()
{
    navigatePrev();
}

void TextSearchDock::onNextClicked()
{
    navigateNext();
}

void TextSearchDock::onSaveClicked()
{
    if (m_currentResultIndex >= 0 && m_currentResultIndex < m_results.size()) {
        const SearchResult& result = m_results[m_currentResultIndex];
        emit saveHighlightRequested(result.pageId, m_currentSearchQuery, highlightColor());
    }
}

void TextSearchDock::onScopeChanged()
{
    // Re-run search if we have a query
    if (!m_currentSearchQuery.isEmpty()) {
        performSearch();
    }
}

void TextSearchDock::performSearch()
{
    clearResults();

    if (!m_db || !m_db->isOpen()) {
        m_statusLabel->setText("No project open");
        return;
    }

    QString query = m_searchEdit->text().trimmed();
    if (query.isEmpty()) {
        m_statusLabel->setText("Enter a search term");
        return;
    }

    m_currentSearchQuery = query;
    bool searchAllPages = m_allPagesRadio->isChecked();

    // Use database search to find WHICH pages have matches
    QVector<ProjectDatabase::TextSearchResult> dbResults = m_db->searchTextBoxes(query, 200);
    
    // Fall back to full text search if no text boxes found
    if (dbResults.isEmpty()) {
        dbResults = m_db->searchFullText(query, 200);
    }

    // Filter by current page if needed
    if (!searchAllPages && !m_currentPageId.isEmpty()) {
        QVector<ProjectDatabase::TextSearchResult> filtered;
        for (const auto& r : dbResults) {
            if (r.pageId == m_currentPageId) {
                filtered.append(r);
            }
        }
        dbResults = filtered;
    }

    if (dbResults.isEmpty()) {
        m_statusLabel->setText("No matches found");
        return;
    }

    // Extract unique page IDs (database may have multiple text blocks per page)
    QStringList uniquePageIds;
    for (const auto& r : dbResults) {
        if (!r.pageId.isEmpty() && !uniquePageIds.contains(r.pageId)) {
            uniquePageIds.append(r.pageId);
        }
    }

    if (uniquePageIds.isEmpty()) {
        m_statusLabel->setText("No valid pages found");
        return;
    }

    m_statusLabel->setText("Searching PDF...");
    
    // Request actual rect counts from MainWindow (via findTextRects)
    emit rectCountsRequested(query, uniquePageIds);
}

void TextSearchDock::setPageRectCounts(const QString& query, 
                                        const QMap<QString, int>& pageRectCounts,
                                        const QMap<QString, int>& pageIndices)
{
    // Verify this is for our current query
    if (query != m_currentSearchQuery) {
        return;
    }
    
    // Clear any existing results
    m_resultsList->clear();
    m_results.clear();
    m_itemToIndex.clear();
    
    int totalCount = 0;
    int globalIndex = 0;
    
    // Build results list with one entry per actual occurrence
    for (auto it = pageRectCounts.constBegin(); it != pageRectCounts.constEnd(); ++it) {
        const QString& pageId = it.key();
        int rectCount = it.value();
        int pageIndex = pageIndices.value(pageId, 0);
        
        totalCount += rectCount;
        
        // Create one result entry for each actual occurrence on this page
        for (int localIdx = 0; localIdx < rectCount; ++localIdx) {
            QString displayText = QString("Page %1: %2 (match %3 of %4)")
                .arg(pageIndex + 1)
                .arg(query.toUpper())
                .arg(localIdx + 1)
                .arg(rectCount);
            
            QListWidgetItem* item = new QListWidgetItem(displayText);
            item->setToolTip(QString("Page %1, occurrence %2 of %3")
                .arg(pageIndex + 1)
                .arg(localIdx + 1)
                .arg(rectCount));
            
            m_resultsList->addItem(item);
            
            SearchResult sr;
            sr.pageId = pageId;
            sr.pageIndex = pageIndex;
            sr.snippet = query;
            sr.localIndex = localIdx;
            m_results.append(sr);
            m_itemToIndex[item] = globalIndex;
            globalIndex++;
        }
    }
    
    m_statusLabel->setText(QString("Found %1 match(es)").arg(totalCount));
    
    updateNavigationState();
    
    // Auto-navigate to first result
    if (!m_results.isEmpty()) {
        navigateToResult(0);
    }
}

void TextSearchDock::navigateToResult(int index)
{
    // Prevent rapid navigation spam
    if (m_isNavigating) {
        perfLog(QString("[PERF] NAV BLOCKED - isNavigating:%1 cooldown:%2")
                .arg(m_isNavigating).arg(m_navigationCooldown->isActive()));
        return;
    }
    if (index < 0 || index >= m_results.size()) {
        return;
    }
    
    perfLog(QString("[PERF] NAV START - index:%1 of %2").arg(index).arg(m_results.size()));
    
    // Lock navigation
    m_isNavigating = true;
    m_prevButton->setEnabled(false);
    m_nextButton->setEnabled(false);
    
    m_currentResultIndex = index;
    
    // Update list selection
    m_resultsList->setCurrentRow(index);
    
    // Emit signal to navigate and highlight
    const SearchResult& result = m_results[index];
    
    // Log navigation for diagnostics
    DIAG_LOG("NAV", QString("Navigate to result %1/%2 - page=%3 localIndex=%4")
             .arg(index + 1).arg(m_results.size())
             .arg(result.pageId.left(8))
             .arg(result.localIndex));
    
    // Emit with search query and local index (MainWindow will use findTextRects for exact position)
    emit pageRequested(result.pageId, m_currentSearchQuery, highlightColor(), result.localIndex);
    
    // Start cooldown timer to re-enable navigation
    m_navigationCooldown->start();
}

void TextSearchDock::updateNavigationState()
{
    bool hasResults = !m_results.isEmpty();
    bool hasCurrentResult = hasResults && m_currentResultIndex >= 0;
    
    m_prevButton->setEnabled(hasResults);
    m_nextButton->setEnabled(hasResults);
    m_saveButton->setEnabled(hasCurrentResult);  // Enable save when we have a result selected
    
    if (hasCurrentResult) {
        m_resultCountLabel->setText(QString("Result %1 of %2")
            .arg(m_currentResultIndex + 1)
            .arg(m_results.size()));
    } else if (hasResults) {
        m_resultCountLabel->setText(QString("%1 results").arg(m_results.size()));
    } else {
        m_resultCountLabel->setText("");
    }
}
