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

#include "transcode360dialog.h"
#include "ui_transcode360dialog.h"

#include "settings.h"

#include <QPushButton>

Transcode360Dialog::Transcode360Dialog(const QString &message, QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::Transcode360Dialog)
{
    ui->setupUi(this);
    setWindowTitle(tr("Convert to Equirectangular..."));
    ui->messageLabel->setText(message);
    ui->checkBox->hide();

    // Horizon Level and Direction Lock both imply Stabilize.
    ui->stabilizeCheckBox->setChecked(true);
    ui->horizonLevelCheckBox->setChecked(true);
    ui->directionLockCheckBox->setChecked(false);
    connect(ui->stabilizeCheckBox,
            &QCheckBox::toggled,
            ui->horizonLevelCheckBox,
            &QWidget::setEnabled);
    connect(ui->stabilizeCheckBox,
            &QCheckBox::toggled,
            ui->directionLockCheckBox,
            &QWidget::setEnabled);

    QPushButton *advancedButton = new QPushButton(tr("Advanced"));
    advancedButton->setCheckable(true);
    connect(advancedButton, &QPushButton::toggled, ui->advancedWidget, &QWidget::setVisible);
    const bool showAdvanced = Settings.convertAdvanced();
    if (!showAdvanced) {
        ui->advancedWidget->hide();
    }
    advancedButton->setChecked(showAdvanced);
    ui->advancedCheckBox->setChecked(showAdvanced);
    ui->buttonBox->addButton(advancedButton, QDialogButtonBox::ActionRole);

    on_horizontalSlider_valueChanged(static_cast<int>(m_format));
}

Transcode360Dialog::~Transcode360Dialog()
{
    delete ui;
}

void Transcode360Dialog::showCheckBox()
{
    ui->checkBox->show();
}

bool Transcode360Dialog::stabilize() const
{
    return ui->stabilizeCheckBox->isChecked();
}

bool Transcode360Dialog::horizonLevel() const
{
    return stabilize() && ui->horizonLevelCheckBox->isChecked();
}

bool Transcode360Dialog::directionLock() const
{
    return stabilize() && ui->directionLockCheckBox->isChecked();
}

GpmfEuler::State Transcode360Dialog::stabilizationState() const
{
    if (!stabilize())
        return GpmfEuler::State::AllOff;
    if (horizonLevel() && directionLock())
        return GpmfEuler::State::AllOn;
    if (horizonLevel())
        return GpmfEuler::State::HorizonLevel;
    if (directionLock())
        return GpmfEuler::State::WorldLock;
    return GpmfEuler::State::AntiShake;
}

void Transcode360Dialog::on_horizontalSlider_valueChanged(int position)
{
    switch (position) {
    case 0:
        ui->formatLabel->setText(tr("Lossy: I-frame–only %1").arg("HEVC/AC-3 MP4"));
        m_format = GoPro360EncodeRequest::LossyHevcMp4;
        break;
    case 1:
        ui->formatLabel->setText(tr("Intermediate: %1").arg("ProRes/PCM MOV"));
        m_format = GoPro360EncodeRequest::IntermediateProResMov;
        break;
    case 2:
        ui->formatLabel->setText(tr("Lossless: %1").arg("FFV1/PCM MOV"));
        m_format = GoPro360EncodeRequest::LosslessFfv1Mov;
        break;
    }
}

void Transcode360Dialog::on_checkBox_clicked(bool checked)
{
    m_isChecked = checked;
}

void Transcode360Dialog::on_advancedCheckBox_clicked(bool checked)
{
    Settings.setConvertAdvanced(checked);
}
