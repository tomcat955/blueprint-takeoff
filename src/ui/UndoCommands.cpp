#include "UndoCommands.h"
#include "MainWindow.h"

// ============================================================================
// AddTakeoffItemCommand
// ============================================================================

AddTakeoffItemCommand::AddTakeoffItemCommand(MainWindow* mainWindow,
                                             const TakeoffItem& item,
                                             QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_mainWindow(mainWindow)
    , m_item(item)
    , m_firstRedo(true)
{
    setText(QString("Add %1").arg(item.kindString()));
}

void AddTakeoffItemCommand::undo()
{
    m_mainWindow->removeTakeoffItemInternal(m_item.id());
}

void AddTakeoffItemCommand::redo()
{
    if (m_firstRedo) {
        m_firstRedo = false;
        return;
    }
    m_mainWindow->addTakeoffItemInternal(m_item);
}

// ============================================================================
// DeleteTakeoffItemCommand
// ============================================================================

DeleteTakeoffItemCommand::DeleteTakeoffItemCommand(MainWindow* mainWindow,
                                                   const TakeoffItem& item,
                                                   QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_mainWindow(mainWindow)
    , m_item(item)
    , m_firstRedo(true)
{
    setText(QString("Delete %1").arg(item.kindString()));
}

void DeleteTakeoffItemCommand::undo()
{
    m_mainWindow->addTakeoffItemInternal(m_item);
}

void DeleteTakeoffItemCommand::redo()
{
    if (m_firstRedo) {
        m_firstRedo = false;
        return;
    }
    m_mainWindow->removeTakeoffItemInternal(m_item.id());
}

// ============================================================================
// SetTakeoffItemFieldGroupCommand
// ============================================================================

SetTakeoffItemFieldGroupCommand::SetTakeoffItemFieldGroupCommand(
    MainWindow* mainWindow,
    TakeoffItemField field,
    QVector<Change> changes,
    QVariant newValue,
    const QString& displayName,
    QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_mainWindow(mainWindow)
    , m_field(field)
    , m_changes(std::move(changes))
    , m_newValue(std::move(newValue))
    , m_firstRedo(true)
{
    setText(displayName);
}

void SetTakeoffItemFieldGroupCommand::undo()
{
    for (const Change& c : m_changes) {
        m_mainWindow->setTakeoffItemFieldInternal(c.itemId, m_field, c.oldValue);
    }
}

void SetTakeoffItemFieldGroupCommand::redo()
{
    if (m_firstRedo) {
        m_firstRedo = false;
        return;
    }
    for (const Change& c : m_changes) {
        m_mainWindow->setTakeoffItemFieldInternal(c.itemId, m_field, m_newValue);
    }
}

// ============================================================================
// DeleteTakeoffItemGroupCommand
// ============================================================================

DeleteTakeoffItemGroupCommand::DeleteTakeoffItemGroupCommand(MainWindow* mainWindow,
                                                             const QVector<TakeoffItem>& items,
                                                             const QString& displayName,
                                                             QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_mainWindow(mainWindow)
    , m_items(items)
    , m_firstRedo(true)
{
    setText(displayName.isEmpty()
                ? QString("Delete %1 items").arg(items.size())
                : displayName);
}

void DeleteTakeoffItemGroupCommand::undo()
{
    // Restore every item back to the project.
    for (TakeoffItem item : m_items) {
        m_mainWindow->addTakeoffItemInternal(item);
    }
}

void DeleteTakeoffItemGroupCommand::redo()
{
    if (m_firstRedo) {
        m_firstRedo = false;
        return;
    }
    // Re-delete every item by ID.
    for (const TakeoffItem& item : m_items) {
        m_mainWindow->removeTakeoffItemInternal(item.id());
    }
}

// ============================================================================
// SetTakeoffItemFieldCommand
// ============================================================================

SetTakeoffItemFieldCommand::SetTakeoffItemFieldCommand(MainWindow* mainWindow,
                                                       int itemId,
                                                       TakeoffItemField field,
                                                       const QVariant& oldValue,
                                                       const QVariant& newValue,
                                                       QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_mainWindow(mainWindow)
    , m_itemId(itemId)
    , m_field(field)
    , m_oldValue(oldValue)
    , m_newValue(newValue)
    , m_firstRedo(true)
{
    setText(QString("Set %1").arg(fieldName()));
}

void SetTakeoffItemFieldCommand::undo()
{
    applyValue(m_oldValue);
}

void SetTakeoffItemFieldCommand::redo()
{
    if (m_firstRedo) {
        m_firstRedo = false;
        return;
    }
    applyValue(m_newValue);
}

int SetTakeoffItemFieldCommand::id() const
{
    return 1000 + m_itemId * 10 + static_cast<int>(m_field);
}

bool SetTakeoffItemFieldCommand::mergeWith(const QUndoCommand* other)
{
    if (other->id() != id()) {
        return false;
    }

    const SetTakeoffItemFieldCommand* cmd = 
        static_cast<const SetTakeoffItemFieldCommand*>(other);

    if (cmd->m_itemId != m_itemId || cmd->m_field != m_field) {
        return false;
    }

    m_newValue = cmd->m_newValue;
    return true;
}

void SetTakeoffItemFieldCommand::applyValue(const QVariant& value)
{
    m_mainWindow->setTakeoffItemFieldInternal(m_itemId, m_field, value);
}

QString SetTakeoffItemFieldCommand::fieldName() const
{
    switch (m_field) {
        case TakeoffItemField::Designation: return "Designation";
        case TakeoffItemField::Notes:       return "Notes";
        case TakeoffItemField::ShapeId:     return "Shape";
        case TakeoffItemField::Qty:         return "Quantity";
        default:                            return "Field";
    }
}

// ============================================================================
// SetLengthSourceCommand
// ============================================================================

SetLengthSourceCommand::SetLengthSourceCommand(MainWindow* mainWindow,
                                               int itemId,
                                               LengthSource oldSource,
                                               LengthSource newSource,
                                               QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_mainWindow(mainWindow)
    , m_itemId(itemId)
    , m_oldSource(oldSource)
    , m_newSource(newSource)
    , m_firstRedo(true)
{
    QString sourceName = (newSource == LengthSource::OCR) ? "OCR" : "Measured";
    setText(QString("Set Length Source to %1").arg(sourceName));
}

void SetLengthSourceCommand::undo()
{
    m_mainWindow->setTakeoffItemFieldInternal(
        m_itemId, TakeoffItemField::LengthSource, 
        QVariant::fromValue(static_cast<int>(m_oldSource)));
}

void SetLengthSourceCommand::redo()
{
    if (m_firstRedo) {
        m_firstRedo = false;
        return;
    }
    m_mainWindow->setTakeoffItemFieldInternal(
        m_itemId, TakeoffItemField::LengthSource, 
        QVariant::fromValue(static_cast<int>(m_newSource)));
}
