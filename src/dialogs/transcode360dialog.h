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

#ifndef TRANSCODE360DIALOG_H
#define TRANSCODE360DIALOG_H

#include "gopro360encode.h"
#include "gpmf/gpmfeuler.h"

#include <QDialog>

namespace Ui {
class Transcode360Dialog;
}

class Transcode360Dialog : public QDialog
{
    Q_OBJECT

public:
    explicit Transcode360Dialog(const QString &message, QWidget *parent = nullptr);
    ~Transcode360Dialog() override;

    GoPro360EncodeRequest::Format format() const { return m_format; }
    void showCheckBox();
    bool isCheckBoxChecked() const { return m_isChecked; }

    bool stabilize() const;
    bool horizonLevel() const;
    bool directionLock() const;
    GpmfEuler::State stabilizationState() const;

private slots:
    void on_horizontalSlider_valueChanged(int position);
    void on_checkBox_clicked(bool checked);
    void on_advancedCheckBox_clicked(bool checked);

private:
    Ui::Transcode360Dialog *ui;
    GoPro360EncodeRequest::Format m_format = GoPro360EncodeRequest::LossyHevcMp4;
    bool m_isChecked = false;
};

#endif // TRANSCODE360DIALOG_H
