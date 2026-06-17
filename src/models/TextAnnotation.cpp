#include "TextAnnotation.h"

TextAnnotation::TextAnnotation()
    : m_id(-1)
    , m_fontFamily("Arial")
    , m_fontSize(14)
    , m_color(Qt::black)
    , m_bold(false)
    , m_italic(false)
{
}

TextAnnotation::TextAnnotation(const QString& pageId, const QPointF& position, const QString& text)
    : m_id(-1)
    , m_pageId(pageId)
    , m_position(position)
    , m_text(text)
    , m_fontFamily("Arial")
    , m_fontSize(14)
    , m_color(Qt::black)
    , m_bold(false)
    , m_italic(false)
{
}

QString TextAnnotation::displayString() const
{
    QString preview = m_text.left(30);
    if (m_text.length() > 30) {
        preview += "...";
    }
    return QString("Text: \"%1\"").arg(preview);
}











