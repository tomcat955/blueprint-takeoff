#include "Assembly.h"

QString Assembly::displayLabel() const
{
    if (m_qty > 1) {
        return QString("%1 [qty: %2]").arg(m_mark).arg(m_qty);
    }
    return m_mark;
}
