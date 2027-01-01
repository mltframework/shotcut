/*
 * Copyright (c) 2016-2026 Meltytech, LLC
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

#include "ffmpegjob.h"

#include "Logger.h"
#include "dialogs/textviewerdialog.h"
#include "mainwindow.h"
#include "util.h"

#include <MltProperties.h>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>

#include <cstdio>

FfmpegJob::FfmpegJob(const QString &name,
                     const QStringList &args,
                     bool isOpenLog,
                     QThread::Priority priority)
    : AbstractJob(name, priority)
    , m_duration(0.0)
    , m_previousPercent(0)
    , m_isOpenLog(isOpenLog)
    , m_triedFallback(false)
{
    QAction *action = new QAction(tr("Open"), this);
    action->setData("Open");
    connect(action, SIGNAL(triggered()), this, SLOT(onOpenTriggered()));
    m_successActions << action;
    m_args.append("-hide_banner");
    m_args.append(args);
    setLabel(tr("Check %1").arg(Util::baseName(name)));
}

FfmpegJob::~FfmpegJob()
{
    if (objectName().contains("proxies") && objectName().contains(".pending.")) {
        QFile::remove(objectName());
    }
}

void FfmpegJob::setFallbackArgs(const QStringList &args)
{
    m_fallbackArgs = args;
}

QString FfmpegJob::executablePath()
{
    const QString shotcutPath = qApp->applicationDirPath();
    const QFileInfo ffmpegPath(shotcutPath, QStringLiteral("ffmpeg"));
    return ffmpegPath.absoluteFilePath();
}

void FfmpegJob::start()
{
    m_stderrBuffer.clear();
    const QString program = executablePath();
    setReadChannel(QProcess::StandardError);
    LOG_DEBUG() << program + " " + m_args.join(' ');
    AbstractJob::start(program, m_args);
}

void FfmpegJob::stop()
{
    setKilled(hasPostJobAction());
    write("q");
    QTimer::singleShot(3000, this, [this]() { AbstractJob::stop(); });
}

void FfmpegJob::onOpenTriggered()
{
    if (m_isOpenLog) {
        TextViewerDialog dialog(&MAIN);
        dialog.setWindowTitle(tr("FFmpeg Log"));
        dialog.setText(log());
        dialog.exec();
    } else {
        MAIN.open(objectName().toUtf8().constData());
    }
}

QStringList FfmpegJob::drainStderrLines(QByteArray &buffer,
                                        const QByteArray &chunk,
                                        bool flushRemainder)
{
    if (!chunk.isEmpty())
        buffer.append(chunk);

    QStringList lines;
    qsizetype start = 0;
    const qsizetype size = buffer.size();
    for (qsizetype i = 0; i < size; ++i) {
        const char ch = buffer.at(i);
        if (ch == '\n' || ch == '\r') {
            lines.append(QString::fromUtf8(buffer.constData() + start, i - start));
            if (ch == '\r' && i + 1 < size && buffer.at(i + 1) == '\n')
                ++i;
            start = i + 1;
        }
    }

    if (start > 0)
        buffer.remove(0, start);

    if (flushRemainder && !buffer.isEmpty()) {
        lines.append(QString::fromUtf8(buffer));
        buffer.clear();
    }
    return lines;
}

double FfmpegJob::parseTimeToSeconds(const QString &time)
{
    int h = 0, m = 0, s = 0, mil = 0;
    const int ret = std::sscanf(time.toLatin1().constData(), "%d:%d:%d.%d", &h, &m, &s, &mil);
    if (ret != 4) {
        LOG_ERROR() << "unable to parse time:" << time;
        return -1.0;
    }
    return (h * 60.0 * 60.0) + (m * 60.0) + s + (mil / 100.0);
}

bool FfmpegJob::parseProgressLine(const QString &line, double &duration, double &timeOut)
{
    if (duration == 0.0 && line.contains(QLatin1String("Duration:"))) {
        QString dur = line.mid(line.indexOf(QLatin1String("Duration:")) + 9);
        dur = dur.left(dur.indexOf(QLatin1Char(',')));
        const double parsed = parseTimeToSeconds(dur.trimmed());
        if (parsed > 0.0)
            duration = parsed;
        return false;
    }
    if (duration > 0.0 && line.startsWith(QLatin1String("frame="))) {
        const int timeIdx = line.indexOf(QLatin1String("time="));
        const int bitrateIdx = line.indexOf(QLatin1String(" bitrate"));
        if (timeIdx >= 0 && bitrateIdx > timeIdx + 5) {
            const QString timeStr = line.mid(timeIdx + 5, bitrateIdx - (timeIdx + 5)).trimmed();
            const double parsed = parseTimeToSeconds(timeStr);
            if (parsed >= 0.0) {
                timeOut = parsed;
                return true;
            }
        }
    }
    return false;
}

void FfmpegJob::onFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    processStderr(readAll(), true);
    const bool failed = exitStatus != QProcess::NormalExit || exitCode != 0;
    if (failed && !stopped() && !m_triedFallback && !m_fallbackArgs.isEmpty()) {
        m_triedFallback = true;
        m_stderrBuffer.clear();
        m_duration = 0.0;
        m_previousPercent = 0;
        const QString message(tr("Hardware decode or scale failed; retrying with a software "
                                 "decoder and scaler."));
        appendToLog(message + QLatin1Char('\n'));
        LOG_INFO() << message;
        m_args = QStringList{QStringLiteral("-hide_banner")};
        m_args.append(m_fallbackArgs);
        QTimer::singleShot(0, this, [this]() {
            if (stopped()) {
                AbstractJob::onFinished(1, QProcess::NormalExit);
                return;
            }
            const QString program = executablePath();
            setReadChannel(QProcess::StandardError);
            LOG_DEBUG() << program + " " + m_args.join(' ');
            startProcess(program, m_args);
        });
        return;
    }
    AbstractJob::onFinished(exitCode, exitStatus);
}

void FfmpegJob::processStderr(const QByteArray &chunk, bool flushRemainder)
{
    const QStringList lines = drainStderrLines(m_stderrBuffer, chunk, flushRemainder);
    for (const QString &msg : lines) {
        if (!msg.startsWith(QLatin1String("frame=")) && !msg.trimmed().isEmpty()) {
            appendToLog(msg + QLatin1Char('\n'));
        }
        const bool hadDuration = m_duration > 0.0;
        double time = -1.0;
        if (parseProgressLine(msg, m_duration, time)) {
            int percent = qBound(0, qRound(time * 100.0 / m_duration), 100);
            if (percent != m_previousPercent) {
                emit progressUpdated(m_item, percent);
                m_previousPercent = percent;
            }
        } else if (!hadDuration && m_duration > 0.0) {
            emit progressUpdated(m_item, 0);
        }
    }
}

void FfmpegJob::onReadyRead()
{
    processStderr(readAll(), false);
}
