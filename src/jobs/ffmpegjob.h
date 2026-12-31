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

#ifndef FFMPEGJOB_H
#define FFMPEGJOB_H

#include "abstractjob.h"

#include <QStringList>

class FfmpegJob : public AbstractJob
{
    Q_OBJECT
public:
    FfmpegJob(const QString &name,
              const QStringList &args,
              bool isOpenLog = true,
              QThread::Priority priority = Settings.jobPriority());
    virtual ~FfmpegJob();
    void start();
    // Used when the first command fails. Retried once, without changing the output file.
    void setFallbackArgs(const QStringList &args);

    static QString executablePath();
    static QStringList drainStderrLines(QByteArray &buffer,
                                        const QByteArray &chunk,
                                        bool flushRemainder = false);
    static double parseTimeToSeconds(const QString &time);
    static bool parseProgressLine(const QString &line, double &duration, double &timeOut);

public slots:
    virtual void stop();

private slots:
    void onOpenTriggered();
    void onReadyRead();

protected slots:
    void onFinished(int exitCode, QProcess::ExitStatus exitStatus) override;

private:
    void processStderr(const QByteArray &chunk, bool flushRemainder = false);

    QStringList m_args;
    QStringList m_fallbackArgs;
    QByteArray m_stderrBuffer;
    double m_duration;
    int m_previousPercent;
    bool m_isOpenLog;
    bool m_triedFallback;
};

#endif // FFMPEGJOB_H
