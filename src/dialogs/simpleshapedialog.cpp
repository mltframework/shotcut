/*
 * Copyright (c) 2026 Meltytech, LLC
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "simpleshapedialog.h"

#include "qmltypes/colordialog.h"
#include "qmltypes/qmlapplication.h"
#include "util.h"
#include "widgets/servicepresetwidget.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSizePolicy>
#include <QToolButton>
#include <QVBoxLayout>

#include <memory>

static const QString kTransparent = QObject::tr("transparent");

static QString colorToString(const QColor &color)
{
    return (color == QColor(0, 0, 0, 0)) ? kTransparent
                                         : QString::asprintf("#%02X%02X%02X%02X",
                                                             qAlpha(color.rgba()),
                                                             qRed(color.rgba()),
                                                             qGreen(color.rgba()),
                                                             qBlue(color.rgba()));
}

static QString colorStringToResource(const QString &s)
{
    return (s == kTransparent) ? QStringLiteral("#00000000") : s;
}

SimpleShapeDialog::SimpleShapeDialog(QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("SimpleShapeDialog"));
    setWindowTitle(tr("Simple Shape"));
    setWindowModality(QmlApplication::dialogModality());
    setMinimumWidth(420);

    m_defaultTitle = tr("Simple Shape");
    auto layout = new QVBoxLayout(this);

    m_nameEdit = new QLineEdit(m_defaultTitle, this);
    m_nameEdit->setAlignment(Qt::AlignCenter);
    Util::setColorsToHighlight(m_nameEdit, QPalette::Base);
    layout->addWidget(m_nameEdit);

    m_preset = new ServicePresetWidget(this);
    Mlt::Properties preset;
    preset.set("resource", "#FFFFFFFF");
    m_preset->saveDefaultPreset(preset);
    preset.set("resource", "#FF000000");
    m_preset->savePreset(preset, tr("black"));
    preset.set("resource", "#00000000");
    m_preset->savePreset(preset, tr("transparent"));
    m_preset->loadPresets();
    connect(m_preset, &ServicePresetWidget::selected, this, [this](void *properties) {
        std::unique_ptr<Mlt::Properties> loaded(static_cast<Mlt::Properties *>(properties));
        if (loaded && loaded->is_valid())
            loadPreset(*loaded);
    });
    connect(m_preset, &ServicePresetWidget::saveClicked, this, [this]() {
        Mlt::Properties properties;
        properties.set("resource",
                       colorStringToResource(m_colorLabel->text()).toLatin1().constData());
        m_preset->savePreset(properties);
    });
    layout->addWidget(m_preset);

    auto colorRow = new QHBoxLayout;
    auto colorButton = new QPushButton(tr("Color..."), this);
    connect(colorButton, &QPushButton::clicked, this, [this]() { chooseColor(); });
    colorRow->addWidget(colorButton);
    m_colorLabel = new QLabel(this);
    m_colorLabel->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Preferred);
    m_colorLabel->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    colorRow->addWidget(m_colorLabel);
    colorRow->addStretch();
    layout->addLayout(colorRow);

    layout->addWidget(new QLabel(tr("Shape"), this));
    auto shapeRow = new QHBoxLayout;
    auto addShape = [this, shapeRow](Shape shape, const QString &name) {
        auto button = new QToolButton(this);
        button->setText(name);
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setIconSize(QSize(72, 48));
        button->setMinimumSize(110, 90);
        button->setAutoRaise(false);
        connect(button, &QToolButton::clicked, this, [this, shape]() { choose(shape); });
        shapeRow->addWidget(button);
        return button;
    };
    m_circleButton = addShape(Circle, tr("Circle"));
    m_ellipseButton = addShape(Ellipse, tr("Ellipse"));
    m_rectangleButton = addShape(Rectangle, tr("Rectangle"));
    layout->addLayout(shapeRow);
    layout->addStretch();

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    setColor(Qt::white);
}

QString SimpleShapeDialog::shapeName() const
{
    switch (m_shape) {
    case Ellipse:
        return tr("Ellipse");
    case Rectangle:
        return tr("Rectangle");
    case Circle:
    default:
        return tr("Circle");
    }
}

QString SimpleShapeDialog::caption() const
{
    const QString text = m_nameEdit->text().trimmed();
    if (text.isEmpty() || text == m_defaultTitle)
        return shapeName();
    return text;
}

void SimpleShapeDialog::choose(Shape shape)
{
    m_shape = shape;
    accept();
}

void SimpleShapeDialog::chooseColor()
{
    const QColor next = ColorDialog::getColor(m_color, this, tr("Color"));
    if (!next.isValid())
        return;
    setColor(next);
}

void SimpleShapeDialog::setColor(const QColor &color)
{
    m_color = color;
    m_colorLabel->setText(colorToString(color));
    m_colorLabel->setStyleSheet(
        QStringLiteral("color: %1; background-color: %2").arg(Util::textColor(color), color.name()));
    updateIcons();
}

void SimpleShapeDialog::loadPreset(Mlt::Properties &properties)
{
    const QString resource = QString::fromUtf8(properties.get("resource"));
    QColor color(resource);
    if (!color.isValid())
        return;
    setColor(color);
}

void SimpleShapeDialog::updateIcons()
{
    m_circleButton->setIcon(shapePixmap(Circle));
    m_ellipseButton->setIcon(shapePixmap(Ellipse));
    m_rectangleButton->setIcon(shapePixmap(Rectangle));
}

QPixmap SimpleShapeDialog::shapePixmap(Shape shape) const
{
    QPixmap pixmap(72, 48);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_color);
    const QRectF box(4, 4, 64, 40);
    if (shape == Circle)
        painter.drawEllipse(QRectF(16, 4, 40, 40));
    else if (shape == Ellipse)
        painter.drawEllipse(box);
    else
        painter.drawRect(box);
    return pixmap;
}
