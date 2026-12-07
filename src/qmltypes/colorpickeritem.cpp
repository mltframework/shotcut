/*
 * Copyright (c) 2014-2026 Meltytech, LLC
 * Inspiration: KDENLIVE colorpickerwidget.cpp by Till Theato (root@ttill.de)
 * Inspiration: QColorDialog.cpp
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

#include "colorpickeritem.h"
#include "Logger.h"
#include "mltcontroller.h"
#include "videowidget.h"

#include <QApplication>
#include <QGuiApplication>
#include <QImage>
#include <QScreen>
#include <QTimer>

#if defined(Q_OS_UNIX) && !defined(Q_OS_MAC)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

ColorPickerItem::ColorPickerItem(QObject *parent)
    : QObject(parent)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MAC)
    qDBusRegisterMetaType<QColor>();
#endif

    connect(this, &ColorPickerItem::pickColor, &m_selector, &ScreenSelector::startSelection);
    connect(&m_selector, &ScreenSelector::screenSelected, this, &ColorPickerItem::screenSelected);
    connect(&m_selector, &ScreenSelector::cancelled, this, &ColorPickerItem::cancelled);
}

void ColorPickerItem::screenSelected(const QRect &rect)
{
    m_selectedRect = rect;
#if defined(Q_OS_UNIX) && !defined(Q_OS_MAC)
    if (m_selector.useDBus())
        QTimer::singleShot(0, this, &ColorPickerItem::grabColorDBus);
    else
#endif
        // Give the frame buffer time to clear the selector window before
        // grabbing the color.
        QTimer::singleShot(200, this, &ColorPickerItem::grabColor);
}

void ColorPickerItem::grabColor()
{
    const QRect selectedRect = m_selectedRect.normalized();
    QImage image;

    // Grab directly from the video preview framebuffer when the selection
    // overlaps the player (needed for Vulkan/XWayland where root-window
    // capture cannot read the Vulkan swapchain).
    if (auto *videoWidget = qobject_cast<Mlt::VideoWidget *>(MLT.videoWidget());
        videoWidget && videoWidget->isVisible()) {
        const QRect widgetGlobalRect(videoWidget->mapToGlobal(QPoint(0, 0)), videoWidget->size());
        const QRect overlap = selectedRect.intersected(widgetGlobalRect);
        if (!overlap.isEmpty()
            && QApplication::topLevelAt(overlap.center()) == videoWidget->window()) {
            const QImage framebuffer = videoWidget->grabFramebuffer();
            if (!framebuffer.isNull()) {
                const qreal dpr = videoWidget->devicePixelRatio() > 0
                                      ? videoWidget->devicePixelRatio()
                                      : 1.0;
                const QPoint topLeft = videoWidget->mapFromGlobal(overlap.topLeft());
                const QRect fbRect(qRound(topLeft.x() * dpr),
                                   qRound(topLeft.y() * dpr),
                                   qMax(1, qRound(overlap.width() * dpr)),
                                   qMax(1, qRound(overlap.height() * dpr)));
                const QRect clipped = fbRect.intersected(framebuffer.rect());
                if (!clipped.isEmpty()) {
                    image = framebuffer.copy(clipped);
                }
            }
        }
    }

    if (image.isNull()) {
        QScreen *screen = QGuiApplication::screenAt(selectedRect.topLeft());
        if (!screen) {
            emit cancelled();
            return;
        }
        QPixmap screenGrab = screen->grabWindow(0,
                                                selectedRect.x() - screen->geometry().x(),
                                                selectedRect.y() - screen->geometry().y(),
                                                selectedRect.width(),
                                                selectedRect.height());
        image = screenGrab.toImage();
    }

    if (image.isNull()) {
        emit cancelled();
        return;
    }

    qint64 numPixel = qMax<qint64>(qint64(image.width()) * image.height(), 1);
    qint64 sumR = 0;
    qint64 sumG = 0;
    qint64 sumB = 0;

    for (int x = 0; x < image.width(); ++x) {
        for (int y = 0; y < image.height(); ++y) {
            QColor color = image.pixelColor(x, y);
            sumR += color.red();
            sumG += color.green();
            sumB += color.blue();
        }
    }

    QColor avgColor(int(sumR / numPixel), int(sumG / numPixel), int(sumB / numPixel));
    emit colorPicked(avgColor);
}

#if defined(Q_OS_UNIX) && !defined(Q_OS_MAC)

QDBusArgument &operator<<(QDBusArgument &arg, const QColor &color)
{
    arg.beginStructure();
    arg << color.redF() << color.greenF() << color.blueF();
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, QColor &color)
{
    double red, green, blue;
    arg.beginStructure();
    arg >> red >> green >> blue;
    color.setRedF(red);
    color.setGreenF(green);
    color.setBlueF(blue);
    arg.endStructure();

    return arg;
}

void ColorPickerItem::grabColorDBus()
{
    // Remove any stale response connection before opening a new portal request.
    if (!m_requestPath.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(QString(),
                                                 m_requestPath,
                                                 QLatin1String("org.freedesktop.portal.Request"),
                                                 QLatin1String("Response"),
                                                 this,
                                                 SLOT(gotColorResponse(uint, QVariantMap)));
        m_requestPath.clear();
    }

    QDBusMessage message
        = QDBusMessage::createMethodCall(QLatin1String("org.freedesktop.portal.Desktop"),
                                         QLatin1String("/org/freedesktop/portal/desktop"),
                                         QLatin1String("org.freedesktop.portal.Screenshot"),
                                         QLatin1String("PickColor"));
    message << QLatin1String("x11:") << QVariantMap{};
    QDBusPendingCall pendingCall = QDBusConnection::sessionBus().asyncCall(message);
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(pendingCall, this);
    connect(watcher,
            &QDBusPendingCallWatcher::finished,
            this,
            [this](QDBusPendingCallWatcher *watcher) {
                QDBusPendingReply<QDBusObjectPath> reply = *watcher;
                if (reply.isError()) {
                    LOG_WARNING() << "Unable to get DBus reply: " << reply.error().message();
                    emit cancelled();
                } else {
                    m_requestPath = reply.value().path();
                    QDBusConnection::sessionBus().connect(QString(),
                                                          m_requestPath,
                                                          QLatin1String(
                                                              "org.freedesktop.portal.Request"),
                                                          QLatin1String("Response"),
                                                          this,
                                                          SLOT(gotColorResponse(uint, QVariantMap)));
                }
                watcher->deleteLater();
            });
}

void ColorPickerItem::gotColorResponse(uint response, const QVariantMap &results)
{
    if (!m_requestPath.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(QString(),
                                                 m_requestPath,
                                                 QLatin1String("org.freedesktop.portal.Request"),
                                                 QLatin1String("Response"),
                                                 this,
                                                 SLOT(gotColorResponse(uint, QVariantMap)));
        m_requestPath.clear();
    }

    if (!response) {
        if (results.contains(QLatin1String("color"))) {
            const QColor color = qdbus_cast<QColor>(results.value(QLatin1String("color")));
            LOG_DEBUG() << "picked" << color;
            emit colorPicked(color);
        } else {
            emit cancelled();
        }
    } else {
        LOG_WARNING() << "Failed to grab screen" << response << results;
        emit cancelled();
    }
}

#endif
