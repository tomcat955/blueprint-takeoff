#include "TextStyleBar.h"
#include "TextAnnotationItem.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QColorDialog>
#include <QGraphicsView>
#include <QFontDatabase>
#include <QScreen>
#include <QDebug>

TextStyleBar::TextStyleBar(QWidget* parent)
    : QWidget(parent)
{
    setupUi();
    
    // Start hidden
    hide();
    
    // Set window flags for floating toolbar appearance
    // Use Qt::Popup to ensure it captures all mouse events
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_ShowWithoutActivating);
    
    // Ensure we receive mouse events and don't let them pass through
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
}

TextStyleBar::~TextStyleBar()
{
}

void TextStyleBar::setupUi()
{
    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(4);

    // Font family dropdown
    m_fontCombo = new QComboBox(this);
    m_fontCombo->setMinimumWidth(100);
    m_fontCombo->setMaximumWidth(150);
    m_fontCombo->setFocusPolicy(Qt::NoFocus);  // Don't steal focus from text item
    
    // Add common fonts
    QStringList fonts = {"Arial", "Times New Roman", "Helvetica", "Courier New", 
                         "Verdana", "Georgia", "Tahoma", "Trebuchet MS"};
    
    // Also add system fonts
    QFontDatabase fontDb;
    QStringList systemFonts = fontDb.families();
    for (const QString& f : fonts) {
        if (systemFonts.contains(f)) {
            m_fontCombo->addItem(f);
        }
    }
    // If the common fonts aren't available, add first few system fonts
    if (m_fontCombo->count() == 0) {
        for (int i = 0; i < qMin(8, systemFonts.size()); ++i) {
            m_fontCombo->addItem(systemFonts[i]);
        }
    }
    layout->addWidget(m_fontCombo);

    // Font size dropdown
    m_sizeCombo = new QComboBox(this);
    m_sizeCombo->setMaximumWidth(60);
    m_sizeCombo->setFocusPolicy(Qt::NoFocus);  // Don't steal focus from text item
    QList<int> sizes = {8, 10, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 64, 72};
    for (int size : sizes) {
        m_sizeCombo->addItem(QString::number(size), size);
    }
    m_sizeCombo->setCurrentIndex(3);  // Default 14
    layout->addWidget(m_sizeCombo);

    // Separator
    QFrame* sep1 = new QFrame(this);
    sep1->setFrameShape(QFrame::VLine);
    sep1->setFrameShadow(QFrame::Sunken);
    layout->addWidget(sep1);

    // Color button
    m_colorButton = new QPushButton(this);
    m_colorButton->setFixedSize(24, 24);
    m_colorButton->setToolTip("Text Color");
    m_colorButton->setFocusPolicy(Qt::NoFocus);  // Don't steal focus
    updateColorButton();
    layout->addWidget(m_colorButton);

    // Separator
    QFrame* sep2 = new QFrame(this);
    sep2->setFrameShape(QFrame::VLine);
    sep2->setFrameShadow(QFrame::Sunken);
    layout->addWidget(sep2);

    // Bold button
    m_boldButton = new QPushButton("B", this);
    m_boldButton->setFixedSize(24, 24);
    m_boldButton->setCheckable(true);
    m_boldButton->setToolTip("Bold");
    m_boldButton->setFocusPolicy(Qt::NoFocus);  // Don't steal focus
    QFont boldFont = m_boldButton->font();
    boldFont.setBold(true);
    m_boldButton->setFont(boldFont);
    layout->addWidget(m_boldButton);

    // Italic button
    m_italicButton = new QPushButton("I", this);
    m_italicButton->setFixedSize(24, 24);
    m_italicButton->setCheckable(true);
    m_italicButton->setToolTip("Italic");
    m_italicButton->setFocusPolicy(Qt::NoFocus);  // Don't steal focus
    QFont italicFont = m_italicButton->font();
    italicFont.setItalic(true);
    m_italicButton->setFont(italicFont);
    layout->addWidget(m_italicButton);

    setLayout(layout);

    // Style the bar
    setStyleSheet(R"(
        TextStyleBar {
            background-color: #f0f0f0;
            border: 1px solid #999;
            border-radius: 4px;
        }
        QComboBox {
            padding: 2px 4px;
        }
        QPushButton {
            border: 1px solid #999;
            border-radius: 3px;
            background-color: white;
        }
        QPushButton:checked {
            background-color: #cce5ff;
            border-color: #66b3ff;
        }
        QPushButton:hover {
            background-color: #e6e6e6;
        }
    )");

    // Connect signals
    connect(m_fontCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &TextStyleBar::onFontChanged);
    connect(m_sizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &TextStyleBar::onSizeChanged);
    connect(m_colorButton, &QPushButton::clicked,
            this, &TextStyleBar::onColorClicked);
    connect(m_boldButton, &QPushButton::toggled,
            this, &TextStyleBar::onBoldToggled);
    connect(m_italicButton, &QPushButton::toggled,
            this, &TextStyleBar::onItalicToggled);
}

void TextStyleBar::attachToItem(TextAnnotationItem* item)
{
    m_attachedItem = item;
    if (item) {
        updateFromItem();
        show();
    } else {
        hide();
    }
}

void TextStyleBar::detach()
{
    m_attachedItem = nullptr;
    hide();
}

void TextStyleBar::positionNear(const QRectF& sceneRect, QGraphicsView* view)
{
    if (!view) return;
    
    // Map scene rect to view coordinates, then to global
    QRect viewRect = view->mapFromScene(sceneRect).boundingRect();
    QPoint topLeft = view->mapToGlobal(viewRect.topLeft());
    
    // Position above the text item
    int x = topLeft.x();
    int y = topLeft.y() - height() - 8;
    
    // Ensure it stays on screen
    QRect screenGeom = view->screen()->availableGeometry();
    if (y < screenGeom.top()) {
        // Position below instead
        y = view->mapToGlobal(viewRect.bottomLeft()).y() + 8;
    }
    if (x + width() > screenGeom.right()) {
        x = screenGeom.right() - width();
    }
    if (x < screenGeom.left()) {
        x = screenGeom.left();
    }
    
    move(x, y);
}

void TextStyleBar::updateFromItem()
{
    if (!m_attachedItem) return;
    
    m_updatingControls = true;
    
    // Update font combo
    QString family = m_attachedItem->fontFamily();
    int fontIndex = m_fontCombo->findText(family);
    if (fontIndex >= 0) {
        m_fontCombo->setCurrentIndex(fontIndex);
    }
    
    // Update size combo
    int size = m_attachedItem->fontSize();
    int sizeIndex = m_sizeCombo->findData(size);
    if (sizeIndex >= 0) {
        m_sizeCombo->setCurrentIndex(sizeIndex);
    } else {
        // Add custom size if not in list
        m_sizeCombo->addItem(QString::number(size), size);
        m_sizeCombo->setCurrentIndex(m_sizeCombo->count() - 1);
    }
    
    // Update color
    m_currentColor = m_attachedItem->textColor();
    updateColorButton();
    
    // Update bold/italic
    m_boldButton->setChecked(m_attachedItem->isBold());
    m_italicButton->setChecked(m_attachedItem->isItalic());
    
    m_updatingControls = false;
}

void TextStyleBar::applyToItem()
{
    if (!m_attachedItem || m_updatingControls) return;
    
    m_attachedItem->setFontFamily(m_fontCombo->currentText());
    m_attachedItem->setFontSize(m_sizeCombo->currentData().toInt());
    m_attachedItem->setTextColor(m_currentColor);
    m_attachedItem->setBold(m_boldButton->isChecked());
    m_attachedItem->setItalic(m_italicButton->isChecked());
    
    emit styleChanged();
}

void TextStyleBar::onFontChanged(int index)
{
    Q_UNUSED(index)
    applyToItem();
}

void TextStyleBar::onSizeChanged(int index)
{
    Q_UNUSED(index)
    applyToItem();
}

void TextStyleBar::onColorClicked()
{
    QColor newColor = QColorDialog::getColor(m_currentColor, this, "Select Text Color");
    if (newColor.isValid()) {
        m_currentColor = newColor;
        updateColorButton();
        applyToItem();
    }
}

void TextStyleBar::onBoldToggled(bool checked)
{
    Q_UNUSED(checked)
    applyToItem();
}

void TextStyleBar::onItalicToggled(bool checked)
{
    Q_UNUSED(checked)
    applyToItem();
}

void TextStyleBar::updateColorButton()
{
    QString style = QString("background-color: %1; border: 1px solid #666;").arg(m_currentColor.name());
    m_colorButton->setStyleSheet(style);
}

