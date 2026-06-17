#include "PriceBookEditDialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QHeaderView>
#include <QMessageBox>
#include <QStringList>

PriceBookEditDialog::PriceBookEditDialog(const PriceBook& initial, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle("Edit Price Book");
    resize(640, 480);
    setupUi();
    rebuildFromPriceBook(initial);
}

void PriceBookEditDialog::setupUi()
{
    auto* root = new QVBoxLayout(this);

    auto* hint = new QLabel(
        "Edit the price book used by assembly quotes. Steel still uses the "
        "global $/lb in the quote dock as a fallback. Save writes "
        "%APPDATA%/BlueprintTakeoff/pricebook.json.", this);
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #555;");
    root->addWidget(hint);

    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);

    auto makeTable = [this](QTableWidget*& out) {
        out = new QTableWidget(0, 3, this);
        out->setHorizontalHeaderLabels({"Code", "Description", "Rate"});
        out->horizontalHeader()->setStretchLastSection(false);
        out->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        out->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        out->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        out->setSelectionBehavior(QAbstractItemView::SelectRows);
        out->setSelectionMode(QAbstractItemView::SingleSelection);
    };

    makeTable(m_tableSteel);
    makeTable(m_tableMesh);
    makeTable(m_tableLabor);
    m_tabs->addTab(m_tableSteel, "Steel ($/lb)");
    m_tabs->addTab(m_tableMesh,  "Mesh ($/sqft)");
    m_tabs->addTab(m_tableLabor, "Labor ($/inch or $/hr)");

    // Action row
    auto* actions = new QHBoxLayout();
    m_addRowBtn = new QPushButton("Add Row", this);
    m_delRowBtn = new QPushButton("Delete Selected Row", this);
    m_resetBtn  = new QPushButton("Reset to Defaults", this);
    actions->addWidget(m_addRowBtn);
    actions->addWidget(m_delRowBtn);
    actions->addStretch();
    actions->addWidget(m_resetBtn);
    root->addLayout(actions);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch();
    m_saveBtn = new QPushButton("Save", this);
    m_saveBtn->setDefault(true);
    m_cancelBtn = new QPushButton("Cancel", this);
    buttons->addWidget(m_saveBtn);
    buttons->addWidget(m_cancelBtn);
    root->addLayout(buttons);

    connect(m_addRowBtn, &QPushButton::clicked, this, &PriceBookEditDialog::onAddRow);
    connect(m_delRowBtn, &QPushButton::clicked, this, &PriceBookEditDialog::onDeleteRow);
    connect(m_resetBtn,  &QPushButton::clicked, this, &PriceBookEditDialog::onResetDefaults);
    connect(m_saveBtn,   &QPushButton::clicked, this, &PriceBookEditDialog::onAccept);
    connect(m_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
}

void PriceBookEditDialog::populateTab(QTableWidget* table, PriceBookItem::Type type)
{
    table->setRowCount(0);
}

QTableWidget* PriceBookEditDialog::currentTable() const
{
    switch (m_tabs->currentIndex()) {
        case 0: return m_tableSteel;
        case 1: return m_tableMesh;
        case 2: return m_tableLabor;
    }
    return nullptr;
}

PriceBookItem::Type PriceBookEditDialog::currentType() const
{
    switch (m_tabs->currentIndex()) {
        case 0: return PriceBookItem::Type::SteelByWeight;
        case 1: return PriceBookItem::Type::MeshByArea;
        case 2: return PriceBookItem::Type::LaborByInch;
    }
    return PriceBookItem::Type::Unknown;
}

void PriceBookEditDialog::rebuildFromPriceBook(const PriceBook& pb)
{
    m_tableSteel->setRowCount(0);
    m_tableMesh->setRowCount(0);
    m_tableLabor->setRowCount(0);

    for (const PriceBookItem& it : pb.items()) {
        QTableWidget* tgt = nullptr;
        switch (it.type()) {
            case PriceBookItem::Type::SteelByWeight: tgt = m_tableSteel; break;
            case PriceBookItem::Type::MeshByArea:    tgt = m_tableMesh;  break;
            case PriceBookItem::Type::LaborByInch:   tgt = m_tableLabor; break;
            case PriceBookItem::Type::LaborByHour:   tgt = m_tableLabor; break;
            case PriceBookItem::Type::Unknown:       continue;
        }
        if (!tgt) continue;
        const int row = tgt->rowCount();
        tgt->insertRow(row);
        tgt->setItem(row, 0, new QTableWidgetItem(it.code()));
        tgt->setItem(row, 1, new QTableWidgetItem(it.description()));
        tgt->setItem(row, 2, new QTableWidgetItem(QString::number(it.rate(), 'f', 2)));
    }
}

PriceBook PriceBookEditDialog::editedPriceBook() const
{
    PriceBook pb;
    auto pull = [&pb](QTableWidget* t, PriceBookItem::Type type) {
        for (int r = 0; r < t->rowCount(); ++r) {
            const QString code = t->item(r, 0) ? t->item(r, 0)->text().trimmed() : QString();
            if (code.isEmpty()) continue;
            const QString desc = t->item(r, 1) ? t->item(r, 1)->text() : QString();
            const double rate  = t->item(r, 2) ? t->item(r, 2)->text().toDouble() : 0.0;
            pb.items().append(PriceBookItem(type, code, desc, rate));
        }
    };
    pull(m_tableSteel, PriceBookItem::Type::SteelByWeight);
    pull(m_tableMesh,  PriceBookItem::Type::MeshByArea);
    pull(m_tableLabor, PriceBookItem::Type::LaborByInch); // labor codes default to LaborByInch
    return pb;
}

void PriceBookEditDialog::onAddRow()
{
    QTableWidget* t = currentTable();
    if (!t) return;
    const int row = t->rowCount();
    t->insertRow(row);
    t->setItem(row, 0, new QTableWidgetItem(""));
    t->setItem(row, 1, new QTableWidgetItem(""));
    t->setItem(row, 2, new QTableWidgetItem("0.00"));
    t->setCurrentCell(row, 0);
    t->editItem(t->item(row, 0));
}

void PriceBookEditDialog::onDeleteRow()
{
    QTableWidget* t = currentTable();
    if (!t) return;
    const int row = t->currentRow();
    if (row < 0) return;
    t->removeRow(row);
}

void PriceBookEditDialog::onResetDefaults()
{
    auto reply = QMessageBox::question(
        this, "Reset Price Book?",
        "Replace every row in every tab with the shipped industry defaults?\n\n"
        "Your current edits will be lost.",
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (reply != QMessageBox::Yes) return;
    rebuildFromPriceBook(PriceBook::defaultPriceBook());
}

void PriceBookEditDialog::onAccept()
{
    const PriceBook edited = editedPriceBook();
    QString err;
    if (!edited.saveToFile(PriceBook::userPriceBookPath(), &err)) {
        QMessageBox::warning(this, "Save failed",
            QString("Could not save price book: %1").arg(err));
        return;
    }
    emit priceBookChanged();
    accept();
}
