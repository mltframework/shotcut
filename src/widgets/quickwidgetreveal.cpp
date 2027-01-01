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

#include "quickwidgetreveal.h"

#include <QEvent>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QWidget>

void QuickWidgetReveal::install(QWidget *window, std::function<void()> onRevealed)
{
    if (!window)
        return;
    if (auto *existing = window->findChild<QuickWidgetReveal *>(QString(),
                                                                Qt::FindDirectChildrenOnly)) {
        if (onRevealed)
            existing->m_onRevealed = std::move(onRevealed);
        return;
    }
    new QuickWidgetReveal(window, std::move(onRevealed));
}

QuickWidgetReveal::QuickWidgetReveal(QWidget *window, std::function<void()> onRevealed)
    : QObject(window)
    , m_window(window)
    , m_onRevealed(std::move(onRevealed))
{
    if (!window->isVisible() && supportsOpacityReveal())
        window->setWindowOpacity(0.0);

    m_revealTimer.setSingleShot(true);
    m_revealTimer.setInterval(120);
    connect(&m_revealTimer, &QTimer::timeout, this, &QuickWidgetReveal::reveal);

    m_fallbackTimer.setSingleShot(true);
    m_fallbackTimer.setInterval(600);
    connect(&m_fallbackTimer, &QTimer::timeout, this, &QuickWidgetReveal::reveal);

    window->installEventFilter(this);
}

bool QuickWidgetReveal::supportsOpacityReveal()
{
    const QString platform = QGuiApplication::platformName();
    return platform != QLatin1String("offscreen") && !platform.startsWith(QLatin1String("wayland"));
}

bool QuickWidgetReveal::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_window || !m_window)
        return QObject::eventFilter(watched, event);

    switch (event->type()) {
    case QEvent::Show:
        if (m_window->windowOpacity() < 1.0) {
            disconnectSignals();
            m_waitingForReveal = true;
            m_revealTimer.stop();
            m_fallbackTimer.start();
            for (QQuickWidget *quickWidget : m_window->findChildren<QQuickWidget *>()) {
                if (quickWidget->window() != m_window || !quickWidget->isVisibleTo(m_window))
                    continue;
                m_trackedQuickWidgets.append(quickWidget);
                if (QQuickWindow *quickWindow = quickWidget->quickWindow()) {
                    m_connections.append(connect(quickWindow,
                                                 &QQuickWindow::afterRendering,
                                                 this,
                                                 &QuickWidgetReveal::onAfterRendering,
                                                 Qt::QueuedConnection));
                }
                if (quickWidget->resizeMode() == QQuickWidget::SizeViewToRootObject) {
                    if (QQuickItem *root = quickWidget->rootObject()) {
                        m_connections.append(
                            connect(root, &QQuickItem::widthChanged, this, [this]() {
                                if (m_waitingForReveal)
                                    m_revealTimer.stop();
                            }));
                        m_connections.append(
                            connect(root, &QQuickItem::heightChanged, this, [this]() {
                                if (m_waitingForReveal)
                                    m_revealTimer.stop();
                            }));
                    }
                }
                quickWidget->update();
            }
        } else if (m_onRevealed) {
            m_fallbackTimer.start();
        }
        break;
    case QEvent::Hide:
        m_waitingForReveal = false;
        m_revealTimer.stop();
        m_fallbackTimer.stop();
        disconnectSignals();
        if (supportsOpacityReveal())
            m_window->setWindowOpacity(0.0);
        break;
    case QEvent::Resize:
        if (m_waitingForReveal)
            m_revealTimer.stop();
        break;
    default:
        break;
    }

    return QObject::eventFilter(watched, event);
}

void QuickWidgetReveal::disconnectSignals()
{
    for (const QMetaObject::Connection &connection : m_connections)
        disconnect(connection);
    m_connections.clear();
    m_trackedQuickWidgets.clear();
}

void QuickWidgetReveal::onAfterRendering()
{
    if (!m_waitingForReveal)
        return;
    for (const QPointer<QQuickWidget> &quickWidget : m_trackedQuickWidgets) {
        if (!quickWidget || quickWidget->resizeMode() != QQuickWidget::SizeViewToRootObject)
            continue;
        QQuickItem *root = quickWidget->rootObject();
        if (!root)
            continue;
        const QSize expectedSize(qRound(root->width()), qRound(root->height()));
        if (expectedSize.isEmpty() || quickWidget->size() != expectedSize)
            return;
    }
    if (!m_revealTimer.isActive())
        m_revealTimer.start();
}

void QuickWidgetReveal::reveal()
{
    m_waitingForReveal = false;
    m_revealTimer.stop();
    m_fallbackTimer.stop();
    disconnectSignals();
    if (m_window && m_window->windowOpacity() < 1.0)
        m_window->setWindowOpacity(1.0);
    if (m_onRevealed)
        m_onRevealed();
}
