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

#include "Logger.h"
#include "qmltypes/qmlutilities.h"
#include "settings.h"
#include "widgets/quickwidgetreveal.h"

#include <QDir>
#include <QEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantMap>

Transcode360Dialog::Transcode360Dialog(const QString &message, QWidget *parent)
    : QDialog(parent)
    , m_message(message)
    , m_advancedVisible(Settings.convertAdvanced())
    , m_keepAdvancedOpen(m_advancedVisible)
{
    setWindowTitle(tr("Convert to Equirectangular..."));

    QQmlEngine *engine = QmlUtilities::sharedEngine();
    const QDir qmlDir = QmlUtilities::qmlDir();
    engine->addImportPath(qmlDir.absoluteFilePath(QStringLiteral("modules")));

    m_quickWidget = new QQuickWidget(engine, this);
    m_quickWidget->setResizeMode(QQuickWidget::SizeViewToRootObject);
    m_quickWidget->setClearColor(palette().window().color());

    const QUrl qmlUrl = QUrl::fromLocalFile(
        qmlDir.absoluteFilePath(QStringLiteral("dialogs/Transcode360Dialog.qml")));
    auto *component = new QQmlComponent(engine, qmlUrl, this);
    if (component->isError()) {
        LOG_ERROR() << "Failed to load" << qmlUrl.toLocalFile() << ":" << component->errorString();
    } else {
        QObject *item = component->createWithInitialProperties(
            {{QStringLiteral("dialogModel"), QVariant::fromValue<QObject *>(this)}});
        if (!item) {
            LOG_ERROR() << "Failed to create" << qmlUrl.toLocalFile() << ":"
                        << component->errorString();
        } else {
            m_quickWidget->setContent(qmlUrl, component, item);
        }
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    layout->addWidget(m_quickWidget);
    m_quickWidget->setFocus();
    QuickWidgetReveal::install(this);
}

Transcode360Dialog::~Transcode360Dialog()
{
    // Destroy the QML root item before Transcode360Dialog's members and QObject vtable tear down.
    delete m_quickWidget;
    m_quickWidget = nullptr;
}

void Transcode360Dialog::setFormatIndex(int index)
{
    const int clamped = qBound(0, index, 2);
    const auto next = static_cast<GoPro360EncodeRequest::Format>(clamped);
    if (m_format == next)
        return;
    m_format = next;
    emit formatIndexChanged();
}

QString Transcode360Dialog::formatLabel() const
{
    switch (m_format) {
    case GoPro360EncodeRequest::LossyHevcMp4:
        return tr("Lossy: I-frame–only %1").arg(QStringLiteral("HEVC/AC-3 MP4"));
    case GoPro360EncodeRequest::IntermediateProResMov:
        return tr("Intermediate: %1").arg(QStringLiteral("ProRes/PCM MOV"));
    case GoPro360EncodeRequest::LosslessFfv1Mov:
        return tr("Lossless: %1").arg(QStringLiteral("FFV1/PCM MOV"));
    }
    return QString();
}

void Transcode360Dialog::showCheckBox()
{
    if (m_showCheckBox)
        return;
    m_showCheckBox = true;
    emit showCheckBoxChanged();
}

void Transcode360Dialog::setCheckBoxChecked(bool checked)
{
    if (m_checkBoxChecked == checked)
        return;
    m_checkBoxChecked = checked;
    emit checkBoxCheckedChanged();
}

void Transcode360Dialog::setAdvancedVisible(bool visible)
{
    if (m_advancedVisible == visible)
        return;
    m_advancedVisible = visible;
    emit advancedVisibleChanged();
}

void Transcode360Dialog::setKeepAdvancedOpen(bool checked)
{
    if (m_keepAdvancedOpen == checked)
        return;
    m_keepAdvancedOpen = checked;
    Settings.setConvertAdvanced(checked);
    emit keepAdvancedOpenChanged();
}

void Transcode360Dialog::setStabilize(bool enabled)
{
    if (m_stabilize == enabled)
        return;
    m_stabilize = enabled;
    emit stabilizeChanged();
}

void Transcode360Dialog::setHorizonLevel(bool enabled)
{
    if (m_horizonLevel == enabled)
        return;
    m_horizonLevel = enabled;
    emit horizonLevelChanged();
}

void Transcode360Dialog::setDirectionLock(bool enabled)
{
    if (m_directionLock == enabled)
        return;
    m_directionLock = enabled;
    emit directionLockChanged();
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

QQuickItem *Transcode360Dialog::rootObject() const
{
    return m_quickWidget ? m_quickWidget->rootObject() : nullptr;
}

void Transcode360Dialog::changeEvent(QEvent *event)
{
    QDialog::changeEvent(event);
    if (event && event->type() == QEvent::PaletteChange && m_quickWidget)
        m_quickWidget->setClearColor(palette().window().color());
}
