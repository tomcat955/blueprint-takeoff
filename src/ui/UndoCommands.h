#ifndef UNDOCOMMANDS_H
#define UNDOCOMMANDS_H

#include <QUndoCommand>
#include <QVariant>
#include <QVector>
#include "../models/TakeoffItem.h"

// Forward declarations
class MainWindow;

/**
 * @brief Field identifiers for takeoff item properties.
 */
enum class TakeoffItemField
{
    Designation,
    Notes,
    ShapeId,
    LengthSource,
    Qty
};

/**
 * @brief Undo command for adding a takeoff item.
 */
class AddTakeoffItemCommand : public QUndoCommand
{
public:
    AddTakeoffItemCommand(MainWindow* mainWindow, const TakeoffItem& item,
                          QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    MainWindow* m_mainWindow;
    TakeoffItem m_item;
    bool m_firstRedo;
};

/**
 * @brief Undo command for deleting a takeoff item.
 */
class DeleteTakeoffItemCommand : public QUndoCommand
{
public:
    DeleteTakeoffItemCommand(MainWindow* mainWindow, const TakeoffItem& item,
                             QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    MainWindow* m_mainWindow;
    TakeoffItem m_item;
    bool m_firstRedo;
};

/**
 * @brief Composite undo command for setting the same field on many takeoff
 *        items at once.
 *
 * Used by the bulk "Set Designation..." flow: select N items, pick a shape,
 * and apply the new value to every selected item with one undo entry.
 *
 * Stores each item's prior value individually so undo restores them exactly
 * (e.g., some may have already had a designation, others were blank).
 */
class SetTakeoffItemFieldGroupCommand : public QUndoCommand
{
public:
    struct Change {
        int itemId;
        QVariant oldValue;
    };

    SetTakeoffItemFieldGroupCommand(MainWindow* mainWindow,
                                    TakeoffItemField field,
                                    QVector<Change> changes,
                                    QVariant newValue,
                                    const QString& displayName,
                                    QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    MainWindow* m_mainWindow;
    TakeoffItemField m_field;
    QVector<Change> m_changes;
    QVariant m_newValue;
    bool m_firstRedo;
};

/**
 * @brief Composite undo command for deleting many takeoff items at once.
 *
 * Used by QuoteDock row delete and MeasurementPanel multi-select delete.
 * Stores deep copies of every removed item so undo can restore them all.
 */
class DeleteTakeoffItemGroupCommand : public QUndoCommand
{
public:
    DeleteTakeoffItemGroupCommand(MainWindow* mainWindow,
                                  const QVector<TakeoffItem>& items,
                                  const QString& displayName,
                                  QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    MainWindow* m_mainWindow;
    QVector<TakeoffItem> m_items;
    bool m_firstRedo;
};

/**
 * @brief Undo command for changing a takeoff item property field.
 */
class SetTakeoffItemFieldCommand : public QUndoCommand
{
public:
    SetTakeoffItemFieldCommand(MainWindow* mainWindow,
                               int itemId,
                               TakeoffItemField field,
                               const QVariant& oldValue,
                               const QVariant& newValue,
                               QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

    int id() const override;
    bool mergeWith(const QUndoCommand* other) override;

private:
    void applyValue(const QVariant& value);
    QString fieldName() const;

    MainWindow* m_mainWindow;
    int m_itemId;
    TakeoffItemField m_field;
    QVariant m_oldValue;
    QVariant m_newValue;
    bool m_firstRedo;
};

/**
 * @brief Undo command for changing the length source (Measured vs OCR).
 */
class SetLengthSourceCommand : public QUndoCommand
{
public:
    SetLengthSourceCommand(MainWindow* mainWindow,
                           int itemId,
                           LengthSource oldSource,
                           LengthSource newSource,
                           QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    MainWindow* m_mainWindow;
    int m_itemId;
    LengthSource m_oldSource;
    LengthSource m_newSource;
    bool m_firstRedo;
};

#endif // UNDOCOMMANDS_H
