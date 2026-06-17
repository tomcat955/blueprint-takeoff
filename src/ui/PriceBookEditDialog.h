#ifndef PRICEBOOKEDITDIALOG_H
#define PRICEBOOKEDITDIALOG_H

#include <QDialog>
#include <QTabWidget>
#include <QTableWidget>
#include <QPushButton>

#include "../models/PriceBook.h"

/**
 * @brief Edit dialog for the user-editable price book.
 *
 * Tabs by category (Steel / Mesh / Labor). Each tab is a 3-column editable
 * table (Code | Description | Rate). Save commits to
 * %APPDATA%/BlueprintTakeoff/pricebook.json and signals priceBookChanged().
 */
class PriceBookEditDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PriceBookEditDialog(const PriceBook& initial, QWidget* parent = nullptr);

    PriceBook editedPriceBook() const;

signals:
    void priceBookChanged();

private slots:
    void onAddRow();
    void onDeleteRow();
    void onResetDefaults();
    void onAccept();

private:
    void setupUi();
    void populateTab(QTableWidget* table, PriceBookItem::Type type);
    QTableWidget* currentTable() const;
    PriceBookItem::Type currentType() const;
    void rebuildFromPriceBook(const PriceBook& pb);

    QTabWidget* m_tabs = nullptr;
    QTableWidget* m_tableSteel = nullptr;
    QTableWidget* m_tableMesh = nullptr;
    QTableWidget* m_tableLabor = nullptr;

    QPushButton* m_addRowBtn = nullptr;
    QPushButton* m_delRowBtn = nullptr;
    QPushButton* m_resetBtn = nullptr;
    QPushButton* m_saveBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

#endif // PRICEBOOKEDITDIALOG_H
