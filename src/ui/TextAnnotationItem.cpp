#include "TextAnnotationItem.h"

#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QKeyEvent>
#include <QGraphicsSceneMouseEvent>
#include <QTextCursor>
#include <QTextDocument>
#include <QApplication>
#include <QWidget>
#include <QCursor>
#include <QDebug>

TextAnnotationItem::TextAnnotationItem(QGraphicsItem* parent)
    : QGraphicsTextItem(parent)
{
    setFlag(QGraphicsItem::ItemIsMovable, true);
    setFlag(QGraphicsItem::ItemIsSelectable, true);
    setFlag(QGraphicsItem::ItemIsFocusable, true);
    
    // Start with editing disabled - user must double-click or explicitly start
    setTextInteractionFlags(Qt::NoTextInteraction);
    
    // Set default font
    applyStyle();
    
    // Set default text
    setPlainText("Text");
    
    // Set z-value to be above blueprint but below temporary items
    setZValue(50);
}

TextAnnotationItem::TextAnnotationItem(const TextAnnotation& annotation, QGraphicsItem* parent)
    : QGraphicsTextItem(parent)
{
    setFlag(QGraphicsItem::ItemIsMovable, true);
    setFlag(QGraphicsItem::ItemIsSelectable, true);
    setFlag(QGraphicsItem::ItemIsFocusable, true);
    
    setTextInteractionFlags(Qt::NoTextInteraction);
    setZValue(50);
    
    fromAnnotation(annotation);
    m_isNew = false;  // Loaded from database
}

TextAnnotationItem::~TextAnnotationItem()
{
}

TextAnnotation TextAnnotationItem::toAnnotation() const
{
    TextAnnotation annotation;
    annotation.setId(m_annotationId);
    annotation.setPageId(m_pageId);
    annotation.setPosition(pos());
    annotation.setText(toPlainText());
    annotation.setFontFamily(m_fontFamily);
    annotation.setFontSize(m_fontSize);
    annotation.setColor(m_color);
    annotation.setBold(m_bold);
    annotation.setItalic(m_italic);
    return annotation;
}

void TextAnnotationItem::fromAnnotation(const TextAnnotation& annotation)
{
    m_annotationId = annotation.id();
    m_pageId = annotation.pageId();
    m_fontFamily = annotation.fontFamily();
    m_fontSize = annotation.fontSize();
    m_color = annotation.color();
    m_bold = annotation.bold();
    m_italic = annotation.italic();
    
    setPos(annotation.position());
    applyStyle();
    setPlainText(annotation.text());
}

QString TextAnnotationItem::fontFamily() const
{
    return m_fontFamily;
}

void TextAnnotationItem::setFontFamily(const QString& family)
{
    if (m_fontFamily != family) {
        m_fontFamily = family;
        applyStyle();
    }
}

int TextAnnotationItem::fontSize() const
{
    return m_fontSize;
}

void TextAnnotationItem::setFontSize(int size)
{
    size = qBound(8, size, 72);
    if (m_fontSize != size) {
        m_fontSize = size;
        applyStyle();
    }
}

QColor TextAnnotationItem::textColor() const
{
    return m_color;
}

void TextAnnotationItem::setTextColor(const QColor& color)
{
    if (m_color != color) {
        m_color = color;
        setDefaultTextColor(color);
    }
}

bool TextAnnotationItem::isBold() const
{
    return m_bold;
}

void TextAnnotationItem::setBold(bool bold)
{
    if (m_bold != bold) {
        m_bold = bold;
        applyStyle();
    }
}

bool TextAnnotationItem::isItalic() const
{
    return m_italic;
}

void TextAnnotationItem::setItalic(bool italic)
{
    if (m_italic != italic) {
        m_italic = italic;
        applyStyle();
    }
}

void TextAnnotationItem::startEditing()
{
    if (m_isEditing) return;
    
    m_isEditing = true;
    setTextInteractionFlags(Qt::TextEditorInteraction);
    setFocus(Qt::MouseFocusReason);
    
    // Select all text for easy replacement
    QTextCursor cursor = textCursor();
    cursor.select(QTextCursor::Document);
    setTextCursor(cursor);
    
    emit editingStarted(this);
}

void TextAnnotationItem::finishEditing()
{
    if (!m_isEditing) return;
    
    m_isEditing = false;
    setTextInteractionFlags(Qt::NoTextInteraction);
    
    // Clear selection
    QTextCursor cursor = textCursor();
    cursor.clearSelection();
    setTextCursor(cursor);
    
    // If text is empty, request deletion
    QString text = toPlainText().trimmed();
    if (text.isEmpty()) {
        emit deleteRequested(this);
    } else {
        m_isNew = false;
        emit editingFinished(this);
    }
}

void TextAnnotationItem::focusInEvent(QFocusEvent* event)
{
    QGraphicsTextItem::focusInEvent(event);
    
    // If clicked while not editing, start editing
    if (!m_isEditing && event->reason() == Qt::MouseFocusReason) {
        startEditing();
    }
}

void TextAnnotationItem::focusOutEvent(QFocusEvent* event)
{
    QGraphicsTextItem::focusOutEvent(event);
    
    if (!m_isEditing) return;
    
    // Check if there's an active popup (combo box dropdown) - don't finish editing
    if (QApplication::activePopupWidget()) {
        return;
    }
    
    // Check if focus went to the style bar or its children - don't finish editing
    if (m_styleBar) {
        QWidget* focusWidget = QApplication::focusWidget();
        if (focusWidget) {
            // Check if the focus widget is the style bar or a child of it
            QWidget* parent = focusWidget;
            while (parent) {
                if (parent == m_styleBar) {
                    // Focus went to style bar - don't finish editing
                    return;
                }
                parent = parent->parentWidget();
            }
        }
        
        // Also check if the style bar itself or any child is under the mouse
        QPoint globalPos = QCursor::pos();
        QWidget* widgetUnderMouse = QApplication::widgetAt(globalPos);
        if (widgetUnderMouse) {
            QWidget* parent = widgetUnderMouse;
            while (parent) {
                if (parent == m_styleBar) {
                    return;
                }
                parent = parent->parentWidget();
            }
        }
    }
    
    // Finish editing when focus is truly lost
    finishEditing();
}

void TextAnnotationItem::keyPressEvent(QKeyEvent* event)
{
    // Escape cancels editing
    if (event->key() == Qt::Key_Escape) {
        // If new and user presses Escape, delete it
        if (m_isNew) {
            emit deleteRequested(this);
            return;
        }
        finishEditing();
        return;
    }
    
    // Enter/Return finishes editing (Shift+Enter for newline)
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!(event->modifiers() & Qt::ShiftModifier)) {
            finishEditing();
            return;
        }
    }
    
    QGraphicsTextItem::keyPressEvent(event);
    emit textChanged(this);
}

void TextAnnotationItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event)
{
    if (!m_isEditing) {
        startEditing();
    }
    QGraphicsTextItem::mouseDoubleClickEvent(event);
}

void TextAnnotationItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget)
{
    QRectF textRect = QGraphicsTextItem::boundingRect();
    
    // Always draw a subtle border so the text box is visible and easy to click
    painter->save();
    if (m_isEditing) {
        // White background with dashed border when editing
        painter->setBrush(QColor(255, 255, 255, 200));
        painter->setPen(QPen(QColor(0, 120, 215), 2, Qt::DashLine));
    } else if (isSelected()) {
        // Blue border when selected (not editing)
        painter->setBrush(QColor(255, 255, 255, 100));
        painter->setPen(QPen(QColor(0, 120, 215), 2));
    } else {
        // Light gray border when idle - makes it visible and clickable
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(QColor(180, 180, 180), 1));
    }
    painter->drawRect(textRect.adjusted(-2, -2, 2, 2));
    painter->restore();
    
    QGraphicsTextItem::paint(painter, option, widget);
}

QRectF TextAnnotationItem::boundingRect() const
{
    // Always expand bounding rect slightly to include any editing border
    // This avoids issues with dynamic size changes during repaints
    QRectF rect = QGraphicsTextItem::boundingRect();
    return rect.adjusted(-5, -5, 5, 5);
}

QPainterPath TextAnnotationItem::shape() const
{
    // Return a larger hit area for easier selection/clicking
    QPainterPath path;
    QRectF rect = QGraphicsTextItem::boundingRect();
    // Expand hit area by 8 pixels on each side
    path.addRect(rect.adjusted(-8, -8, 8, 8));
    return path;
}

void TextAnnotationItem::updateFont()
{
    QFont f(m_fontFamily, m_fontSize);
    f.setBold(m_bold);
    f.setItalic(m_italic);
    setFont(f);
}

void TextAnnotationItem::applyStyle()
{
    updateFont();
    setDefaultTextColor(m_color);
}

void TextAnnotationItem::setFixedTextWidth(double width)
{
    m_fixedWidth = width;
    if (width > 0) {
        setTextWidth(width);
    } else {
        setTextWidth(-1);  // Auto width
    }
}

