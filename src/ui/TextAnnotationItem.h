#ifndef TEXTANNOTATIONITEM_H
#define TEXTANNOTATIONITEM_H

#include <QGraphicsTextItem>
#include <QFont>
#include <QColor>
#include "../models/TextAnnotation.h"

/**
 * @brief Graphics item for displaying and editing text annotations on blueprints.
 * 
 * Supports inline editing: clicking on the item enables text editing mode.
 * When focus is lost, the annotation is saved. Style changes are reflected
 * in real-time on the display.
 */
class TextAnnotationItem : public QGraphicsTextItem
{
    Q_OBJECT

public:
    explicit TextAnnotationItem(QGraphicsItem* parent = nullptr);
    TextAnnotationItem(const TextAnnotation& annotation, QGraphicsItem* parent = nullptr);
    ~TextAnnotationItem() override;

    // Annotation ID (database)
    int annotationId() const { return m_annotationId; }
    void setAnnotationId(int id) { m_annotationId = id; }

    // Page association
    QString pageId() const { return m_pageId; }
    void setPageId(const QString& pageId) { m_pageId = pageId; }

    // Convert to/from TextAnnotation model
    TextAnnotation toAnnotation() const;
    void fromAnnotation(const TextAnnotation& annotation);

    // Style accessors
    QString fontFamily() const;
    void setFontFamily(const QString& family);

    int fontSize() const;
    void setFontSize(int size);

    QColor textColor() const;
    void setTextColor(const QColor& color);

    bool isBold() const;
    void setBold(bool bold);

    bool isItalic() const;
    void setItalic(bool italic);

    // Enable editing mode
    void startEditing();
    void finishEditing();
    bool isEditing() const { return m_isEditing; }

    // Set the style bar reference (to check focus)
    void setStyleBar(QWidget* styleBar) { m_styleBar = styleBar; }

    // Set fixed width for text wrapping (from drawn rectangle)
    void setFixedTextWidth(double width);
    double fixedTextWidth() const { return m_fixedWidth; }

    // Type identification for scene queries
    enum { Type = UserType + 100 };
    int type() const override { return Type; }

signals:
    /**
     * @brief Emitted when editing starts (for showing style bar).
     */
    void editingStarted(TextAnnotationItem* item);

    /**
     * @brief Emitted when editing finishes (for saving).
     */
    void editingFinished(TextAnnotationItem* item);

    /**
     * @brief Emitted when text content changes.
     */
    void textChanged(TextAnnotationItem* item);

    /**
     * @brief Emitted when the item should be deleted (empty text on finish).
     */
    void deleteRequested(TextAnnotationItem* item);

protected:
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;
    QRectF boundingRect() const override;
    QPainterPath shape() const override;  // Larger hit area for easier clicking

private:
    void updateFont();
    void applyStyle();

    int m_annotationId = -1;
    QString m_pageId;
    QString m_fontFamily = "Arial";
    int m_fontSize = 14;
    QColor m_color = Qt::black;
    bool m_bold = false;
    bool m_italic = false;
    bool m_isEditing = false;
    bool m_isNew = true;  // True until first save
    QWidget* m_styleBar = nullptr;  // Reference to style bar for focus checking
    double m_fixedWidth = -1;  // Fixed width for word wrap (-1 = auto)
};

#endif // TEXTANNOTATIONITEM_H

