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

#ifndef SIMPLESHAPEDIALOG_H
#define SIMPLESHAPEDIALOG_H

#include <QColor>
#include <QDialog>
#include <QPixmap>

namespace Mlt {
class Properties;
}

class QLabel;
class QLineEdit;
class QToolButton;
class ServicePresetWidget;

class SimpleShapeDialog : public QDialog
{
    Q_OBJECT

public:
    enum Shape { Circle, Ellipse, Rectangle };

    explicit SimpleShapeDialog(QWidget *parent = nullptr);

    Shape shape() const { return m_shape; }
    QColor color() const { return m_color; }
    QString shapeName() const;
    QString caption() const;

private:
    void choose(Shape shape);
    void chooseColor();
    void setColor(const QColor &color);
    void loadPreset(Mlt::Properties &properties);
    void updateIcons();
    QPixmap shapePixmap(Shape shape) const;

    Shape m_shape{Circle};
    QColor m_color{Qt::white};
    QString m_defaultTitle;
    QLineEdit *m_nameEdit;
    QLabel *m_colorLabel;
    ServicePresetWidget *m_preset;
    QToolButton *m_circleButton;
    QToolButton *m_ellipseButton;
    QToolButton *m_rectangleButton;
};

#endif // SIMPLESHAPEDIALOG_H
