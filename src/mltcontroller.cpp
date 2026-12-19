/*
 * Copyright (c) 2011-2026 Meltytech, LLC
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

#include "mltcontroller.h"

#include "Logger.h"
#include "controllers/addonqmlgenerator.h"
#include "controllers/filtercontroller.h"
#include "mainwindow.h"
#include "proxymanager.h"
#include "qmltypes/qmlmetadata.h"
#include "settings.h"
#include "shotcut_mlt_properties.h"
#include "util.h"
#include "videowidget.h"
#include "vulkanpreview.h"
#if defined(Q_OS_WIN)
#include "widgets/d3dvideowidget.h"
#include "widgets/openglvideowidget.h"
#elif defined(Q_OS_MAC)
#include "widgets/metalvideowidget.h"
#else
#include "widgets/openglvideowidget.h"
#endif

#include <Mlt.h>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMetaType>
#include <QPalette>
#include <QProcess>
#include <QSaveFile>
#include <QTextStream>
#include <QThreadPool>
#include <QUuid>
#include <QWidget>
#include <QtGlobal>

#include <clocale>
#include <cmath>
#include <unistd.h>

namespace Mlt {

static constexpr int kThumbnailOutSeekFactor = 5;
static Controller *instance = nullptr;
const QString XmlMimeType("application/vnd.mlt+xml");
static constexpr char kMltXmlPropertyName[] = "string";

Controller::Controller()
    : m_profile(kDefaultMltProfile)
    , m_previewProfile(kDefaultMltProfile)
    , m_blockRefresh(false)
{
    LOG_DEBUG() << "begin";
    if (!qEnvironmentVariableIsSet("MLT_REPOSITORY_DENY")) {
        setSafeMode();
    }
    const QString cachePath
        = QDir(Settings.appDataLocation()).filePath(QStringLiteral("placebo_shader_cache.bin"));
    ::qputenv("MLT_PLACEBO_CACHE_PATH", QFile::encodeName(cachePath));
#if defined(Q_OS_MAC)
    // The Vulkan loader needs this to find MoltenVK.
    if (!::qEnvironmentVariableIsSet("VK_DRIVER_FILES")) {
        const QString jsonPath = QDir::cleanPath(
            QCoreApplication::applicationDirPath()
            + QStringLiteral("/../Resources/vulkan/icd.d/MoltenVK_icd.json"));
        if (QFile::exists(jsonPath))
            ::qputenv("VK_DRIVER_FILES", QFile::encodeName(jsonPath));
    }
#endif
    m_repo = Mlt::Factory::init();
    m_processingMode = Settings.processingMode();
    if (Settings.isVulkan()) {
        // init_gpu() publishes placebo.vulkan only when this is already vulkan.
        // The player is constructed before readPlayerSettings() would set it, and
        // a D3D11 GPU created first cannot be shared with the decoder.
        // MoltenVK has no video decode queue. Requesting vulkan here makes the
        // decoder fall back to software. macOS keeps VideoToolbox and uploads
        // that picture onto the Vulkan device.
#if defined(USE_VULKAN_DECODE) && !defined(Q_OS_MAC)
        if (Settings.playerPreviewHardwareDecoder()
            && !qEnvironmentVariableIsSet("MLT_AVFORMAT_HWACCEL"))
            ::qputenv("MLT_AVFORMAT_HWACCEL", "vulkan");
#endif
        // Allocate GPU and publish it
        Filter(m_profile, "placebo.render");
    }
    resetLocale();
    initFiltersClipboard();
    m_scrubSettleTimer.setSingleShot(true);
    m_scrubSettleTimer.setInterval(150);
    QObject::connect(&m_scrubSettleTimer, &QTimer::timeout, [this]() {
        if (m_consumer && m_consumer->is_valid() && m_consumer->get_int("scrub_keyframe")) {
            m_consumer->set("scrub_keyframe", 0);
            if (isPaused()) {
                m_consumer->purge();
                Controller::refreshConsumer(false);
            }
        }
    });
    updateAvformatCaching(0);
    LOG_DEBUG() << "end";
}

Controller &Controller::singleton(QObject *parent)
{
    if (!instance) {
        qRegisterMetaType<Mlt::Frame>("Mlt::Frame");
        qRegisterMetaType<SharedFrame>("SharedFrame");
        // LinearVulkan forces playerOldVideoOutput() off so it uses VideoWidget.
        if (Settings.playerOldVideoOutput()) {
#if defined(Q_OS_WIN)
            if (QSGRendererInterface::Direct3D11 == QQuickWindow::graphicsApi())
                instance = new D3DVideoWidget(parent);
            else
                instance = new OpenGLVideoWidget(parent);
#elif defined(Q_OS_MAC)
            instance = new MetalVideoWidget(parent);
#else
            instance = new OpenGLVideoWidget(parent);
#endif
        } else {
            instance = new VideoWidget(parent);
        }
    }
    return *instance;
}

Controller::~Controller()
{
    LOG_DEBUG() << "begin";
    close();
    closeConsumer();
    savePlaceboCache();
    LOG_DEBUG() << "end";
}

void Controller::destroy()
{
    delete instance;
}

void Controller::savePlaceboCache()
{
    Mlt::Properties events(mlt_factory_event_object());
    if (events.is_valid())
        events.fire_event("placebo-save-cache");
}

int Controller::setProducer(Mlt::Producer *producer, bool)
{
    int error = 0;

    if (producer != m_producer.data())
        close();
    if (producer && producer->is_valid()) {
        m_producer.reset(producer);
    } else {
        // Cleanup on error
        error = 1;
        delete producer;
    }
    return error;
}

int Controller::open(const QString &url, const QString &urlToSave, bool skipConvert)
{
    int error = checkFile(url);
    if (error) {
        return error;
    }

    Mlt::Producer *newProducer = nullptr;

    close();

    auto myUrl = url;
    if (url.endsWith(".mlt")) {
        // MLT xml producer does URL decoding; so if the URL contains % it must be encoded.
        myUrl = QUrl::toPercentEncoding(url).constData();
    }
    if (Settings.isMovit() && !profile().is_explicit())
        // Prevent loading normalizing filters, which might be Movit ones that
        // may not have a proper OpenGL context when requesting a sample frame.
        newProducer = new Mlt::Producer(profile(), "abnormal", myUrl.toUtf8().constData());
    else
        newProducer = new Mlt::Producer(profile(), myUrl.toUtf8().constData());
    if (newProducer && newProducer->is_valid()) {
        double fps = profile().fps();
        if (!profile().is_explicit()) {
            profile().from_producer(*newProducer);
            profile().set_width(Util::coerceMultiple(profile().width()));
            profile().set_height(Util::coerceMultiple(profile().height()));
        }
        updatePreviewProfile();
        setPreviewScale(Settings.playerPreviewScale());
        if (url.endsWith(".mlt") || url.endsWith(".xml")) {
            // Load the number of audio channels being used when this project was created.
            int channels = newProducer->get_int(kShotcutProjectAudioChannels);
            if (!channels)
                channels = 2;
            m_audioChannels = channels;
            // Load the processing mode
            QString mode = newProducer->get(kShotcutProjectProcessingMode);
            if (!mode.isEmpty()) {
                m_processingMode = Settings.processingModeId(mode);
            }
            // Load the tone mapping curve used when this project was created.
            if (newProducer->property_exists(kShotcutProjectTonemapping)) {
                setTonemapping(QString::fromLatin1(newProducer->get(kShotcutProjectTonemapping)));
            } else {
                setTonemapping(Settings.playerTonemapping());
            }
        }
        if (Util::isFpsDifferent(profile().fps(), fps)
            || (Settings.isMovit() && !profile().is_explicit())) {
            // Reload with correct FPS or with Movit normalizing filters attached.
            delete newProducer;
            newProducer = new Mlt::Producer(profile(), myUrl.toUtf8().constData());
        }
        // Must run before setProducer/reconfigure so DeckLink starts with the
        // project's transfer, not the startup video mode.
        if (newProducer->is_valid() && newProducer->property_exists(kShotcutColorTransfer)) {
            setColorTrc(QString::fromLatin1(newProducer->get(kShotcutColorTransfer)));
        }
        if (m_url.isEmpty() && isProjectProducer(newProducer)) {
            m_url = urlToSave;
        }
        Producer *producer = setupNewProducer(newProducer);
        producer->set(kShotcutSkipConvertProperty, skipConvert);
        delete newProducer;
        newProducer = producer;
    } else {
        delete newProducer;
        newProducer = nullptr;
        error = 1;
    }
    m_producer.reset(newProducer);
    return error;
}

bool Controller::openXML(const QString &filename)
{
    bool error = true;
    close();

    Mlt::Producer xmlProducer = Util::openMltVirtualClip(filename);
    if (xmlProducer.is_valid()) {
        setProducer(new Producer(xmlProducer));
        error = false;
    }
    return error;
}

void Controller::close()
{
    // pauseOnClose() is false while the displayed frame belongs to the
    // producer about to be dropped. Stopping joins get_image. pause() would
    // start the consumer again on that producer.
    const bool holdConsumer = !pauseOnClose();
    if (holdConsumer && m_consumer && !m_consumer->is_stopped())
        m_consumer->stop();
    if (m_profile.is_explicit()) {
        if (holdConsumer && m_consumer && m_consumer->is_stopped()) {
            if (m_producer && !isPaused())
                setPlaybackSpeed(0.0);
        } else {
            pause();
        }
    } else if (m_consumer && !m_consumer->is_stopped()) {
        m_consumer->stop();
    }
    if (isSeekableClip()) {
        setSavedProducer(m_producer.data());
    }
    m_producer.reset();
}

void Controller::closeConsumer()
{
    m_scrubSettleTimer.stop();
    m_scrubbing = false;
    if (m_consumer) {
        m_consumer->set("scrub_keyframe", 0);
        m_consumer->stop();
    }
    m_consumer.reset();
    m_jackFilter.reset();
}

void Controller::play(double speed)
{
    m_scrubSettleTimer.stop();
    m_scrubbing = false;
    if (m_consumer)
        m_consumer->set("scrub_keyframe", 0);
    if (m_jackFilter) {
        if (speed == 1.0)
            m_jackFilter->fire_event("jack-start");
        else
            stopJack();
    }
    setPlaybackSpeed(speed);
    if (m_consumer) {
        m_consumer->start();
        refreshConsumer(Settings.playerScrubAudio());
    }
    setVolume(m_volume);
}

bool Controller::isPaused() const
{
    return m_producer && qAbs(playbackSpeed()) < 0.1;
}

int Controller::setPlaybackSpeed(double speed)
{
#ifdef CONSUMER_PLAYBACK_CONTROL
    return m_consumer ? m_consumer->set("playback_speed", speed) : 1;
#else
    return m_producer ? m_producer->set_speed(speed) : 1;
#endif
}

void Controller::setPlaybackPosition(int position)
{
#ifdef CONSUMER_PLAYBACK_CONTROL
    if (m_consumer)
        m_consumer->set("playback_seek_position", position);
#else
    if (m_producer)
        m_producer->seek(position);
#endif
}

double Controller::playbackSpeed() const
{
#ifdef CONSUMER_PLAYBACK_CONTROL
    return m_consumer ? m_consumer->get_double("playback_speed") : 0.0;
#else
    return m_producer ? m_producer->get_speed() : 0.0;
#endif
}

int Controller::playbackPosition() const
{
#ifdef CONSUMER_PLAYBACK_CONTROL
    return m_consumer ? m_consumer->get_int("playback_current_position") : 0;
#else
    return m_producer && m_producer->is_valid() ? m_producer->position() : 0;
#endif
}

int Controller::pausePlaybackPosition() const
{
#ifdef CONSUMER_PLAYBACK_CONTROL
    return playbackPosition();
#else
    return m_consumer->position() + 1;
#endif
}

static void fire_jack_seek_event(mlt_properties jack, int position)
{
    mlt_events_fire(jack, "jack-seek", mlt_event_data_from_int(position));
}

void Controller::pause(int position)
{
    if (m_producer && !isPaused()) {
#ifndef CONSUMER_PLAYBACK_CONTROL
        setPlaybackSpeed(0.0);
#endif
        if (m_consumer && m_consumer->is_valid()) {
            position = position > -1 ? position : pausePlaybackPosition();
#ifdef CONSUMER_PLAYBACK_CONTROL
            setPlaybackSpeed(0.0);
#endif
            setPlaybackPosition(position);
#ifndef CONSUMER_PLAYBACK_CONTROL
            m_consumer->purge();
#endif
            m_consumer->start();
            // The following fixes a bug with frame-dropping. It is possible a video frame rendering
            // was just dropped. Then, Shotcut does not know the latest position. Next, a filter modifies
            // a value, which refreshes the consumer, and the position advances. If that value change
            // creates a keyframe, then a subsequent value change creates an additional keyframe one
            // (or more?) frames after the previous one.
            // https://forum.shotcut.org/t/2-keyframes-created-instead-of-one/11252
            if (m_consumer->get_int("real_time") > 0)
                refreshConsumer();
        }
    }
    if (m_jackFilter) {
        stopJack();
        int position = (m_producer && m_producer->is_valid()) ? playbackPosition() : 0;
        ++m_skipJackEvents;
        fire_jack_seek_event(m_jackFilter->get_properties(), position);
    }
    setVolume(m_volume);
}

void Controller::stop()
{
    m_scrubSettleTimer.stop();
    m_scrubbing = false;
    if (m_consumer)
        m_consumer->set("scrub_keyframe", 0);
    if (m_consumer && !m_consumer->is_stopped())
        m_consumer->stop();
    setPlaybackPosition(0);
    stopJack();
}

void Controller::on_jack_started(mlt_properties, void *object, mlt_event_data data)
{
    if (object)
        (static_cast<Controller *>(object))->onJackStarted(Mlt::EventData(data).to_int());
}

void Controller::onJackStarted(int position)
{
    if (m_producer) {
        setPlaybackSpeed(1.0);
        setPlaybackPosition(position);
        Controller::refreshConsumer();
    }
}

void Controller::on_jack_stopped(mlt_properties, void *object, mlt_event_data data)
{
    if (object)
        (static_cast<Controller *>(object))->onJackStopped(EventData(data).to_int());
}

void Controller::onJackStopped(int position)
{
    if (m_skipJackEvents) {
        --m_skipJackEvents;
    } else {
        if (m_producer) {
            if (!isPaused()) {
                Event *event = m_consumer->setup_wait_for("consumer-sdl-paused");
                int result = setPlaybackSpeed(0.0);
                if (result == 0 && m_consumer->is_valid() && !m_consumer->is_stopped())
                    m_consumer->wait_for(event);
                delete event;
            }
            setPlaybackPosition(position);
        }
        if (m_consumer && m_consumer->get_int("real_time") >= -1)
            m_consumer->purge();
        refreshConsumer();
    }
}

void Controller::stopJack()
{
    if (m_jackFilter) {
        m_skipJackEvents = 2;
        m_jackFilter->fire_event("jack-stop");
    }
}

void Controller::initFiltersClipboard()
{
    m_filtersClipboard.reset(new Mlt::Producer(profile(), "color", "black"));
    if (m_filtersClipboard->is_valid()) {
        m_filtersClipboard->set(kShotcutFiltersClipboard, 1);
    }
}

bool Controller::enableJack(bool enable)
{
    if (!m_consumer)
        return true;
    if (enable && !m_jackFilter) {
        m_jackFilter.reset(new Mlt::Filter(profile(), "jack", "Shotcut player"));
        if (m_jackFilter->is_valid()) {
            m_jackFilter->set("channels", Settings.playerAudioChannels());
            switch (Settings.playerAudioChannels()) {
            case 8:
                m_jackFilter->set("in_8", "-");
                m_jackFilter->set("out_8", "system:playback_8");
                Q_FALLTHROUGH();
            case 7:
                m_jackFilter->set("in_7", "-");
                m_jackFilter->set("out_7", "system:playback_7");
                Q_FALLTHROUGH();
            case 6:
                m_jackFilter->set("in_6", "-");
                m_jackFilter->set("out_6", "system:playback_6");
                Q_FALLTHROUGH();
            case 5:
                m_jackFilter->set("in_5", "-");
                m_jackFilter->set("out_5", "system:playback_5");
                Q_FALLTHROUGH();
            case 4:
                m_jackFilter->set("in_4", "-");
                m_jackFilter->set("out_4", "system:playback_4");
                Q_FALLTHROUGH();
            case 3:
                m_jackFilter->set("in_3", "-");
                m_jackFilter->set("out_3", "system:playback_3");
                Q_FALLTHROUGH();
            case 2:
                m_jackFilter->set("in_2", "-");
                m_jackFilter->set("out_2", "system:playback_2");
                Q_FALLTHROUGH();
            case 1:
                m_jackFilter->set("in_1", "-");
                m_jackFilter->set("out_1", "system:playback_1");
                Q_FALLTHROUGH();
            default:
                break;
            }
            m_consumer->attach(*m_jackFilter);
            m_consumer->set("audio_off", 1);
            if (isSeekable()) {
                m_jackFilter->listen("jack-started",
                                     this,
                                     reinterpret_cast<mlt_listener>(on_jack_started));
                m_jackFilter->listen("jack-stopped",
                                     this,
                                     reinterpret_cast<mlt_listener>(on_jack_stopped));
            }
        } else {
            m_jackFilter.reset();
            return false;
        }
    } else if (!enable && m_jackFilter) {
        m_consumer->detach(*m_jackFilter);
        m_jackFilter.reset();
        m_consumer->set("audio_off", 0);
        m_consumer->stop();
        m_consumer->start();
    }
    return true;
}

void Controller::setVolume(double volume, bool muteOnPause)
{
    m_volume = volume;

    // Keep the consumer muted when paused
    if (muteOnPause && isPaused()) {
        volume = 0.0;
    }

    if (m_consumer) {
        if (m_consumer->get("mlt_service") == QStringLiteral("multi")) {
            m_consumer->set("0.volume", volume);
        } else {
            m_consumer->set("volume", volume);
        }
    }
}

double Controller::volume() const
{
    return m_volume;
}

void Controller::onWindowResize()
{
    bool scrub = isPaused() ? false : Settings.playerScrubAudio();
    refreshConsumer(scrub);
}

void Controller::seek(int position)
{
    setVolume(m_volume, false);
    if (m_producer) {
        // Always pause before seeking (if not already paused).
        if (Settings.playerPauseAfterSeek())
            setPlaybackSpeed(0.0);
        setPlaybackPosition(position);
        if (m_consumer && m_consumer->is_valid()) {
            if (m_scrubbing) {
                m_consumer->set("scrub_keyframe", 1);
                m_scrubSettleTimer.start();
            }
            if (m_consumer->is_stopped()) {
                m_consumer->start();
            } else {
                m_consumer->purge();
                Controller::refreshConsumer(Settings.playerScrubAudio());
            }
        }
    }
    if (m_jackFilter) {
        if (Settings.playerPauseAfterSeek())
            stopJack();
        ++m_skipJackEvents;
        fire_jack_seek_event(m_jackFilter->get_properties(), position);
    }
}

void Controller::setScrubbing(bool scrubbing)
{
    if (scrubbing) {
        m_scrubbing = true;
        if (m_consumer && m_consumer->is_valid())
            m_consumer->set("scrub_keyframe", 1);
        m_scrubSettleTimer.start();
    } else {
        m_scrubSettleTimer.stop();
        m_scrubbing = false;
        if (m_consumer && m_consumer->is_valid()) {
            const bool wasKeyframe = m_consumer->get_int("scrub_keyframe") != 0;
            m_consumer->set("scrub_keyframe", 0);
            if (wasKeyframe && isPaused()) {
                m_consumer->purge();
                Controller::refreshConsumer(false);
            }
        }
    }
}

void Controller::refreshConsumer(bool scrubAudio)
{
    if (!m_blockRefresh && m_consumer) {
        // need to refresh consumer when paused
        m_consumer->set("scrub_audio", scrubAudio);
        m_consumer->set("refresh", 1);
    }
}

bool Controller::saveXML(const QString &filename,
                         Service *service,
                         bool withRelativePaths,
                         QTemporaryFile *tempFile,
                         bool proxy,
                         QString projectNote)
{
    QMutexLocker locker(&m_saveXmlMutex);
    QFileInfo fi(filename);
    Consumer c(profile(), "xml", proxy ? filename.toUtf8().constData() : kMltXmlPropertyName);
    Service s(service ? service->get_service() : m_producer->get_service());
    if (s.is_valid()) {
        // The Shotcut rule for paths in MLT XML is forward slashes as created by QFileDialog and QmlFile.
        QString root = withRelativePaths ? QDir::fromNativeSeparators(fi.absolutePath()) : "";
        s.set(kShotcutProjectAudioChannels, m_audioChannels);
        s.set(kShotcutProjectFolder, m_projectFolder.isEmpty() ? 0 : 1);
        s.set(kShotcutProjectProcessingMode,
              Settings.processingModeStr(Settings.processingMode()).toUtf8().constData());
        if (Settings.processingMode() == ShotcutSettings::LinearVulkan) {
            s.set(kShotcutProjectTonemapping, m_tonemapping.toLatin1().constData());
        }
        if (!projectNote.isEmpty()) {
            s.set(kShotcutProjectNote, projectNote.toUtf8().constData());
        } else {
            s.clear(kShotcutProjectNote);
        }
        int ignore = s.get_int("ignore_points");
        if (ignore)
            s.set("ignore_points", 0);
        c.set("time_format", "clock");
        c.set("store", "shotcut");
        c.set("root", root.toUtf8().constData());
        c.set("no_root", 1);
        c.set("title",
              QStringLiteral("Shotcut version ").append(SHOTCUT_VERSION).toUtf8().constData());

        // Consumer of s, not of s.consumer() — that extra hop rewires tracks.
        auto saveConsumer = mlt_service_consumer(s.get_service());
        c.connect(s);
        c.start();
        if (ignore)
            s.set("ignore_points", ignore);
        auto xml = QString::fromUtf8(c.get(kMltXmlPropertyName));
        // Restore the consumer that was previously on this service
        mlt_service_set_consumer(s.get_service(), saveConsumer);

        if (!proxy && ProxyManager::filterXML(xml, root)) { // also verifies
            if (tempFile) {
                QTextStream stream(tempFile);
                stream.setEncoding(QStringConverter::Utf8);
                stream << xml;
                if (tempFile->error() != QFileDevice::NoError) {
                    LOG_ERROR() << "error while writing MLT XML file" << tempFile->fileName() << ":"
                                << tempFile->errorString();
                    return false;
                }
            } else {
                QSaveFile file(filename);
                file.setDirectWriteFallback(true);
                if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    LOG_ERROR() << "failed to open MLT XML file for writing" << filename;
                    return false;
                }
                QTextStream stream(&file);
                stream.setEncoding(QStringConverter::Utf8);
                stream << xml;
                if (file.error() != QFileDevice::NoError) {
                    LOG_ERROR() << "error while writing MLT XML file" << filename << ":"
                                << file.errorString();
                    return false;
                }
                return file.commit();
            }
        }
    }
    return false;
}

QString Controller::XML(Service *service, bool withProfile, bool withMetadata)
{
    Consumer c(profile(), "xml", kMltXmlPropertyName);
    Service s(service                                  ? service->get_service()
              : (m_producer && m_producer->is_valid()) ? m_producer->get_service()
                                                       : nullptr);
    if (!s.is_valid())
        return QString();

    // Consumer of s, not of s.consumer() — that extra hop rewires tracks.
    auto saveConsumer = mlt_service_consumer(s.get_service());
    int ignore = s.get_int("ignore_points");
    if (ignore)
        s.set("ignore_points", 0);
    c.set("time_format", "clock");
    if (!withMetadata)
        c.set("no_meta", 1);
    c.set("no_profile", !withProfile);
    c.set("store", "shotcut");
    c.set("root", "");
    c.connect(s);
    c.start();
    if (ignore)
        s.set("ignore_points", ignore);
    // Restore the consumer that was previously on this service
    mlt_service_set_consumer(s.get_service(), saveConsumer);
    return QString::fromUtf8(c.get(kMltXmlPropertyName));
}

int Controller::consumerChanged()
{
    int error = 0;
    if (m_consumer) {
#ifdef CONSUMER_PLAYBACK_CONTROL
        const int position = playbackPosition();
        const double speed = playbackSpeed();
#endif
        bool jackEnabled = !m_jackFilter.isNull();
        m_consumer->stop();
        m_consumer.reset();
        m_jackFilter.reset();
        error = reconfigure(false);
        if (m_consumer) {
#ifdef CONSUMER_PLAYBACK_CONTROL
            setPlaybackPosition(position);
            setPlaybackSpeed(speed);
#endif
            enableJack(jackEnabled);
            setVolume(m_volume);
            m_consumer->start();
        }
    }
    return error;
}

void Controller::setProfile(const QString &profile_name)
{
    LOG_DEBUG() << "setting to profile" << (profile_name.isEmpty() ? "Automatic" : profile_name);
    if (!profile_name.isEmpty()) {
        Mlt::Profile tmp(profile_name.toUtf8().constData());
        m_profile.set_colorspace(tmp.colorspace());
        auto gcd = Util::greatestCommonDivisor(tmp.frame_rate_num(), tmp.frame_rate_den());
        m_profile.set_frame_rate(tmp.frame_rate_num() / gcd, tmp.frame_rate_den() / gcd);
        m_profile.set_height(Util::coerceMultiple(tmp.height()));
        m_profile.set_progressive(tmp.progressive());
        m_profile.set_sample_aspect(tmp.sample_aspect_num(), tmp.sample_aspect_den());
        m_profile.set_display_aspect(tmp.display_aspect_num(), tmp.display_aspect_den());
        m_profile.set_width(Util::coerceMultiple(tmp.width()));
        m_profile.set_explicit(true);
        // Load color_trc from the profile file (custom profiles store it as an extra property).
        // For built-in profile names (not file paths), load() will find no such file and
        // color_trc will remain empty, which is correct for SDR built-in profiles.
        Mlt::Properties profileProps;
        profileProps.load(profile_name.toUtf8().constData());
        setColorTrc(profileProps.get(kShotcutColorTransfer));
    } else {
        m_colorTrc.clear();
        m_profile.set_explicit(false);
        if (isClosedClip()) {
            // Use a default profile with the dummy hidden color producer.
            Mlt::Profile tmp(kDefaultMltProfile);
            m_profile.set_colorspace(tmp.colorspace());
            m_profile.set_frame_rate(tmp.frame_rate_num(), tmp.frame_rate_den());
            m_profile.set_height(Util::coerceMultiple(tmp.height()));
            m_profile.set_progressive(tmp.progressive());
            m_profile.set_sample_aspect(tmp.sample_aspect_num(), tmp.sample_aspect_den());
            m_profile.set_display_aspect(tmp.display_aspect_num(), tmp.display_aspect_den());
            m_profile.set_width(Util::coerceMultiple(tmp.width()));
        } else {
            m_profile.from_producer(*m_producer);
            m_profile.set_width(Util::coerceMultiple(m_profile.width()));
        }
    }
    updatePreviewProfile();
}

void Controller::setAudioChannels(int audioChannels)
{
    LOG_DEBUG() << audioChannels;
    if (audioChannels != m_audioChannels) {
        m_audioChannels = audioChannels;
        consumerChanged();
    }
}

void Controller::setProcessingMode(ShotcutSettings::ProcessingMode mode)
{
    if (m_processingMode != mode) {
        m_processingMode = mode;
        consumerChanged();
    }
}

void Controller::setTonemapping(const QString &tonemapping)
{
    QString value = tonemapping.isEmpty() ? QStringLiteral("auto") : tonemapping;
    if (value == QLatin1String("bt2390"))
        value = QStringLiteral("bt.2390");
    else if (value == QLatin1String("bt2446a"))
        value = QStringLiteral("bt.2446a");
    LOG_DEBUG() << value;
    m_tonemapping = value;
}

QString Controller::colorTrc() const
{
    if (!m_colorTrc.isEmpty())
        return m_colorTrc;
    // Automatic mode: read the numeric transfer characteristics from the producer's selected
    // video stream metadata and map to the string values VideoWidget supports.
    // Numeric values are FFmpeg's AVColorTransferCharacteristic enum (same as H.273):
    //   16 = SMPTE ST2084 (PQ), 18 = ARIB B67 (HLG).
    if (m_producer && m_producer->is_valid()) {
        if (m_producer->property_exists(kShotcutColorTransfer)) {
            return QString::fromLatin1(m_producer->get(kShotcutColorTransfer));
        } else {
            const int n = m_producer->get_int("meta.media.nb_streams");
            const int videoStreamIndex = m_producer->get_int(kVideoIndexProperty);
            int videoCount = 0;
            for (int i = 0; i < n; ++i) {
                QString typeKey = QStringLiteral("meta.media.%1.stream.type").arg(i);
                if (!::qstrcmp(m_producer->get(typeKey.toLatin1().constData()), "video")) {
                    if (videoCount == videoStreamIndex) {
                        QString trcKey = QStringLiteral("meta.media.%1.codec.color_trc").arg(i);
                        const int trc = m_producer->get_int(trcKey.toLatin1().constData());
                        if (trc == 16)
                            return QStringLiteral("smpte2084"); // PQ
                        if (trc == 18)
                            return QStringLiteral("arib-std-b67"); // HLG
                        return QString();                          // SDR or unsupported TRC
                    }
                    ++videoCount;
                }
            }
        }
    }
    return QString();
}

void Controller::setColorTrc(const QString &trc)
{
    m_colorTrc = trc.isEmpty() ? QStringLiteral("sdr") : trc;
    if (m_producer && m_producer->is_valid())
        m_producer->set(kShotcutColorTransfer, m_colorTrc.toLatin1().constData());
}

bool Controller::isHDR() const
{
    const auto trc = colorTrc();
    return !trc.isEmpty() && trc != QStringLiteral("sdr");
}

QString Controller::resource() const
{
    QString resource;
    if (!m_producer)
        return resource;
    resource = QString::fromUtf8(m_producer->get("resource"));
    return resource;
}

bool Controller::isSeekable(Producer *p) const
{
    bool seekable = false;
    Mlt::Producer *producer = p ? p : m_producer.data();
    if (producer && producer->is_valid()) {
        if (producer->get("force_seekable")) {
            seekable = producer->get_int("force_seekable");
        } else {
            seekable = producer->get_int("seekable");
            if (!seekable && producer->get("mlt_type")) {
                // MLT xml producer or tractor
                seekable = !strcmp(producer->get("mlt_type"), "mlt_producer");
            }
            if (!seekable) {
                // These generators can take an out point to define their length.
                // TODO: Currently, these max out at 15000 frames, which is arbitrary.
                QString service(producer->get("mlt_service"));
                seekable = (service == "color") || service.startsWith("frei0r.")
                           || (service == "tone") || (service == "count") || (service == "noise")
                           || (service == "consumer");
            }
        }
    }
    return seekable;
}

int Controller::maxFrameCount() const
{
    return qRound(m_profile.fps() * 7 * 24 * 3600);
}

bool Controller::isLiveProducer(Producer *p) const
{
    Mlt::Producer *producer = p ? p : m_producer.data();
    if (producer && producer->is_valid()) {
        return producer->get_length() > maxFrameCount();
    }
    return false;
}

bool Controller::isClip() const
{
    return producer() && producer()->is_valid() && !isPlaylist() && !isMultitrack();
}

bool Controller::isClosedClip(Producer *producer) const
{
    if (!producer)
        producer = m_producer.data();
    return (!producer || !producer->is_valid()
            || (!qstrcmp(producer->get("mlt_service"), "color")
                && !qstrcmp(producer->get("resource"), "_hide")));
}

bool Controller::isSeekableClip()
{
    return isClip() && isSeekable();
}

bool Controller::isPlaylist() const
{
    return m_producer && m_producer->is_valid() && !m_producer->get_int(kShotcutVirtualClip)
           && (m_producer->get_int("_original_type") == mlt_service_playlist_type
               || resource() == "<playlist>");
}

bool Controller::isMultitrack() const
{
    return m_producer && m_producer->is_valid() && !m_producer->get_int(kShotcutVirtualClip)
           && (m_producer->get_int("_original_type") == mlt_service_tractor_type
               || resource() == "<tractor>")
           && (m_producer->get(kShotcutXmlProperty));
}

bool Controller::isImageProducer(Service *service) const
{
    if (service && service->is_valid()) {
        QString serviceName = service->get("mlt_service");
        return (serviceName == "pixbuf" || serviceName == "qimage");
    }
    return false;
}

bool Controller::isFileProducer(Service *service) const
{
    if (service && service->is_valid()) {
        QString serviceName = service->get("mlt_service");
        return (serviceName == "pixbuf" || serviceName == "qimage" || serviceName == "glaxnimate"
                || serviceName.startsWith("avformat") || serviceName.startsWith("timewarp"));
    }
    return false;
}

bool Controller::isProjectProducer(Service *service)
{
    return service && service->is_valid() && QString(service->get("xml")) == "was here"
           && (service->get_int("_original_type") != mlt_service_tractor_type
               || service->get(kShotcutXmlProperty));
}

static double stepPlaybackSpeed(double speed, int direction, bool forceChangeDirection)
{
    if (speed == 0.0 || (forceChangeDirection && speed * direction < 0.0))
        return direction;

#if !defined(CONSUMER_PLAYBACK_CONTROL) && LIBMLT_VERSION_INT < ((7 << 16) + (43 << 8))
    if (speed * direction > 0.0)
        return speed * 2.0;
    return direction < 0 ? std::floor(speed * 0.5) : std::ceil(speed * 0.5);
#else
    const double magnitude = std::abs(speed);
    if (speed * direction > 0.0) {
        if (magnitude < 0.25)
            return direction * 0.25;
        if (magnitude < 0.5)
            return direction * 0.5;
        if (magnitude < 1.0)
            return direction;
        int exponent;
        std::frexp(magnitude, &exponent);
        return direction * std::ldexp(1.0, exponent);
    }

    if (magnitude <= 0.25)
        return 0.0;
    if (magnitude <= 0.5)
        return -direction * 0.25;
    if (magnitude <= 1.0)
        return -direction * 0.5;
    int exponent;
    const double fraction = std::frexp(magnitude, &exponent);
    return -direction * std::ldexp(1.0, exponent - (fraction == 0.5 ? 2 : 1));
#endif
}

void Controller::rewind(bool forceChangeDirection)
{
    if (!m_producer || !m_producer->is_valid())
        return;
#ifdef CONSUMER_PLAYBACK_CONTROL
    if (!m_consumer)
        return;
#endif
        // Starting the consumer when producer at its end fails. So, first seek to
        // frame before last.
#ifdef CONSUMER_PLAYBACK_CONTROL
    if (playbackPosition() >= m_producer->get_length() - 1)
        seek(qMax(0, m_producer->get_length() - 2));
#else
    if (m_producer->position() >= m_producer->get_length() - 1)
        m_producer->seek(m_producer->get_length() - 2);
#endif
    double speed = playbackSpeed();
    if (speed == 0.0) {
        play(-1.0);
    } else {
        stopJack();
        setPlaybackSpeed(stepPlaybackSpeed(speed, -1, forceChangeDirection));
        if (m_consumer && m_consumer->is_valid())
            m_consumer->purge();
    }
}

void Controller::fastForward(bool forceChangeDirection)
{
    if (!m_producer || !m_producer->is_valid())
        return;
#ifdef CONSUMER_PLAYBACK_CONTROL
    if (!m_consumer)
        return;
#endif
    double speed = playbackSpeed();
    if (speed == 0.0) {
        play(1.0);
    } else {
        stopJack();
        setPlaybackSpeed(stepPlaybackSpeed(speed, 1, forceChangeDirection));
        if (m_consumer && m_consumer->is_valid())
            m_consumer->purge();
    }
}

void Controller::previous(int currentPosition)
{
    if (isMultitrack())
        return;
    if (currentPosition > m_producer->get_out())
        seek(MLT.producer()->get_out());
    else if (currentPosition <= m_producer->get_in())
        seek(0);
    else
        seek(m_producer->get_in());
}

void Controller::next(int currentPosition)
{
    if (isMultitrack())
        return;
    if (currentPosition < m_producer->get_in())
        seek(m_producer->get_in());
    else if (currentPosition >= m_producer->get_out())
        seek(m_producer->get_length() - 1);
    else
        seek(m_producer->get_out());
}

void Controller::setIn(int in)
{
    if (m_producer && m_producer->is_valid()) {
        int delta = in - m_producer->get_in();
        if (!delta) {
            return;
        }
        adjustClipFilters(*m_producer, m_producer->get_in(), m_producer->get_out(), delta, 0, delta);
        m_producer->set("in", in);
        Controller::refreshConsumer();
    }
}

void Controller::setOut(int out)
{
    if (m_producer && m_producer->is_valid()) {
        int delta = out - m_producer->get_out();
        if (!delta) {
            return;
        }
        adjustClipFilters(*m_producer, m_producer->get_in(), m_producer->get_out(), 0, -delta, 0);
        m_producer->set("out", out);
        Controller::refreshConsumer();
    }
}

class FixLengthPropertiesParser : public Mlt::Parser
{
public:
    FixLengthPropertiesParser()
        : Mlt::Parser()
    {}

    int on_start_filter(Mlt::Filter *) { return 0; }
    int on_start_producer(Mlt::Producer *) { return 0; }
    int on_end_producer(Mlt::Producer *s)
    {
        if (!::strchr(s->get("length"), ':'))
            s->set("length", s->frames_to_time(s->get_int("length"), mlt_time_clock));
        return 0;
    }
    int on_start_playlist(Mlt::Playlist *) { return 0; }
    int on_end_playlist(Mlt::Playlist *) { return 0; }
    int on_start_tractor(Mlt::Tractor *) { return 0; }
    int on_end_tractor(Mlt::Tractor *) { return 0; }
    int on_start_multitrack(Mlt::Multitrack *) { return 0; }
    int on_end_multitrack(Mlt::Multitrack *) { return 0; }
    int on_start_track() { return 0; }
    int on_end_track() { return 0; }
    int on_end_filter(Mlt::Filter *) { return 0; }
    int on_start_transition(Mlt::Transition *) { return 0; }
    int on_end_transition(Mlt::Transition *) { return 0; }
    int on_start_chain(Mlt::Chain *) { return 0; }
    int on_end_chain(Mlt::Chain *s)
    {
        if (!::strchr(s->get("length"), ':'))
            s->set("length", s->frames_to_time(s->get_int("length"), mlt_time_clock));
        return 0;
    }
    int on_start_link(Mlt::Link *) { return 0; }
    int on_end_link(Mlt::Link *) { return 0; }
};

void Controller::fixLengthProperties(Service &service)
{
    FixLengthPropertiesParser parser;
    parser.start(service);
}

void Controller::reload(const QString &xml)
{
    if (!m_consumer || !m_consumer->is_valid() || !m_producer || !m_producer->is_valid())
        return;
#ifdef CONSUMER_PLAYBACK_CONTROL
    int position = playbackPosition();
#else
    const char *position = m_consumer->frames_to_time(m_consumer->position());
#endif
    double speed = playbackSpeed();
    QString loadXml = xml;
    if (loadXml.isEmpty())
        loadXml = XML();
    stop();
    if (!setProducer(new Mlt::Producer(profile(), "xml-string", loadXml.toUtf8().constData()))) {
        if (m_producer && m_producer->is_valid()) {
#ifdef CONSUMER_PLAYBACK_CONTROL
            seek(position);
#else
            m_producer->seek(position);
#endif
        }
        play(speed);
    }
}

void Controller::resetURL()
{
    m_url = QString();
}

QImage Controller::image(Mlt::Frame *frame, int width, int height)
{
    QImage result;
    if (frame && frame->is_valid()) {
        if (width > 0 && height > 0) {
            frame->set("consumer.rescale", "bilinear");
            frame->set("consumer.deinterlacer", "onefield");
            frame->set("consumer.top_field_first", -1);
        }
        mlt_image_format format = mlt_image_rgba;
        const uchar *image = frame->get_image(format, width, height);
        // Conversion from mlt_image_vulkan fails without changing the pointer.
        // Copying that struct as pixels crashes. A thumbnail is not worth a
        // GPU download on this thread.
        if (image && format == mlt_image_rgba) {
            QImage temp(width, height, QImage::Format_ARGB32);
            memcpy(temp.scanLine(0), image, size_t(width * height * 4));
            result = temp.rgbSwapped();
        }
    } else {
        result = QImage(width, height, QImage::Format_ARGB32);
        result.fill(QColor(Qt::red).rgb());
    }
    return result;
}

QImage Controller::image(Producer &producer, int frameNumber, int width, int height)
{
    QImage result;
    if (frameNumber > producer.get_length() - kThumbnailOutSeekFactor) {
        producer.seek(frameNumber - kThumbnailOutSeekFactor - 1);
        for (int i = 0; i < kThumbnailOutSeekFactor; ++i) {
            QScopedPointer<Mlt::Frame> frame(producer.get_frame());
            QImage temp = image(frame.data(), width, height);
            if (!temp.isNull())
                result = temp;
        }
    } else {
        producer.seek(frameNumber);
        QScopedPointer<Mlt::Frame> frame(producer.get_frame());
        result = image(frame.data(), width, height);
    }
    return result;
}

void Controller::updateAvformatCaching(int trackCount)
{
    int i = QThreadPool::globalInstance()->maxThreadCount() + trackCount * 2;
    mlt_service_cache_set_size(nullptr, "producer_avformat", qMax(4, i));
}

bool Controller::isAudioFilter(const QString &name)
{
    QScopedPointer<Properties> metadata(
        m_repo->metadata(mlt_service_filter_type, name.toLatin1().constData()));
    if (metadata->is_valid()) {
        Properties tags(metadata->get_data("tags"));
        if (tags.is_valid()) {
            for (int j = 0; j < tags.count(); ++j) {
                if (!qstricmp(tags.get(j), "Audio"))
                    return true;
            }
        }
    }
    return false;
}

int Controller::realTime() const
{
    int realtime = 1;
#if QT_POINTER_SIZE == 4
    // Limit to 1 rendering thread on 32-bit process to reduce memory usage.
    int threadCount = 1;
#else
    int threadCount = QThread::idealThreadCount();
#endif
    threadCount = threadCount > 2 ? qMin(threadCount - 1, 3) : 1;

    if (Settings.isVulkan()) {
        realtime = Settings.playerRealtime() ? qMin(threadCount, 2) : -qMin(threadCount, 3);
    } else if (!Settings.playerRealtime()) {
        if (Settings.isMovit()) {
            return -1;
        }
        realtime = -threadCount;
    }
    return realtime;
}

void Controller::setImageDurationFromDefault(Service *service) const
{
    if (service && service->is_valid()) {
        if (isImageProducer(service) && !service->get_int("shotcut_sequence")) {
            service->set("ttl", 1);
            service->set("length",
                         service->frames_to_time(qRound(m_profile.fps() * kMaxImageDurationSecs),
                                                 mlt_time_clock));
            service->set("out", qRound(m_profile.fps() * Settings.imageDuration()) - 1);
        }
    }
}

void Controller::setDurationFromDefault(Producer *producer) const
{
    if (producer && producer->is_valid()) {
        int out = qRound(m_profile.fps() * Settings.imageDuration()) - 1;
        if (out >= producer->get_length())
            producer->set("length", producer->frames_to_time(out + 1, mlt_time_clock));
        producer->set("length",
                      producer->frames_to_time(qRound(m_profile.fps() * kMaxImageDurationSecs),
                                               mlt_time_clock));
        producer->set("out", out);
    }
}

void Controller::lockCreationTime(Producer *producer) const
{
    // Apply the creation_time property on the producer so that it will persist
    // through XML serialization/deserialization.
    if (producer && producer->is_valid() && isFileProducer(producer)) {
        int64_t creation_time = producer->get_creation_time();
        if (creation_time != 0) {
            producer->set_creation_time(creation_time);
        }
    }
}

Producer *Controller::setupNewProducer(Producer *newProducer) const
{
    // Call this function before adding a new producer to Shotcut so that
    // It will be configured correctly. The returned producer must be deleted.
    QString serviceName = newProducer->get("mlt_service");
    if (serviceName == "avformat") {
        // Convert avformat to avformat-novalidate so that XML loads faster.
        newProducer->set("mlt_service", "avformat-novalidate");
    }
    setImageDurationFromDefault(newProducer);
    lockCreationTime(newProducer);
    newProducer->get_length_time(mlt_time_clock);

    if (serviceName.startsWith("avformat")) {
        newProducer->set("mute_on_pause", 0);
        // Encapsulate in a chain to enable timing effects
        if (newProducer->type() != mlt_service_chain_type) {
            Mlt::Chain *chain = new Mlt::Chain(MLT.profile());
            chain->set_source(*newProducer);
            chain->get_length_time(mlt_time_clock);
            chain->attach_normalizers();

            // Move all non-loader filters to the chain in case this was a clip-only project.
            int i = 0;
            QScopedPointer<Mlt::Filter> filter(newProducer->filter(i));
            while (filter && filter->is_valid()) {
                if (Util::isUserFilter(filter.data())) {
                    newProducer->detach(*filter);
                    chain->Service::attach(*filter);
                } else {
                    ++i;
                }
                filter.reset(newProducer->filter(i));
            }
            return chain;
        }
    }
    return new Mlt::Producer(newProducer);
}

QUuid Controller::uuid(Mlt::Properties &properties) const
{
    return QUuid(properties.get(kUuidProperty));
}

void Controller::setUuid(Mlt::Properties &properties, QUuid uid) const
{
    properties.set(kUuidProperty, (uid.toByteArray() + '\n').data());
}

QUuid Controller::ensureHasUuid(Mlt::Properties &properties) const
{
    if (properties.get(kUuidProperty)) {
        return uuid(properties);
    }
    QUuid newUid = QUuid::createUuid();
    setUuid(properties, newUid);
    return newUid;
}

bool Controller::isVulkanFilter(const QString &service)
{
    return AddOnQmlGenerator::isVulkanService(service);
}

bool Controller::isGpuFilter(const QString &service)
{
    return service.startsWith(QLatin1String("movit.")) || service.startsWith(QLatin1String("glsl."))
           || isVulkanFilter(service);
}

const char *Controller::lumaTransitionService()
{
    if (Settings.isVulkan())
        return "placebo.luma_mix";
    return Settings.isMovit() ? "movit.luma_mix" : "luma";
}

static int indexOfFirstNonGpu(Producer &toProducer)
{
    for (int i = 0; i < toProducer.filter_count(); i++) {
        QScopedPointer<Mlt::Filter> filter(toProducer.filter(i));
        if (Util::isUserFilter(filter.data()) && filter->get("mlt_service")) {
            if (!Controller::isGpuFilter(QString::fromLatin1(filter->get("mlt_service"))))
                return i;
        }
    }
    Mlt::Chain toChain(toProducer);
    for (int i = 0; i < toChain.link_count(); i++) {
        QScopedPointer<Mlt::Link> link(toChain.link(i));
        if (Util::isUserLink(link.data()) && link->get("mlt_service")) {
            if (!Controller::isGpuFilter(QString::fromLatin1(link->get("mlt_service"))))
                return i;
        }
    }
    return -1;
}

static int firstPostUserFilterIndex(Producer &producer)
{
    for (int i = 0; i < producer.filter_count(); i++) {
        QScopedPointer<Mlt::Filter> filter(producer.filter(i));
        if (Util::isPostUserFilter(filter.data()))
            return i;
    }
    return producer.filter_count();
}

static void moveTrackVolumeFilterToEnd(Producer &producer)
{
    int trackVolumeIndex = -1;
    for (int i = 0; i < producer.filter_count(); i++) {
        QScopedPointer<Mlt::Filter> filter(producer.filter(i));
        if (filter && filter->get(kShotcutTrackVolumeProperty)) {
            trackVolumeIndex = i;
            break;
        }
    }
    if (trackVolumeIndex < 0)
        return;

    // Keep track volume immediately before hidden post filters such as the
    // audio-level meter. Moving onto the post-filter index puts volume after it
    // when volume currently sits before that meter.
    const int firstPost = firstPostUserFilterIndex(producer);
    int target = (trackVolumeIndex < firstPost) ? firstPost - 1 : firstPost;
    if (target < 0)
        target = 0;
    if (trackVolumeIndex != target)
        producer.move_filter(trackVolumeIndex, target);
}

void Controller::copyFilters(Producer &fromProducer,
                             Producer &toProducer,
                             bool fromClipboard,
                             int filterIndex)
{
    int in = fromProducer.get(kFilterInProperty) ? fromProducer.get_int(kFilterInProperty)
                                                 : fromProducer.get_in();
    int out = fromProducer.get(kFilterOutProperty) ? fromProducer.get_int(kFilterOutProperty)
                                                   : fromProducer.get_out();
    int count = fromProducer.filter_count();
    int filterCount = 0;
    // Destination index for pasted GPU filters, taken before any of them attach.
    int firstNonGpuService = fromClipboard ? indexOfFirstNonGpu(toProducer) : -1;

    for (int i = 0; i < count; i++) {
        QScopedPointer<Mlt::Filter> fromFilter(fromProducer.filter(i));
        if ((Util::isUserFilter(fromFilter.data()) || fromFilter->get(kShotcutTrackVolumeProperty))
            && fromFilter->get("mlt_service")) {
            filterCount++;
            if (filterIndex >= 0 && filterIndex != (filterCount - 1)) {
                continue;
            }

            if (filterIndex == FILTER_INDEX_ENABLED && fromFilter->get_int("disable")) {
                continue;
            }

            // Determine if filter can be added
            auto metadata = MAIN.filterController()->metadataForService(fromFilter.data());
            if (metadata) {
                if (metadata->isClipOnly() && !MLT.isClipProducer(toProducer)) {
                    continue;
                }
                if (!metadata->allowMultiple()) {
                    std::unique_ptr<Mlt::Filter> existing(
                        getFilter(metadata->uniqueId(), &toProducer));
                    if (Util::isUserFilter(existing.get())) {
                        continue;
                    }
                }
            }

            // Add the filter to the target producer
            Mlt::Filter toFilter(MLT.profile(), fromFilter->get("mlt_service"));
            if (toFilter.is_valid()) {
                toFilter.inherit(*fromFilter);
                toFilter.clear(kShotcutTrackVolumeProperty);
                if (filterIndex != FILTER_INDEX_ALL)
                    toFilter.clear("disable");
                // Force any 2-pass filters to require re-analysis
                toFilter.clear("results");
                toProducer.attach(toFilter);

                if (fromClipboard) {
                    // Retarget while this filter is still last. adjustFilters only
                    // walks a suffix, and the moves below take it off the end.
                    adjustFilters(toProducer, toProducer.filter_count() - 1);
                    int newIndex = toProducer.filter_count() - 1;
                    if (firstNonGpuService >= 0 && metadata && metadata->needsGPU()) {
                        toProducer.move_filter(newIndex, firstNonGpuService);
                        newIndex = firstNonGpuService++;
                    }
                    // Keep pasted filters ahead of hidden post filters (track audio
                    // level) so the filters panel does not bind the new row to one.
                    const int postIndex = firstPostUserFilterIndex(toProducer);
                    if (newIndex > postIndex) {
                        toProducer.move_filter(newIndex, postIndex);
                        if (firstNonGpuService >= postIndex && firstNonGpuService < newIndex)
                            ++firstNonGpuService;
                    }
                } else {
                    toFilter.set(kFilterInProperty, fromFilter->get_in() - in);
                    if (fromFilter->get_out() != out) {
                        toFilter.set(kFilterOutProperty,
                                     fromFilter->get_out() - fromFilter->get_in());
                    }
                }
            }
        }
    }

    if (fromProducer.type() == mlt_service_chain_type
        && toProducer.type() == mlt_service_chain_type) {
        Mlt::Chain fromChain(fromProducer);
        Mlt::Chain toChain(toProducer);
        count = fromChain.link_count();
        for (int i = 0; i < count; i++) {
            QScopedPointer<Mlt::Link> fromLink(fromChain.link(i));
            if (fromLink && fromLink->is_valid() && fromLink->get("mlt_service")
                && Util::isUserLink(fromLink.data())) {
                filterCount++;
                if (filterIndex >= 0 && filterIndex != (filterCount - 1)) {
                    continue;
                }
                // Today, time filters cannot be disabled, but just in case that changes or other links added
                if (filterIndex == FILTER_INDEX_ENABLED && fromLink->get_int("disable")) {
                    continue;
                }
                Mlt::Link toLink(fromLink->get("mlt_service"));
                if (toLink.is_valid()) {
                    toLink.inherit(*fromLink);
                    toChain.attach(toLink);
                    if (firstNonGpuService >= 0
                        && QString::fromLatin1(fromLink->get("mlt_service")).startsWith("movit."))
                        toChain.move_link(toChain.link_count(), firstNonGpuService++);
                }
            }
        }
    }
}

void Controller::copyFilters(Mlt::Producer *producer, int filterIndex)
{
    if (producer && producer->is_valid()) {
        initFiltersClipboard();
        copyFilters(*producer, *m_filtersClipboard, false, filterIndex);
    } else if (m_producer && m_producer->is_valid()) {
        initFiltersClipboard();
        copyFilters(*m_producer, *m_filtersClipboard, false, filterIndex);
    }
}

void Controller::pasteFilters(Mlt::Producer *producer, Producer *fromProducer)
{
    Mlt::Producer *targetProducer = (producer && producer->is_valid())       ? producer
                                    : (m_producer && m_producer->is_valid()) ? m_producer.data()
                                                                             : nullptr;
    if (targetProducer) {
        if (fromProducer && fromProducer->is_valid()) {
            copyFilters(*fromProducer, *targetProducer, true, FILTER_INDEX_ALL);
        } else if (hasFiltersOnClipboard()) {
            copyFilters(*m_filtersClipboard, *targetProducer, true, FILTER_INDEX_ALL);
        }
        moveTrackVolumeFilterToEnd(*targetProducer);
    }
}

static void promoteSimpleKeyframeProperty(Mlt::Filter &filter,
                                          QmlMetadata *meta,
                                          const QString &name)
{
    if (!meta || !meta->keyframes() || filter.get_animation(name.toUtf8().constData()))
        return;

    // Cause a string property to be interpreted as an animated value.
    const QByteArray key = name.toUtf8();
    QmlKeyframesParameter *parameter = meta->keyframes()->parameter(name);
    if (parameter && parameter->isColor())
        filter.anim_get_color(key.constData(), 0, filter.get_length());
    else if (parameter && parameter->isRectangle())
        filter.anim_get_rect(key.constData(), 0, filter.get_length());
    else
        filter.anim_get_double(key.constData(), 0, filter.get_length());
}

void Controller::adjustFilters(Producer &producer, int index)
{
    bool changed = false;
    int in = producer.get(kFilterInProperty) ? producer.get_int(kFilterInProperty)
                                             : producer.get_in();
    int out = producer.get(kFilterOutProperty) ? producer.get_int(kFilterOutProperty)
                                               : producer.get_out();
    int n = producer.filter_count();

    for (; index < n; index++) {
        QScopedPointer<Mlt::Filter> filter(producer.filter(index));

        if (filter && filter->is_valid()) {
            QString filterName = filter->get(kShotcutFilterProperty);
            if (filterName.startsWith("fadeIn") && !filter->get(kShotcutAnimInProperty)) {
                // Convert legacy fadeIn filters.
                filter->set(kShotcutAnimInProperty, filter->get_length());
            } else if (filterName.startsWith("fadeOut") && !filter->get(kShotcutAnimOutProperty)) {
                // Convert legacy fadeOut filters.
                filter->set(kShotcutAnimOutProperty, filter->get_length());
            }
            if (Util::isUserFilter(filter.data())) {
                int filterIn = in;
                int filterOut = out;
                if (filter->get(kFilterInProperty))
                    filterIn += filter->get_int(kFilterInProperty);
                if (filter->get(kFilterOutProperty))
                    filterOut = qMin(filterIn + filter->get_int(kFilterOutProperty), out);
                filter->set_in_and_out(filterIn, filterOut);
                changed = true;

                if (filterName == "fadeOutBrightness") {
                    const char *key = filter->get_int("alpha") != 1 ? "alpha" : "level";
                    filter->clear(key);
                    filter->anim_set(key,
                                     1,
                                     filter->get_length()
                                         - std::max(filter->get_int(kShotcutAnimOutProperty), 2));
                    filter->anim_set(key, 0, filter->get_length() - 1);
                } else if (filterName == "fadeOutMovit" || filterName == "fadeOutVulkan") {
                    const char *key = (filterName == "fadeOutVulkan") ? "param.opacity" : "opacity";
                    filter->clear(key);
                    filter->anim_set(key,
                                     1,
                                     filter->get_length()
                                         - std::max(filter->get_int(kShotcutAnimOutProperty), 2),
                                     0,
                                     mlt_keyframe_smooth_natural);
                    filter->anim_set(key, 0, filter->get_length() - 1);
                } else if (filterName == "fadeOutVolume") {
                    filter->clear("level");
                    filter->anim_set("level",
                                     0,
                                     filter->get_length()
                                         - std::max(filter->get_int(kShotcutAnimOutProperty), 2));
                    filter->anim_set("level", -60, filter->get_length() - 1);
                } else if (filter->get_int(kShotcutAnimOutProperty) > 0) {
                    // Update simple keyframes.
                    QmlMetadata *meta = MAIN.filterController()->metadataForService(filter.data());
                    if (meta && meta->keyframes()) {
                        foreach (QString name, meta->keyframes()->simpleProperties()) {
                            if (!filter->get_animation(name.toUtf8().constData()))
                                promoteSimpleKeyframeProperty(*filter, meta, name);
                            Mlt::Animation animation = filter->get_animation(
                                name.toUtf8().constData());
                            if (animation.is_valid()) {
                                int n = animation.key_count();
                                if (n > 1) {
                                    animation.set_length(filter->get_length());
                                    animation.key_set_frame(n - 2,
                                                            filter->get_length()
                                                                - filter->get_int(
                                                                    kShotcutAnimOutProperty));
                                    animation.key_set_frame(n - 1, filter->get_length() - 1);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (changed)
        MLT.refreshConsumer();
}

static void shiftKeyframes(Mlt::Service *service, QmlMetadata *meta, int delta)
{
    if (!meta || !meta->keyframes() || meta->keyframes()->parameterCount() < 1) {
        return;
    }
    QmlKeyframesMetadata *keyMeta = meta->keyframes();
    for (int parameterIndex = 0; parameterIndex < keyMeta->parameterCount(); parameterIndex++) {
        QmlKeyframesParameter *paramMeta = keyMeta->parameter(parameterIndex);
        QString name = paramMeta->property();
        Mlt::Animation animation = service->get_animation(qUtf8Printable(name));
        if (animation.is_valid()) {
            // Keyframes are not allowed to have negative positions because
            // there is no way for the user to interact with them.
            // Handle keyframes that will become negative by deleting them.
            if (animation.key_get_frame(0) < delta) {
                // Create a new keyframe at position that will become 0 based on interpolated value
                int previous = 0;
                animation.previous_key(delta, previous);
                mlt_keyframe_type existingType = animation.keyframe_type(previous);
                if (paramMeta->isRectangle()) {
                    auto value = service->anim_get_rect(qUtf8Printable(name), delta);
                    service->anim_set(qUtf8Printable(name), value, delta, 0, existingType);
                } else if (paramMeta->isColor()) {
                    auto value = service->anim_get_color(qUtf8Printable(name), delta);
                    service->anim_set(qUtf8Printable(name), value, delta, 0, existingType);
                } else {
                    double value = service->anim_get_double(qUtf8Printable(name), delta);
                    service->anim_set(qUtf8Printable(name), value, delta, 0, existingType);
                    foreach (QString gangName, paramMeta->gangedProperties()) {
                        Mlt::Animation gangAnim = service->get_animation(qUtf8Printable(gangName));
                        double gangValue = service->anim_get_double(qUtf8Printable(gangName), delta);
                        service->anim_set(qUtf8Printable(gangName), gangValue, delta, existingType);
                    }
                }
                // Remove all keyframes that will be negative position
                int count = animation.key_count();
                for (int keyframeIndex = 0; keyframeIndex < count;) {
                    int frame = animation.key_get_frame(keyframeIndex);
                    if (frame < delta) {
                        animation.remove(frame);
                        animation.interpolate();
                        --count;
                    } else {
                        break;
                    }
                }
                foreach (QString gangName, paramMeta->gangedProperties()) {
                    Mlt::Animation gangAnim = service->get_animation(qUtf8Printable(gangName));
                    int gangKeyCount = gangAnim.key_count();
                    for (int keyframeIndex = 0; keyframeIndex < gangKeyCount;) {
                        int frame = gangAnim.key_get_frame(keyframeIndex);
                        if (frame < delta) {
                            gangAnim.remove(frame);
                            gangAnim.interpolate();
                            gangKeyCount -= 1;
                        } else {
                            break;
                        }
                    }
                }
            }
            // Shift all the keyframes proportional to the delta
            animation.shift_frames(-delta);
            foreach (QString gangName, paramMeta->gangedProperties()) {
                Mlt::Animation gangAnim = service->get_animation(qUtf8Printable(gangName));
                if (gangAnim.is_valid())
                    gangAnim.shift_frames(-delta);
            }
        }
    }
}

void Controller::adjustFilter(
    Mlt::Filter *filter, int in, int out, int inDelta, int outDelta, int keyframeDelta)
{
    if (!filter || !filter->is_valid()) {
        return;
    }

    QString filterName = filter->get(kShotcutFilterProperty);
    QmlMetadata *meta = MAIN.filterController()->metadataForService(filter);

    if ((inDelta || outDelta) && meta && meta->mlt_service().startsWith("vidstab")) {
        filter->clear("results");
    }

    if (inDelta) {
        if (in + inDelta < 0) {
            inDelta = -in;
        }
        if (keyframeDelta
            && filter->get_int(kShotcutAnimInProperty) == filter->get_int(kShotcutAnimOutProperty)) {
            // Shift all keyframes proportional to the in delta if they are not simple keyframes
            shiftKeyframes(filter, meta, keyframeDelta);
        }
        if (filterName.startsWith("fadeIn")) {
            if (!filter->get(kShotcutAnimInProperty)) {
                // Convert legacy fadeIn filters.
                filter->set(kShotcutAnimInProperty, filter->get_length());
            }
            filter->set_in_and_out(in + inDelta, filter->get_out());
            emit MAIN.serviceInChanged(inDelta, filter);
        } else if (filterName.startsWith("fadeOut")) {
            if (!filter->get(kShotcutAnimOutProperty)) {
                // Convert legacy fadeOut filters.
                filter->set(kShotcutAnimOutProperty, filter->get_length());
            }
            filter->set_in_and_out(in + inDelta, filter->get_out());
            if (filterName == "fadeOutBrightness") {
                const char *key = filter->get_int("alpha") != 1 ? "alpha" : "level";
                filter->clear(key);
                filter->anim_set(key,
                                 1,
                                 filter->get_length()
                                     - std::max(filter->get_int(kShotcutAnimOutProperty), 2));
                filter->anim_set(key, 0, filter->get_length() - 1);
            } else if (filterName == "fadeOutMovit" || filterName == "fadeOutVulkan") {
                const char *key = (filterName == "fadeOutVulkan") ? "param.opacity" : "opacity";
                filter->clear(key);
                filter->anim_set(key,
                                 1,
                                 filter->get_length()
                                     - std::max(filter->get_int(kShotcutAnimOutProperty), 2),
                                 0,
                                 mlt_keyframe_smooth_natural);
                filter->anim_set(key, 0, filter->get_length() - 1);
            } else if (filterName == "fadeOutVolume") {
                filter->clear("level");
                filter->anim_set("level",
                                 0,
                                 filter->get_length()
                                     - std::max(filter->get_int(kShotcutAnimOutProperty), 2));
                filter->anim_set("level", -60, filter->get_length() - 1);
            }
            emit MAIN.serviceInChanged(inDelta, filter);
        } else if (Util::isUserFilter(filter) && filter->get_in() <= in) {
            filter->set_in_and_out(in + inDelta, filter->get_out());
            emit MAIN.serviceInChanged(inDelta, filter);
        }
    }

    if (outDelta) {
        if (filterName.startsWith("fadeOut")) {
            if (!filter->get(kShotcutAnimOutProperty)) {
                // Convert legacy fadeOut filters.
                filter->set(kShotcutAnimOutProperty, filter->get_length());
            }
            filter->set_in_and_out(filter->get_in(), out - outDelta);
            if (filterName == "fadeOutBrightness") {
                const char *key = filter->get_int("alpha") != 1 ? "alpha" : "level";
                filter->clear(key);
                filter->anim_set(key,
                                 1,
                                 filter->get_length()
                                     - std::max(filter->get_int(kShotcutAnimOutProperty), 2));
                filter->anim_set(key, 0, filter->get_length() - 1);
            } else if (filterName == "fadeOutMovit" || filterName == "fadeOutVulkan") {
                const char *key = (filterName == "fadeOutVulkan") ? "param.opacity" : "opacity";
                filter->clear(key);
                filter->anim_set(key,
                                 1,
                                 filter->get_length()
                                     - std::max(filter->get_int(kShotcutAnimOutProperty), 2),
                                 0,
                                 mlt_keyframe_smooth_natural);
                filter->anim_set(key, 0, filter->get_length() - 1);
            } else if (filterName == "fadeOutVolume") {
                filter->clear("level");
                filter->anim_set("level",
                                 0,
                                 filter->get_length()
                                     - std::max(filter->get_int(kShotcutAnimOutProperty), 2));
                filter->anim_set("level", -60, filter->get_length() - 1);
            }
            emit MAIN.serviceOutChanged(outDelta, filter);
        } else if (Util::isUserFilter(filter) && filter->get_out() >= out) {
            filter->set_in_and_out(filter->get_in(), out - outDelta);
            emit MAIN.serviceOutChanged(outDelta, filter);

            // Update simple keyframes
            if ((filter->get_int(kShotcutAnimInProperty) || filter->get_int(kShotcutAnimOutProperty))
                && meta && meta->keyframes()) {
                for (const QString &name : meta->keyframes()->simpleProperties()) {
                    if (!filter->get_animation(name.toUtf8().constData()))
                        promoteSimpleKeyframeProperty(*filter, meta, name);
                    Mlt::Animation animation = filter->get_animation(name.toUtf8().constData());
                    if (animation.is_valid()) {
                        int n = animation.key_count();
                        if (n > 1) {
                            animation.set_length(filter->get_length());
                            if (filter->get_int(kShotcutAnimInProperty) > filter->get_length() - 1) {
                                animation.key_set_frame(n - 1, filter->get_length() - 1);
                            } else if (filter->get_int(kShotcutAnimOutProperty)) {
                                animation.key_set_frame(n - 2,
                                                        filter->get_length()
                                                            - filter->get_int(
                                                                kShotcutAnimOutProperty));
                                animation.key_set_frame(n - 1, filter->get_length() - 1);
                            }
                        }
                    }
                }
            }
        }
    }
}

void Controller::adjustClipFilters(
    Mlt::Producer &producer, int in, int out, int inDelta, int outDelta, int keyframeDelta)
{
    for (int j = 0; j < producer.filter_count(); j++) {
        QScopedPointer<Mlt::Filter> filter(producer.filter(j));
        adjustFilter(filter.data(), in, out, inDelta, outDelta, keyframeDelta);
    }

    // Adjust link in/out
    if (producer.type() == mlt_service_chain_type) {
        Mlt::Chain chain(producer);
        int link_count = chain.link_count();
        for (int j = 0; j < link_count; j++) {
            QScopedPointer<Mlt::Link> link(chain.link(j));
            QmlMetadata *meta = MAIN.filterController()->metadataForService(link.data());
            if (link && link->is_valid()) {
                if (keyframeDelta) {
                    shiftKeyframes(link.data(), meta, keyframeDelta);
                }
                if (link->get_out() >= out) {
                    link->set_in_and_out(link->get_in(), out - outDelta);
                    emit MAIN.serviceOutChanged(outDelta, link.data());
                }
                if (link->get_in() <= in) {
                    link->set_in_and_out(in + inDelta, link->get_out());
                    emit MAIN.serviceInChanged(inDelta, link.data());
                }
            }
        }
    }
}

void Controller::setSavedProducer(Mlt::Producer *producer)
{
    m_savedProducer.reset(new Mlt::Producer(producer));
}

Link *Controller::getLink(const QString &name, Service *service)
{
    if (service->type() == mlt_service_chain_type) {
        Chain chain(*service);
        int link_count = chain.link_count();
        for (int j = 0; j < link_count; j++) {
            Link *link = chain.link(j);
            if (link && link->is_valid()) {
                if (name == QString::fromUtf8(link->get(kShotcutFilterProperty))
                    || name == QString::fromUtf8(link->get("mlt_service")))
                    return link;
                delete link;
            }
        }
    }
    return nullptr;
}

Filter *Controller::getFilter(const QString &name, Service *service)
{
    for (int i = 0; i < service->filter_count(); i++) {
        Mlt::Filter *filter = service->filter(i);
        if (filter) {
            auto filterName = QString::fromUtf8(filter->get(kShotcutFilterProperty));
            if (filterName.isEmpty()) {
                filterName = QString::fromUtf8(filter->get("mlt_service"));
            }
            if (name == filterName)
                return filter;
            delete filter;
        }
    }
    return nullptr;
}

void Controller::setProjectFolder(const QString &folderName)
{
    m_projectFolder = folderName;
    if (!m_projectFolder.isEmpty())
        Settings.setSavePath(m_projectFolder);
    LOG_DEBUG() << "project folder" << m_projectFolder;
}

QChar Controller::decimalPoint()
{
    QChar result('.');
    Mlt::Producer producer(profile(), "color", "black");
    if (producer.is_valid()) {
        const char *timeString = producer.get_length_time(mlt_time_clock);
        if (qstrlen(timeString) >= 8) // HH:MM:SS.ms
            result = timeString[8];
    }
    return result;
}

void Controller::resetLocale()
{
    ::qputenv(MLT_LC_NAME, "C");
    ::setlocale(MLT_LC_CATEGORY, "C");
    LOG_INFO() << "decimal point .";
}

int Controller::filterIn(Playlist &playlist, int clipIndex)
{
    int result = -1;
    QScopedPointer<Mlt::ClipInfo> info(playlist.clip_info(clipIndex));
    if (info) {
        QScopedPointer<Mlt::ClipInfo> info2(playlist.clip_info(clipIndex - 1));
        if (info2 && info2->producer && info2->producer->is_valid()
            && info2->producer->get(kShotcutTransitionProperty)) {
            // Factor in a transition left of the clip.
            result = info->frame_in - info2->frame_count;
        } else {
            result = info->frame_in;
        }
    }
    return result;
}

int Controller::filterOut(Playlist &playlist, int clipIndex)
{
    int result = -1;
    QScopedPointer<Mlt::ClipInfo> info(playlist.clip_info(clipIndex));
    if (info) {
        QScopedPointer<Mlt::ClipInfo> info2(playlist.clip_info(clipIndex + 1));
        if (info2 && info2->producer && info2->producer->is_valid()
            && info2->producer->get(kShotcutTransitionProperty)) {
            // Factor in a transition right of the clip.
            result = info->frame_out + info2->frame_count;
        } else {
            result = info->frame_out;
        }
    }
    return result;
}

void Controller::setPreviewScale(int scale)
{
    auto width = m_profile.width();
    auto height = m_profile.height();
    if (scale > 0) {
        height = MIN(scale, m_profile.height());
        width = (height == m_profile.height())
                    ? m_profile.width()
                    : Util::coerceMultiple(
                        height * m_profile.display_aspect_num() / m_profile.display_aspect_den()
                        * m_profile.sample_aspect_den() / m_profile.sample_aspect_num());
    }
    LOG_DEBUG() << width << "x" << height;
    m_previewProfile.set_width(width);
    m_previewProfile.set_height(height);
    if (m_consumer) {
        m_consumer->set("width", width);
        m_consumer->set("height", height);
    }
}

void Controller::updatePreviewProfile()
{
    m_previewProfile.set_colorspace(m_profile.colorspace());
    m_previewProfile.set_frame_rate(m_profile.frame_rate_num(), m_profile.frame_rate_den());
    m_previewProfile.set_width(Util::coerceMultiple(m_profile.width()));
    m_previewProfile.set_height(Util::coerceMultiple(m_profile.height()));
    m_previewProfile.set_progressive(m_profile.progressive());
    m_previewProfile.set_sample_aspect(m_profile.sample_aspect_num(), m_profile.sample_aspect_den());
    m_previewProfile.set_display_aspect(m_profile.display_aspect_num(),
                                        m_profile.display_aspect_den());
    m_previewProfile.set_explicit(true);
}

void Controller::purgeMemoryPool()
{
    ::mlt_pool_purge();
}

bool Controller::fullRange(Producer &producer)
{
    bool full = !qstrcmp(producer.get("meta.media.color_range"), "full");
    for (int i = 0; !full && i < producer.get_int("meta.media.nb_streams"); i++) {
        QString key = QStringLiteral("meta.media.%1.stream.type").arg(i);
        QString streamType(producer.get(key.toLatin1().constData()));
        if (streamType == "video") {
            if (i == producer.get_int("video_index")) {
                key = QStringLiteral("meta.media.%1.codec.pix_fmt").arg(i);
                QString pix_fmt = QString::fromLatin1(producer.get(key.toLatin1().constData()));
                if (pix_fmt.startsWith("yuvj")) {
                    full = true;
                } else if (pix_fmt.contains("gbr") || pix_fmt.contains("rgb")) {
                    full = true;
                }
            }
        }
    }
    return full;
}

bool Controller::isTrackProducer(Producer &producer)
{
    mlt_service_type service_type = producer.type();
    return service_type == mlt_service_playlist_type
           || (service_type == mlt_service_tractor_type && producer.get_int(kShotcutXmlProperty));
}

bool Controller::isClipProducer(Producer &producer)
{
    // meta.fx_cut is on the parent producer; playlist cuts are not the parent.
    return !isTrackProducer(producer) && !producer.parent().get_int("meta.fx_cut");
}

int Controller::checkFile(const QString &path)
{
    int error = 0;
    if (path.endsWith(".json") || path.endsWith(".rawr") || path.endsWith(".lottie")
        || path.endsWith(".riv") || path.endsWith(".tgs") || path.endsWith(".avd")
        || path.endsWith(".aep") || path.endsWith(".lot")) {
        QString shotcutPath = qApp->applicationDirPath();
#if defined(Q_OS_UNIX) && !defined(Q_OS_MAC)
        QFileInfo meltPath(shotcutPath, "melt-7");
#else
        QFileInfo meltPath(shotcutPath, "melt");
#endif
        QStringList args;
        args << "-quiet"
             << "-consumer"
             << "null"
             << "real_time=0"
             << "out=0"
             << "terminate_on_pause=1"
             << "glaxnimate:" + path;
        LOG_DEBUG() << meltPath.absoluteFilePath() + " " + args.join(' ');
        error = QProcess::execute(meltPath.absoluteFilePath(), args);
    }
    return error;
}

bool Controller::blockRefresh(bool block)
{
    m_blockRefresh = block;
    return m_blockRefresh;
}

void Controller::configureHardwareDecoder(bool enable)
{
    auto var = "MLT_AVFORMAT_HWACCEL";
    if (enable) {
        if (!qEnvironmentVariableIsSet(var)) {
#if defined(Q_OS_MAC)
            qputenv(var, "videotoolbox");
#elif defined(Q_OS_WIN)
#if defined(USE_VULKAN_DECODE)
            if (Settings.isVulkan())
                qputenv(var, "vulkan");
            else
#endif
                qputenv(var, "d3d11va");
#elif defined(Q_OS_LINUX)
            qputenv(var, "vaapi");
#endif
        }
    } else {
        qunsetenv("MLT_AVFORMAT_HWACCEL");
    }
}

void Controller::setSafeMode()
{
    if (Settings.safeMode()) {
        ::qputenv("MLT_REPOSITORY_DENY", "libmltqt:libmltglaxnimate:libmltopenfx");
        ::qputenv("VST_PATH", "C:/__shotcut_safe_mode_no_vst__");
    } else {
        ::qputenv("MLT_REPOSITORY_DENY", "libmltqt:libmltglaxnimate");
        ::qunsetenv("VST_PATH");
    }
}

void TransportControl::play(double speed)
{
    MLT.play(speed);
}

void TransportControl::pause(int position)
{
    MLT.pause(position);
}

void TransportControl::stop()
{
    MLT.stop();
}

void TransportControl::seek(int position)
{
    MLT.seek(position);
}

void TransportControl::rewind(bool forceChangeDirection)
{
    MLT.rewind(forceChangeDirection);
}

void TransportControl::fastForward(bool forceChangeDirection)
{
    MLT.fastForward(forceChangeDirection);
}

void TransportControl::previous(int currentPosition)
{
    MLT.previous(currentPosition);
}

void TransportControl::next(int currentPosition)
{
    MLT.next(currentPosition);
}

void TransportControl::setIn(int in)
{
    MLT.setIn(in);
}

void TransportControl::setOut(int out)
{
    MLT.setOut(out);
}

} // namespace Mlt
