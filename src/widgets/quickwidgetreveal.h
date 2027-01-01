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

#ifndef QUICKWIDGETREVEAL_H
#define QUICKWIDGETREVEAL_H

#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

class QQuickWidget;
class QWidget;

class QuickWidgetReveal : public QObject
{
    Q_OBJECT

public:
    // Hides a top-level window containing QQuickWidget children via windowOpacity
    // until their initial QML layout and rendering settle, avoiding a white/resize
    // flash on first show.
    static void install(QWidget *window, std::function<void()> onRevealed = {});

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    explicit QuickWidgetReveal(QWidget *window, std::function<void()> onRevealed);

    static bool supportsOpacityReveal();
    void disconnectSignals();
    void onAfterRendering();
    void reveal();

    QPointer<QWidget> m_window;
    std::function<void()> m_onRevealed;
    QTimer m_revealTimer;
    QTimer m_fallbackTimer;
    QList<QPointer<QQuickWidget>> m_trackedQuickWidgets;
    QList<QMetaObject::Connection> m_connections;
    bool m_waitingForReveal = false;
};

#endif // QUICKWIDGETREVEAL_H
