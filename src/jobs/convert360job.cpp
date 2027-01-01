/*
 * Copyright (c) 2026-2027 Meltytech, LLC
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

#include "convert360job.h"

#include "Logger.h"
#include "ffmpegjob.h"
#include "mainwindow.h"
#include "spatialmedia/spatialmedia.h"
#include "util.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSignalBlocker>
#include <QTemporaryFile>
#include <QThread>
#include <QTimer>

#include <filesystem>
#include <system_error>

namespace {

std::filesystem::path toFsPath(const QString &path)
{
#ifdef Q_OS_WIN
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(QFile::encodeName(path).constData());
#endif
}

QString createTempOutputPath(const QString &finalOutputFile,
                             GoPro360EncodeRequest::Format format,
                             const QString &tag = QStringLiteral("pending"))
{
    const QFileInfo fi(finalOutputFile);
    QString suffix = fi.suffix();
    if (suffix.isEmpty()) {
        suffix = (format == GoPro360EncodeRequest::LossyHevcMp4) ? QStringLiteral("mp4")
                                                                 : QStringLiteral("mov");
    }
    const QString candidate = QStringLiteral("%1/.%2.shotcut-360-%3.%4")
                                  .arg(fi.path(), fi.completeBaseName(), tag, suffix);
    return Util::getNextFile(candidate);
}

bool publishTempFile(const QString &tempPath, const QString &finalPath, QString *errorOut)
{
    std::error_code ec;
    std::filesystem::rename(toFsPath(tempPath), toFsPath(finalPath), ec);
    if (ec) {
        if (errorOut)
            *errorOut = QString::fromLocal8Bit(ec.message().c_str());
        return false;
    }
    return true;
}

} // namespace

Convert360Job::Convert360Job(const QString &finalOutputFile,
                             const GoPro360EncodeRequest &request,
                             GpmfEuler::State state,
                             QThread::Priority priority)
    : AbstractJob(finalOutputFile, priority)
    , m_finalOutputFile(finalOutputFile)
    , m_request(request)
    , m_state(state)
    , m_cancelFlag(std::make_shared<std::atomic<bool>>(false))
{
    QAction *action = new QAction(tr("Open"), this);
    action->setData("Open");
    connect(action, &QAction::triggered, this, &Convert360Job::onOpenTriggered);
    m_successActions << action;
    setLabel(tr("Convert %1").arg(Util::baseName(finalOutputFile)));
    setTarget(finalOutputFile);

    // Ensure temp files are removed on every terminal path, including QProcess::FailedToStart.
    connect(this, &AbstractJob::finished, this, [this]() {
        m_phase = Phase::Done;
        setPauseActionsEnabled(false);
        cleanupTempFiles();
    });
}

Convert360Job::~Convert360Job()
{
    m_cancelFlag->store(true);
    QSignalBlocker signalBlocker(this);
    if (state() != QProcess::NotRunning) {
        if (paused())
            resume();
        kill();
        waitForFinished(3000);
    }
    reapWorkerThread();
    cleanupTempFiles();
}

void Convert360Job::reapWorkerThread()
{
    if (m_workerThread) {
        m_workerThread->wait();
        delete m_workerThread;
        m_workerThread = nullptr;
    }
}

void Convert360Job::cleanupTempFiles()
{
    if (!m_tempOutputFile.isEmpty()) {
        QFile::remove(m_tempOutputFile);
        m_tempOutputFile.clear();
    }
    if (!m_tempFinalFile.isEmpty()) {
        QFile::remove(m_tempFinalFile);
        m_tempFinalFile.clear();
    }
    if (!m_sendcmdFile.isEmpty()) {
        QFile::remove(m_sendcmdFile);
        m_sendcmdFile.clear();
    }
}

void Convert360Job::start()
{
    if (isRunning())
        return;

    // Wait for any worker from a previously stopped run before starting anew.
    reapWorkerThread();
    cleanupTempFiles();

    m_cancelFlag = std::make_shared<std::atomic<bool>>(false);
    m_attemptIndex = 0;
    m_duration = 0.0;
    m_previousPercent = 0;
    m_tempOutputFile = createTempOutputPath(m_finalOutputFile, m_request.format);
    m_request.outputFile = m_tempOutputFile;
    m_request.sendcmdFile.clear();

    AbstractJob::start();
    setPauseActionsEnabled(false);

    if (m_state == GpmfEuler::State::AllOff) {
        m_plan = buildGoPro360EncodePlan(m_request);
        startFfmpegAttempt(0);
        return;
    }

    m_phase = Phase::ExtractingTelemetry;
    appendToLog(tr("Reading GoPro GPMF orientation telemetry...\n"));

    const QString inputFile = m_request.inputFile;
    const GpmfEuler::State state = m_state;
    const auto cancelFlag = m_cancelFlag;

    // Reserve the sendcmd path on the main thread before spawning the worker so
    // ~Convert360Job() -> cleanupTempFiles() always removes it even if the
    // queued completion callback is dropped during destruction.
    QString reservedCmdPath;
    {
        QTemporaryFile tmp(QDir::tempPath() + QStringLiteral("/shotcut-360-XXXXXX.cmd"));
        tmp.setAutoRemove(false);
        if (tmp.open()) {
            reservedCmdPath = tmp.fileName();
            tmp.close();
        }
    }
    if (reservedCmdPath.isEmpty()) {
        const QString msg = tr("Unable to extract GoPro stabilization telemetry (%1); continuing "
                               "without stabilization.")
                                .arg(tr("Unable to create temporary sendcmd file."));
        appendToLog(msg + QLatin1Char('\n'));
        LOG_WARNING() << msg;
        m_plan = buildGoPro360EncodePlan(m_request);
        startFfmpegAttempt(0);
        return;
    }
    m_sendcmdFile = reservedCmdPath;

    // ~Convert360Job() joins m_workerThread before destruction, so `this` remains valid
    // for the full lifetime of the worker thread.
    m_workerThread = QThread::create([this, inputFile, state, cancelFlag, reservedCmdPath]() {
        const GpmfEuler::Result result = GpmfEuler::computeFromFile(inputFile,
                                                                    state,
                                                                    cancelFlag.get());
        bool wroteCmd = false;
        QString writeError;
        if (!cancelFlag->load() && result.ok && !result.euler.isEmpty()) {
            wroteCmd = GpmfEuler::writeSendcmdFile(reservedCmdPath,
                                                   result.euler,
                                                   result.fps,
                                                   &writeError);
        }
        if (!wroteCmd || cancelFlag->load()) {
            QFile::remove(reservedCmdPath);
            wroteCmd = false;
        }

        QMetaObject::invokeMethod(
            this,
            [this, cancelFlag, result, reservedCmdPath, wroteCmd, writeError]() {
                if (cancelFlag != m_cancelFlag)
                    return;
                reapWorkerThread();
                if (cancelFlag->load() || stopped()) {
                    m_phase = Phase::Done;
                    cleanupTempFiles();
                    AbstractJob::onFinished(1, QProcess::NormalExit);
                    return;
                }

                if (!result.warning.isEmpty()) {
                    appendToLog(result.warning + QLatin1Char('\n'));
                    LOG_WARNING() << result.warning;
                }

                if (wroteCmd) {
                    m_request.sendcmdFile = reservedCmdPath;
                    appendToLog(tr("Generated %1 orientation commands at %2 fps.\n")
                                    .arg(result.euler.size())
                                    .arg(GpmfEuler::exactFps(result.fps), 0, 'f', 3));
                } else {
                    QFile::remove(m_sendcmdFile);
                    m_sendcmdFile.clear();
                    QString reason = !writeError.isEmpty() ? writeError : result.error;
                    if (reason.isEmpty())
                        reason = tr("no orientation telemetry found");
                    const QString msg
                        = tr("Unable to extract GoPro stabilization telemetry (%1); continuing "
                             "without stabilization.")
                              .arg(reason);
                    appendToLog(msg + QLatin1Char('\n'));
                    LOG_WARNING() << msg;
                }

                m_plan = buildGoPro360EncodePlan(m_request);
                startFfmpegAttempt(0);
            },
            Qt::QueuedConnection);
    });
    m_workerThread->start();
}

void Convert360Job::startFfmpegAttempt(int index)
{
    if (m_cancelFlag->load() || stopped()) {
        m_phase = Phase::Done;
        cleanupTempFiles();
        AbstractJob::onFinished(1, QProcess::NormalExit);
        return;
    }
    if (index < 0 || index >= m_plan.attempts.size()) {
        m_phase = Phase::Done;
        cleanupTempFiles();
        AbstractJob::onFinished(1, QProcess::NormalExit);
        return;
    }

    m_phase = Phase::RunningFfmpeg;
    m_attemptIndex = index;
    m_stderrBuffer.clear();
    m_duration = 0.0;
    m_previousPercent = 0;

    const GoPro360EncodePlan::Attempt &attempt = m_plan.attempts[index];
    QStringList args;
    args << QStringLiteral("-hide_banner");
    args << attempt.args;

    const QString program = FfmpegJob::executablePath();
    setReadChannel(QProcess::StandardError);
    LOG_DEBUG() << program + " " + args.join(QLatin1Char(' '));
    appendToLog(QStringLiteral("%1: %2 %3\n")
                    .arg(attempt.description, program, args.join(QLatin1Char(' '))));
    startProcess(program, args);
}

void Convert360Job::stop()
{
    m_cancelFlag->store(true);
    setKilled(true);
    setPauseActionsEnabled(false);
    if (m_phase == Phase::RunningFfmpeg && state() != QProcess::NotRunning) {
        if (paused()) {
            AbstractJob::stop();
            return;
        }
        write("q");
        const auto cancelFlag = m_cancelFlag;
        QTimer::singleShot(3000, this, [this, cancelFlag]() {
            if (cancelFlag == m_cancelFlag && state() != QProcess::NotRunning)
                AbstractJob::stop();
        });
    }
}

void Convert360Job::onOpenTriggered()
{
    MAIN.open(objectName().toUtf8().constData());
}

void Convert360Job::onFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_phase != Phase::RunningFfmpeg) {
        AbstractJob::onFinished(exitCode, exitStatus);
        return;
    }

    processStderr(readAll(), true);
    setPauseActionsEnabled(false);

    const bool failed = exitStatus != QProcess::NormalExit || exitCode != 0;
    if (failed && !stopped() && !m_cancelFlag->load()
        && m_attemptIndex + 1 < m_plan.attempts.size()) {
        QFile::remove(m_tempOutputFile);
        const QString msg = tr("%1 failed; retrying with %2.")
                                .arg(m_plan.attempts[m_attemptIndex].description,
                                     m_plan.attempts[m_attemptIndex + 1].description);
        appendToLog(msg + QLatin1Char('\n'));
        LOG_INFO() << msg;
        const int nextAttempt = m_attemptIndex + 1;
        const auto cancelFlag = m_cancelFlag;
        QTimer::singleShot(0, this, [this, nextAttempt, cancelFlag]() {
            if (cancelFlag == m_cancelFlag)
                startFfmpegAttempt(nextAttempt);
        });
        return;
    }

    if (failed || stopped() || m_cancelFlag->load()) {
        m_phase = Phase::Done;
        cleanupTempFiles();
        AbstractJob::onFinished(exitCode, exitStatus);
        return;
    }

    startSpatialMetadataInjection();
}

void Convert360Job::startSpatialMetadataInjection()
{
    reapWorkerThread();
    m_phase = Phase::InjectingMetadata;
    setPauseActionsEnabled(false);
    appendToLog(tr("Injecting equirectangular spatial metadata...\n"));
    emit progressUpdated(m_item, 96);

    const QString tempOutput = m_tempOutputFile;
    m_tempFinalFile = createTempOutputPath(m_finalOutputFile,
                                           m_request.format,
                                           QStringLiteral("spatial"));
    const QString tempFinal = m_tempFinalFile;
    const auto cancelFlag = m_cancelFlag;

    m_workerThread = QThread::create([this, tempOutput, tempFinal, cancelFlag]() {
        const bool ok = SpatialMedia::injectSpherical(tempOutput.toUtf8().constData(),
                                                      tempFinal.toUtf8().constData(),
                                                      cancelFlag.get());
        if (!ok || cancelFlag->load())
            QFile::remove(tempFinal);

        QMetaObject::invokeMethod(
            this,
            [this, cancelFlag, ok]() {
                if (cancelFlag != m_cancelFlag)
                    return;
                reapWorkerThread();
                m_phase = Phase::Done;

                if (ok && !stopped() && !cancelFlag->load()) {
                    QString renameError;
                    if (publishTempFile(m_tempFinalFile, m_finalOutputFile, &renameError)) {
                        m_tempFinalFile.clear();
                        cleanupTempFiles();
                        appendToLog(tr("Equirectangular spatial metadata written.\n"));
                        AbstractJob::onFinished(0, QProcess::NormalExit);
                    } else {
                        cleanupTempFiles();
                        appendToLog(tr("Failed to write output file %1: %2\n")
                                        .arg(m_finalOutputFile, renameError));
                        LOG_ERROR()
                            << "Failed to publish" << m_finalOutputFile << ":" << renameError;
                        AbstractJob::onFinished(1, QProcess::NormalExit);
                    }
                } else {
                    cleanupTempFiles();
                    if (!ok && !cancelFlag->load()) {
                        appendToLog(tr("Failed to inject equirectangular spatial metadata.\n"));
                        LOG_ERROR()
                            << "SpatialMedia::injectSpherical failed for" << m_finalOutputFile;
                    }
                    AbstractJob::onFinished(1, QProcess::NormalExit);
                }
            },
            Qt::QueuedConnection);
    });
    m_workerThread->start();
}

void Convert360Job::processStderr(const QByteArray &chunk, bool flushRemainder)
{
    const QStringList lines = FfmpegJob::drainStderrLines(m_stderrBuffer, chunk, flushRemainder);
    for (const QString &msg : lines) {
        if (!msg.startsWith(QLatin1String("frame=")) && !msg.trimmed().isEmpty()) {
            appendToLog(msg + QLatin1Char('\n'));
        }
        const bool hadDuration = m_duration > 0.0;
        double time = -1.0;
        if (FfmpegJob::parseProgressLine(msg, m_duration, time)) {
            const int percent = qBound(0, qRound(time * 95.0 / m_duration), 95);
            if (percent != m_previousPercent) {
                emit progressUpdated(m_item, percent);
                m_previousPercent = percent;
            }
        } else if (!hadDuration && m_duration > 0.0) {
            emit progressUpdated(m_item, 0);
        }
    }
}

void Convert360Job::onReadyRead()
{
    processStderr(readAll(), false);
}
