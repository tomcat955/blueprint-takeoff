#include "PagesPanel.h"
#include "../models/Page.h"

#include <QVBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QAction>
#include <QBrush>
#include <QColor>

PagesPanel::PagesPanel(QWidget* parent)
    : QWidget(parent)
    , m_listWidget(new QListWidget(this))
    , m_deleteButton(new QPushButton("Delete Page", this))
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    // Header label
    QLabel* header = new QLabel("Pages", this);
    header->setStyleSheet("font-weight: bold; padding: 4px;");
    layout->addWidget(header);

    // Delete button
    m_deleteButton->setEnabled(false);
    m_deleteButton->setToolTip("Delete the selected page");
    layout->addWidget(m_deleteButton);

    // List widget
    m_listWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_listWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(m_listWidget);

    // Connections
    connect(m_listWidget, &QListWidget::itemSelectionChanged,
            this, &PagesPanel::onItemSelectionChanged);
    connect(m_listWidget, &QListWidget::customContextMenuRequested,
            this, &PagesPanel::onContextMenu);
    connect(m_deleteButton, &QPushButton::clicked,
            this, &PagesPanel::onDeleteButtonClicked);
}

void PagesPanel::addPage(const Page& page)
{
    QString baseName = page.listDisplayString();
    QListWidgetItem* item = new QListWidgetItem(baseName);
    item->setToolTip(page.sourcePath());
    
    m_listWidget->addItem(item);
    m_idToItem[page.id()] = item;
    m_itemToId[item] = page.id();
    m_pageBaseNames[page.id()] = baseName;
    m_pageBaseTooltips[page.id()] = page.sourcePath();
    m_pageNeedsOcr[page.id()] = false;

    // Select the first page automatically
    if (m_listWidget->count() == 1) {
        m_listWidget->setCurrentItem(item);
    }
}

void PagesPanel::removePage(const QString& pageId)
{
    if (!m_idToItem.contains(pageId)) {
        return;
    }

    QListWidgetItem* item = m_idToItem[pageId];
    int row = m_listWidget->row(item);
    
    m_idToItem.remove(pageId);
    m_itemToId.remove(item);
    m_pageBaseNames.remove(pageId);
    m_pageBaseTooltips.remove(pageId);
    m_pageNeedsOcr.remove(pageId);
    
    if (row >= 0) {
        delete m_listWidget->takeItem(row);
    }
}

void PagesPanel::clearPages()
{
    m_listWidget->clear();
    m_idToItem.clear();
    m_itemToId.clear();
    m_pageBaseNames.clear();
    m_pageBaseTooltips.clear();
    m_pageNeedsOcr.clear();
    m_deleteButton->setEnabled(false);
}

void PagesPanel::updatePage(const Page& page)
{
    if (!m_idToItem.contains(page.id())) {
        return;
    }

    QString baseName = page.listDisplayString();
    m_pageBaseNames[page.id()] = baseName;
    
    updateItemDisplay(page.id());
    
    QListWidgetItem* item = m_idToItem[page.id()];
    item->setToolTip(page.sourcePath());
    m_pageBaseTooltips[page.id()] = page.sourcePath();
}

void PagesPanel::setPageNeedsOcr(const QString& pageId, bool needsOcr)
{
    if (!m_idToItem.contains(pageId)) {
        return;
    }

    m_pageNeedsOcr[pageId] = needsOcr;
    updateItemDisplay(pageId);
}

void PagesPanel::selectPage(const QString& pageId)
{
    if (!m_idToItem.contains(pageId)) {
        return;
    }

    QListWidgetItem* item = m_idToItem[pageId];
    m_listWidget->setCurrentItem(item);
}

QString PagesPanel::selectedPageId() const
{
    QListWidgetItem* current = m_listWidget->currentItem();
    if (current && m_itemToId.contains(current)) {
        return m_itemToId[current];
    }
    return QString();
}

int PagesPanel::pageCount() const
{
    return m_listWidget->count();
}

void PagesPanel::onItemSelectionChanged()
{
    QString pageId = selectedPageId();
    m_deleteButton->setEnabled(!pageId.isEmpty());
    if (!pageId.isEmpty()) {
        emit pageSelected(pageId);
    }
}

void PagesPanel::setDeleteButtonEnabled(bool enabled)
{
    m_deleteButton->setEnabled(enabled);
}

void PagesPanel::onDeleteButtonClicked()
{
    QString pageId = selectedPageId();
    if (!pageId.isEmpty()) {
        emit pageDeleteRequested(pageId);
    }
}

void PagesPanel::onContextMenu(const QPoint& pos)
{
    QListWidgetItem* item = m_listWidget->itemAt(pos);
    if (!item || !m_itemToId.contains(item)) {
        return;
    }

    QString pageId = m_itemToId[item];

    QMenu menu(this);
    QAction* deleteAction = menu.addAction("Delete Page");
    
    QAction* selected = menu.exec(m_listWidget->mapToGlobal(pos));
    if (selected == deleteAction) {
        emit pageDeleteRequested(pageId);
    }
}

void PagesPanel::updateItemDisplay(const QString& pageId)
{
    if (!m_idToItem.contains(pageId)) {
        return;
    }

    QListWidgetItem* item = m_idToItem[pageId];
    QString baseName = m_pageBaseNames.value(pageId, item->text());
    bool needsOcr = m_pageNeedsOcr.value(pageId, false);
    item->setText(needsOcr ? (baseName + " [OCR]") : baseName);

    QString baseTip = m_pageBaseTooltips.value(pageId, item->toolTip());
    if (needsOcr) {
        item->setForeground(QBrush(QColor("#856404"))); // subtle amber/brown
        item->setToolTip(baseTip + "\n\nThis page appears scanned (no selectable text).");
    } else {
        item->setForeground(QBrush()); // default
        item->setToolTip(baseTip);
    }
}

