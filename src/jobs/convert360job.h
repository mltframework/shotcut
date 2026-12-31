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

#ifndef CONVERT360JOB_H
#define CONVERT360JOB_H

#include "abstractjob.h"
#include "gopro360encode.h"
#include "gpmf/gpmfeuler.h"

#include <atomic>
#include <memory>

class QThread;

class Convert360Job : public AbstractJob
{
    Q_OBJECT
public:
    Convert360Job(const QString &finalOutputFile,
                  const GoPro360EncodeRequest &request,
                  GpmfEuler::State state,
                  QThread::Priority priority = Settings.jobPriority());
    ~Convert360Job() override;

    void start() override;

public slots:
    void stop() override;

private slots:
    void onOpenTriggered();
    void onReadyRead() override;

protected slots:
    void onFinished(int exitCode, QProcess::ExitStatus exitStatus) override;

private:
    enum class Phase { Idle, ExtractingTelemetry, RunningFfmpeg, InjectingMetadata, Done };

    void reapWorkerThread();
    void processStderr(const QByteArray &chunk, bool flushRemainder = false);
    void startFfmpegAttempt(int index);
    void startSpatialMetadataInjection();
    void cleanupTempFiles();

    QString m_finalOutputFile;
    QString m_tempOutputFile;
    QString m_tempFinalFile;
    QString m_sendcmdFile;
    GoPro360EncodeRequest m_request;
    GoPro360EncodePlan m_plan;
    GpmfEuler::State m_state;
    Phase m_phase = Phase::Idle;
    int m_attemptIndex = 0;
    QByteArray m_stderrBuffer;
    double m_duration = 0.0;
    int m_previousPercent = 0;
    QThread *m_workerThread = nullptr;
    std::shared_ptr<std::atomic<bool>> m_cancelFlag;
};

#endif // CONVERT360JOB_H
