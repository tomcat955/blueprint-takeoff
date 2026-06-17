#ifndef TEXTANNOTATION_H
#define TEXTANNOTATION_H

#include <QString>
#include <QPointF>
#include <QColor>

/**
 * @brief Represents a text annotation placed on a blueprint page.
 * 
 * TextAnnotation stores the text content, position, and styling
 * for user-created labels on blueprint pages. Supports font customization
 * including family, size, color, and bold/italic styles.
 */
class TextAnnotation
{
public:
    TextAnnotation();
    TextAnnotation(const QString& pageId, const QPointF& position, const QString& text);

    // Identity
    int id() const { return m_id; }
    void setId(int id) { m_id = id; }

    QString pageId() const { return m_pageId; }
    void setPageId(const QString& pageId) { m_pageId = pageId; }

    // Position (top-left in page pixels)
    QPointF position() const { return m_position; }
    void setPosition(const QPointF& pos) { m_position = pos; }

    double x() const { return m_position.x(); }
    double y() const { return m_position.y(); }

    // Text content
    QString text() const { return m_text; }
    void setText(const QString& text) { m_text = text; }

    // Font styling
    QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString& family) { m_fontFamily = family; }

    int fontSize() const { return m_fontSize; }
    void setFontSize(int size) { m_fontSize = qBound(8, size, 72); }

    QColor color() const { return m_color; }
    void setColor(const QColor& color) { m_color = color; }

    bool bold() const { return m_bold; }
    void setBold(bool bold) { m_bold = bold; }

    bool italic() const { return m_italic; }
    void setItalic(bool italic) { m_italic = italic; }

    // Utility
    bool isEmpty() const { return m_text.trimmed().isEmpty(); }
    bool isValid() const { return m_id >= 0 && !m_pageId.isEmpty(); }

    // Display helpers
    QString displayString() const;

private:
    int m_id = -1;
    QString m_pageId;
    QPointF m_position;
    QString m_text;
    QString m_fontFamily = "Arial";
    int m_fontSize = 14;
    QColor m_color = Qt::black;
    bool m_bold = false;
    bool m_italic = false;
};

#endif // TEXTANNOTATION_H











