/*
 * Copyright (c) 2025-2026 Meltytech, LLC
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

#include "htmlgenerator.h"
#include "Logger.h"
#include "settings.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QUrl>

HtmlGenerator::HtmlGenerator(QObject *parent)
    : QObject(parent)
    , m_webSocket(new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this))
    , m_networkManager(new QNetworkAccessManager(this))
    , m_messageId(1)
    , m_chromeProcess(new QProcess(this))
{
    connect(m_webSocket, &QWebSocket::connected, this, &HtmlGenerator::onWebSocketConnected);
    connect(m_webSocket, &QWebSocket::textMessageReceived, this, &HtmlGenerator::onMessageReceived);
    connect(m_webSocket, &QWebSocket::disconnected, this, &HtmlGenerator::onWebSocketDisconnected);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(m_webSocket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        fail(QStringLiteral("Chrome DevTools WebSocket error: %1").arg(m_webSocket->errorString()));
    });
#else
    connect(m_webSocket,
            QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::error),
            this,
            [this](QAbstractSocket::SocketError) {
                fail(QStringLiteral("Chrome DevTools WebSocket error: %1")
                         .arg(m_webSocket->errorString()));
            });
#endif
}

HtmlGenerator::~HtmlGenerator()
{
    if (m_chromeProcess && m_chromeProcess->state() == QProcess::Running) {
        m_chromeProcess->terminate();
        m_chromeProcess->waitForFinished(2000);
        m_chromeProcess->kill();
    }
}

void HtmlGenerator::cancel()
{
    if (m_canceled)
        return;
    m_canceled = true;
    if (m_animationTimer)
        m_animationTimer->stop();
    if (m_webSocket)
        m_webSocket->close();
    if (m_chromeProcess && m_chromeProcess->state() != QProcess::NotRunning) {
        m_chromeProcess->terminate();
        if (!m_chromeProcess->waitForFinished(1000))
            m_chromeProcess->kill();
    }
}

void HtmlGenerator::fail(const QString &error)
{
    if (isDone())
        return;
    m_failed = true;
    LOG_ERROR() << error;
    if (m_animationTimer)
        m_animationTimer->stop();
    if (m_webSocket)
        m_webSocket->close();
    if (m_chromeProcess && m_chromeProcess->state() != QProcess::NotRunning)
        m_chromeProcess->terminate();
    emit failed(error);
}

void HtmlGenerator::setAnimationParameters(double fps, int duration)
{
    m_fps = fps;
    m_duration = duration;
    m_animationMode = (fps > 0 && duration > 0);
}

void HtmlGenerator::launchBrowser(const QString &executablePath,
                                  const QString &url,
                                  const QSize &viewport,
                                  const QString &outputPath)
{
    m_url = url;
    m_viewport = viewport;
    m_outputPath = outputPath;

    // Start browser with appropriate arguments
    QStringList arguments;
    arguments << "--remote-debugging-port=9222"
              << "--headless=new"
              << "--disable-gpu"
              << "--no-sandbox"
              << "--no-zygote"
              // << "--single-process"
              << "--no-first-run"
              << "--no-default-browser-check"
              << "--allow-file-access-from-files"
              << "--user-data-dir=" + m_tempDir.path();

    connect(m_chromeProcess, &QProcess::finished, this, &HtmlGenerator::onChromeProcessFinished);
    connect(m_chromeProcess, &QProcess::errorOccurred, this, &HtmlGenerator::onChromeProcessError);

#if defined(Q_OS_UNIX) && !defined(Q_OS_MAC)
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("LD_LIBRARY_PATH");
    LOG_DEBUG() << env.toStringList();
    m_chromeProcess->setProcessEnvironment(env);
#endif

    LOG_DEBUG() << executablePath + " " + arguments.join(' ');
    m_chromeProcess->start(executablePath, arguments);

    if (!m_chromeProcess->waitForStarted(5000)) {
        Settings.setChromiumPath(QString());
        fail(QStringLiteral("Failed to start browser process."));
        return;
    }

    // Wait a bit for browser to start up
    QTimer::singleShot(2000, this, &HtmlGenerator::connectToBrowser);
}

void HtmlGenerator::connectToBrowser()
{
    if (isDone())
        return;
    // Get the list of pages from Chrome
    QNetworkRequest request(QUrl("http://localhost:9222/json/list"));
    QNetworkReply *reply = m_networkManager->get(request);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (isDone()) {
            reply->deleteLater();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            const QString err
                = QStringLiteral("Failed to get Chrome debug info: %1").arg(reply->errorString());
            Settings.setChromiumPath(QString());
            reply->deleteLater();
            fail(err);
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        QJsonArray pages = doc.array();

        QString webSocketUrl;
        // Look for an existing page or create a new one
        for (auto pageValue : std::as_const(pages)) {
            const auto page = pageValue.toObject();
            if (page["type"].toString() == "page") {
                webSocketUrl = page["webSocketDebuggerUrl"].toString();
                break;
            }
        }

        if (webSocketUrl.isEmpty()) {
            // Create a new page
            LOG_DEBUG() << "No existing page found, creating a new one";
            createNewPage();
        } else {
            LOG_DEBUG() << "Using existing page, connecting to WebSocket:" << webSocketUrl;
            m_webSocket->open(QUrl(webSocketUrl));
        }
        reply->deleteLater();
    });
}

void HtmlGenerator::createNewPage()
{
    if (isDone())
        return;
    QNetworkRequest request(QUrl("http://localhost:9222/json/new"));
    auto *reply = m_networkManager->get(request);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (isDone()) {
            reply->deleteLater();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            const QString err
                = QStringLiteral("Failed to create new page: %1").arg(reply->errorString());
            reply->deleteLater();
            fail(err);
            return;
        }

        const auto doc = QJsonDocument::fromJson(reply->readAll());
        const auto page = doc.object();
        const auto webSocketUrl = page["webSocketDebuggerUrl"].toString();

        if (webSocketUrl.isEmpty()) {
            reply->deleteLater();
            fail(QStringLiteral("No WebSocket URL found in new page response."));
            return;
        }

        LOG_DEBUG() << "Created new page, connecting to WebSocket:" << webSocketUrl;
        m_webSocket->open(QUrl(webSocketUrl));
        reply->deleteLater();
    });
}

void HtmlGenerator::onWebSocketConnected()
{
    if (isDone())
        return;
    LOG_DEBUG() << "Connected to Chrome DevTools";

    // Enable Runtime and Page events
    sendCommand("Runtime.enable");
    sendCommand("Page.enable");

    // Set default background color to transparent
    QJsonObject params;
    params["color"] = QJsonObject{{"r", 0}, {"g", 0}, {"b", 0}, {"a", 0}};
    sendCommand("Emulation.setDefaultBackgroundColorOverride", params);

    // Set viewport
    params = QJsonObject();
    params["width"] = m_viewport.width();
    params["height"] = m_viewport.height();
    params["deviceScaleFactor"] = 1;
    params["mobile"] = false;
    sendCommand("Emulation.setDeviceMetricsOverride", params);

    // Navigate to the URL
    QJsonObject navParams;
    navParams["url"] = m_url;
    sendCommand("Page.navigate", navParams);

    // Set a timeout for taking screenshot in case page load event doesn't fire
    QTimer::singleShot(10000, this, &HtmlGenerator::takeScreenshot);
}

void HtmlGenerator::onMessageReceived(const QString &message)
{
    if (isDone())
        return;
    // if (!message.contains("\"data\""))
    //     LOG_DEBUG() << "Received message:" << message;

    const auto doc = QJsonDocument::fromJson(message.toUtf8());
    const auto obj = doc.object();

    if (obj.contains("method")) {
        const auto method = obj["method"].toString();
        if (method == "Page.loadEventFired") {
            LOG_DEBUG() << "Page loaded, starting capture";
            if (m_animationMode) {
                startAnimationCapture();
            } else {
                takeScreenshot();
            }
        }
    } else if (obj.contains("id") && obj.contains("result")) {
        const auto id = obj["id"].toInt();
        if (m_pendingScreenshot && id == m_screenshotMessageId) {
            if (m_animationMode) {
                handleAnimationFrame(obj["result"].toObject());
            } else {
                handleScreenshotResult(obj["result"].toObject());
            }
        }
    } else if (obj.contains("error")) {
        fail(QStringLiteral("Chrome DevTools error: %1")
                 .arg(QString::fromUtf8(
                     QJsonDocument(obj["error"].toObject()).toJson(QJsonDocument::Compact))));
    }
}

void HtmlGenerator::onWebSocketDisconnected()
{
    LOG_DEBUG() << "Disconnected from Chrome DevTools";
    if (!isDone())
        fail(QStringLiteral("Disconnected from Chrome DevTools before capture completed."));
}

void HtmlGenerator::onChromeProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    Q_UNUSED(exitStatus)
    LOG_DEBUG() << "Chrome process finished" << exitCode;
    if (!isDone()) {
        fail(QStringLiteral("Chrome process exited prematurely with code %1.").arg(exitCode));
    }
}

void HtmlGenerator::onChromeProcessError(QProcess::ProcessError error)
{
    // Ignore crash errors after successful screenshot completion
    if (error == QProcess::Crashed && m_screenshotCompleted) {
        LOG_DEBUG() << "Chrome process crashed after successful screenshot completion (expected)";
        return;
    }

    fail(QStringLiteral("Chrome process error: %1").arg(m_chromeProcess->errorString()));
}

void HtmlGenerator::startAnimationCapture()
{
    if (isDone())
        return;
    // Create output directory
    const QDir outputDir(m_outputPath);
    if (!outputDir.exists()) {
        if (!outputDir.mkpath(".")) {
            fail(QStringLiteral("Failed to create output directory: %1").arg(m_outputPath));
            return;
        }
    }

    // Calculate animation parameters
    const auto frameInterval = 1000.0 / m_fps; // milliseconds per frame
    m_totalFrames = static_cast<int>(std::ceil(m_duration / frameInterval));
    m_currentFrame = 0;

    LOG_DEBUG() << QString("Capturing %1 frames at %2 fps over %3ms...")
                       .arg(m_totalFrames)
                       .arg(m_fps)
                       .arg(m_duration);

    // Start timing
    m_animationElapsed.start();

    // Take first frame
    captureAnimationFrame();
}

void HtmlGenerator::captureAnimationFrame()
{
    if (isDone())
        return;
    if (m_currentFrame >= m_totalFrames) {
        completeAnimationCapture();
        return;
    }

    // LOG_DEBUG() << "Taking screenshot...";
    m_pendingScreenshot = true;

    QJsonObject params;
    params["format"] = "png";
    params["omitBackground"] = true;
    params["captureBeyondViewport"] = false;
    m_screenshotMessageId = sendCommand("Page.captureScreenshot", params);
}

void HtmlGenerator::handleAnimationFrame(const QJsonObject &result)
{
    m_pendingScreenshot = false;

    const auto base64Data = result["data"].toString();
    const auto imageData = QByteArray::fromBase64(base64Data.toUtf8());

    // Save frame with zero-padded filename
    const auto frameNumber = QString("%1").arg(m_currentFrame, 4, 10, QLatin1Char('0'));
    const auto filename = QDir(m_outputPath).filePath(QString("frame_%1.png").arg(frameNumber));

    QFile file(filename);
    if (!file.open(QIODevice::WriteOnly) || file.write(imageData) != imageData.size()
        || !file.flush()) {
        fail(QStringLiteral("Failed to save frame: %1").arg(file.errorString()));
        return;
    }
    file.close();
    LOG_DEBUG() << "Captured frame" << (m_currentFrame + 1) << "/" << m_totalFrames;
    emit progressUpdate(float(m_currentFrame + 1) / m_totalFrames);

    m_currentFrame++;

    // Schedule next frame
    if (m_currentFrame < m_totalFrames) {
        // Calculate when the next frame should be captured
        const auto frameInterval = 1000.0 / m_fps;
        const auto targetTime = static_cast<qint64>(m_currentFrame * frameInterval);
        const auto currentTime = m_animationElapsed.elapsed();

        int delay = std::max(0LL, targetTime - currentTime);
        if (delay == 0)
            LOG_DEBUG() << "frame duration" << frameInterval << "delay" << targetTime - currentTime
                        << "ms";
        QTimer::singleShot(delay, this, &HtmlGenerator::captureAnimationFrame);
    } else {
        completeAnimationCapture();
    }
}

void HtmlGenerator::completeAnimationCapture()
{
    m_screenshotCompleted = true;

    LOG_DEBUG() << QString("Animation frames saved to %1/").arg(m_outputPath);

    // Close the browser and exit
    m_webSocket->close();
    if (m_chromeProcess && m_chromeProcess->state() == QProcess::Running) {
        m_chromeProcess->terminate();
    }

    // Emit signal indicating animation frames are ready
    emit imageReady(m_outputPath);
}

void HtmlGenerator::takeScreenshot()
{
    if (isDone())
        return;
    if (m_pendingScreenshot) {
        LOG_DEBUG() << "Screenshot already pending, skipping";
        return;
    }

    LOG_DEBUG() << "Taking screenshot...";
    m_pendingScreenshot = true;

    QJsonObject params;
    params["format"] = "png";
    params["omitBackground"] = true;

    m_screenshotMessageId = sendCommand("Page.captureScreenshot", params);
}

void HtmlGenerator::handleScreenshotResult(const QJsonObject &result)
{
    m_pendingScreenshot = false;

    const auto base64Data = result["data"].toString();
    const auto imageData = QByteArray::fromBase64(base64Data.toUtf8());

    QFile file(m_outputPath);
    if (!file.open(QIODevice::WriteOnly) || file.write(imageData) != imageData.size()
        || !file.flush()) {
        fail(QStringLiteral("Failed to save screenshot: %1").arg(file.errorString()));
        return;
    }
    file.close();
    m_screenshotCompleted = true;
    LOG_DEBUG() << "Screenshot saved to:" << m_outputPath;

    // Close the browser and exit
    sendCommand("Browser.close");
    QTimer::singleShot(100, m_chromeProcess, [=]() {
        m_webSocket->close();
        if (m_chromeProcess && m_chromeProcess->state() == QProcess::Running)
            m_chromeProcess->terminate();
    });
    emit imageReady(m_outputPath);
}

int HtmlGenerator::sendCommand(const QString &method, const QJsonObject &params)
{
    QJsonObject command;
    command["id"] = m_messageId;
    command["method"] = method;
    if (!params.isEmpty()) {
        command["params"] = params;
    }

    const QJsonDocument doc(command);
    const QString message = doc.toJson(QJsonDocument::Compact);

    // LOG_DEBUG() << "Sending command:" << message;
    m_webSocket->sendTextMessage(message);

    return m_messageId++;
}
