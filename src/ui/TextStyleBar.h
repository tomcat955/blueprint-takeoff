#ifndef TEXTSTYLEBAR_H
#define TEXTSTYLEBAR_H

#include <QWidget>
#include <QComboBox>
#include <QPushButton>
#include <QColor>

class TextAnnotationItem;

/**
 * @brief Floating toolbar for styling text annotations.
 * 
 * Shows when a text annotation is being edited, allowing the user
 * to change font family, size, color, and bold/italic styling.
 * Positioned near the active text item.
 */
class TextStyleBar : public QWidget
{
    Q_OBJECT

public:
    explicit TextStyleBar(QWidget* parent = nullptr);
    ~TextStyleBar() override;

    /**
     * @brief Attach to a text annotation item and show the bar.
     * Updates controls to reflect item's current style.
     */
    void attachToItem(TextAnnotationItem* item);

    /**
     * @brief Detach from current item and hide the bar.
     */
    void detach();

    /**
     * @brief Get the currently attached item.
     */
    TextAnnotationItem* attachedItem() const { return m_attachedItem; }

    /**
     * @brief Position the bar near the given scene rect.
     * @param sceneRect The text item's bounding rect in scene coordinates
     * @param view The view for coordinate mapping
     */
    void positionNear(const QRectF& sceneRect, class QGraphicsView* view);

signals:
    /**
     * @brief Emitted when any style property changes.
     */
    void styleChanged();

private slots:
    void onFontChanged(int index);
    void onSizeChanged(int index);
    void onColorClicked();
    void onBoldToggled(bool checked);
    void onItalicToggled(bool checked);

private:
    void setupUi();
    void updateFromItem();
    void applyToItem();
    void updateColorButton();

    QComboBox* m_fontCombo;
    QComboBox* m_sizeCombo;
    QPushButton* m_colorButton;
    QPushButton* m_boldButton;
    QPushButton* m_italicButton;

    TextAnnotationItem* m_attachedItem = nullptr;
    QColor m_currentColor = Qt::black;
    bool m_updatingControls = false;  // Prevent feedback loops
};

#endif // TEXTSTYLEBAR_H

