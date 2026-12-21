/*
 * Copyright (c) 2012-2026 Meltytech, LLC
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

#include "servicepresetwidget.h"
#include "ui_servicepresetwidget.h"

#include "Logger.h"
#include "qmltypes/qmlapplication.h"
#include "settings.h"

#include <QColor>
#include <QDir>
#include <QInputDialog>
#include <QMessageBox>

ServicePresetWidget::ServicePresetWidget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ServicePresetWidget)
    , m_widgetName(parent->objectName())
{
    ui->setupUi(this);
}

ServicePresetWidget::~ServicePresetWidget()
{
    delete ui;
}

// This should be called after saveDefaultPreset()
void ServicePresetWidget::loadPresets()
{
    // build the presets combo
    ui->presetCombo->clear();
    QDir dir(Settings.appDataLocation());
    if (dir.cd("presets")) {
        ui->presetCombo->addItems(dir.entryList(QDir::Files));
        QStringList entries = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Executable);
        for (const auto &s : std::as_const(entries)) {
            if (s == m_widgetName && dir.cd(s)) {
                ui->presetCombo->addItem("", "");
                QStringList entries2 = dir.entryList(QDir::Files | QDir::Readable);
                for (const auto &s2 : std::as_const(entries2)) {
                    // Exclude .webp files from presets
                    if (!s2.endsWith(".webp", Qt::CaseInsensitive))
                        ui->presetCombo->addItem(s2);
                }
                dir.cdUp();
            }
        }
    }
}

static QDir presetDir(const QString &widgetName)
{
    QDir dir(Settings.appDataLocation());
    if (!dir.exists())
        dir.mkpath(dir.path());
    if (!dir.cd("presets")) {
        if (dir.mkdir("presets"))
            dir.cd("presets");
    }
    if (!dir.cd(widgetName)) {
        if (dir.mkdir(widgetName))
            dir.cd(widgetName);
    }
    return dir;
}

static void saveProperties(const Mlt::Properties &properties, const QString &filePath)
{
    // Save properties as YAML to file.
    char *yamlStr = const_cast<Mlt::Properties &>(properties).serialise_yaml();
    QString yaml = yamlStr;
    free(yamlStr);
    QFile yamlFile(filePath);
    if (!yamlFile.open(QIODevice::WriteOnly)) {
        LOG_ERROR() << "Failed to save preset: " << filePath;
    } else {
        yamlFile.write(yaml.toUtf8());
        yamlFile.close();
    }
}

void ServicePresetWidget::saveDefaultPreset(const Mlt::Properties &properties)
{
    savePreset(properties, tr("(defaults)"));
}

void ServicePresetWidget::saveColorPresets()
{
    const struct
    {
        Qt::GlobalColor color;
        QString name;
    } kPresets[] = {
        {Qt::black, tr("black")},
        {Qt::white, tr("white")},
        {Qt::darkGray, tr("dark gray")},
        {Qt::gray, tr("gray")},
        {Qt::lightGray, tr("light gray")},
        {Qt::red, tr("red")},
        {Qt::green, tr("green")},
        {Qt::blue, tr("blue")},
        {Qt::cyan, tr("cyan")},
        {Qt::magenta, tr("magenta")},
        {Qt::yellow, tr("yellow")},
        {Qt::darkRed, tr("dark red")},
        {Qt::darkGreen, tr("dark green")},
        {Qt::darkBlue, tr("dark blue")},
        {Qt::darkCyan, tr("dark cyan")},
        {Qt::darkMagenta, tr("dark magenta")},
        {Qt::darkYellow, tr("dark yellow")},
        {Qt::transparent, tr("transparent")},
    };
    QDir dir = presetDir(m_widgetName);
    Mlt::Properties preset;
    for (const auto &entry : kPresets) {
        const QString resource = QColor(entry.color).name(QColor::HexArgb).toUpper();
        preset.set("resource", resource.toLatin1().constData());
        saveProperties(preset, dir.filePath(entry.name));
    }
}

void ServicePresetWidget::savePreset(const Mlt::Properties &properties)
{
    QInputDialog dialog(this);
    dialog.setInputMode(QInputDialog::TextInput);
    dialog.setWindowTitle(tr("Save Preset"));
    dialog.setLabelText(tr("Name:"));
    dialog.setWindowModality(QmlApplication::dialogModality());
    int r = dialog.exec();
    QString preset = dialog.textValue();
    if (r == QDialog::Accepted && !preset.isEmpty()) {
        QDir dir = presetDir(m_widgetName);
        saveProperties(properties, dir.filePath(preset));

        // add the preset and select it
        loadPresets();
        for (int i = 0; i < ui->presetCombo->count(); i++) {
            if (ui->presetCombo->itemText(i) == preset) {
                ui->presetCombo->setCurrentIndex(i);
                break;
            }
        }
    }
}

void ServicePresetWidget::savePreset(const Mlt::Properties &properties, QString name)
{
    QDir dir = presetDir(m_widgetName);
    saveProperties(properties, dir.filePath(name));
}

void ServicePresetWidget::on_presetCombo_activated(int index)
{
    QString preset = ui->presetCombo->itemText(index);
    QDir dir(Settings.appDataLocation());
    Mlt::Properties *properties;

    if (!dir.cd("presets") || !dir.cd(m_widgetName))
        return;

    // Detect the preset file format
    bool isYaml = false;
    QFile presetFile(dir.filePath(preset));
    if (presetFile.open(QIODevice::ReadOnly)) {
        isYaml = (presetFile.readLine(4) == "---");
        presetFile.close();
    }

    if (isYaml) {
        // Load from YAML file.
        properties = Mlt::Properties::parse_yaml(dir.filePath(preset).toUtf8().constData());
    } else {
        // Load from legacy preset file.
        properties = new Mlt::Properties;
        properties->load(dir.filePath(preset).toUtf8().constData());
    }

    emit selected(properties);
}

void ServicePresetWidget::on_savePresetButton_clicked()
{
    emit saveClicked();
}

void ServicePresetWidget::on_deletePresetButton_clicked()
{
    QString preset = ui->presetCombo->currentText();
    QMessageBox dialog(QMessageBox::Question,
                       tr("Delete Preset"),
                       tr("Are you sure you want to delete %1?").arg(preset),
                       QMessageBox::No | QMessageBox::Yes,
                       this);
    dialog.setDefaultButton(QMessageBox::Yes);
    dialog.setEscapeButton(QMessageBox::No);
    dialog.setWindowModality(QmlApplication::dialogModality());
    int result = dialog.exec();
    if (result == QMessageBox::Yes) {
        QDir dir(Settings.appDataLocation());

        if (dir.cd("presets") && dir.cd(m_widgetName))
            QFile(dir.filePath(preset)).remove();

        ui->presetCombo->removeItem(ui->presetCombo->currentIndex());
        ui->presetCombo->setCurrentIndex(0);
    }
}

void ServicePresetWidget::setPreset(const QString &name)
{
    for (int i = 0; i < ui->presetCombo->count(); i++) {
        if (ui->presetCombo->itemText(i) == name) {
            ui->presetCombo->setCurrentIndex(i);
            break;
        }
    }
}
