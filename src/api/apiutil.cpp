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

#include "api/apiutil.h"

#include "api/apiobject.h"
#include "docks/playlistdock.h"
#include "mainwindow.h"
#include "mltcontroller.h"
#include "mltpropertieslocker.h"
#include "proxymanager.h"
#include "shotcut_mlt_properties.h"
#include "util.h"

#include <Mlt.h>
#include <QCoreApplication>
#include <QFileInfo>
#include <QVariant>

#include <cmath>
#include <limits>

namespace Shotcut {
namespace Api {

namespace {

enum class ProducerKind {
    Unknown,
    Avformat,
    Image,
    Color,
    Glaxnimate,
    Tone,
    Count,
    Blip,
    ColorBars,
    Ising,
    Lissajous,
    Plasma,
    Noise,
    XmlClip
};

struct ProducerProperty
{
    QString name;
    QString key;
    QString type;
    QVariant defaultValue;
    QVariant minimum;
    QVariant maximum;
    QVariantList values;
    bool changesDuration = false;
    bool semantic = false;
    QString option = QStringLiteral("properties");
};

Mlt::Producer effectiveProducer(Mlt::Producer &producer)
{
    return producer.is_cut() ? producer.parent() : Mlt::Producer(producer);
}

ProducerKind producerKind(Mlt::Producer &producer)
{
    const QString service = QString::fromUtf8(producer.get("mlt_service"));
    const QString shotcutProducer = QString::fromUtf8(producer.get(kShotcutProducerProperty));
    const QString privateProducer = QString::fromUtf8(producer.get(kPrivateProducerProperty));
    if (service.startsWith("avformat") || service == "timewarp"
        || (service == "chain" && shotcutProducer == "avformat")) {
        return ProducerKind::Avformat;
    }
    if (service == "qimage" || service == "pixbuf")
        return ProducerKind::Image;
    if (service == "color" && privateProducer != "htmlGenerator")
        return ProducerKind::Color;
    if (service == "glaxnimate")
        return ProducerKind::Glaxnimate;
    if (service == "tone")
        return ProducerKind::Tone;
    if (service == "count")
        return ProducerKind::Count;
    if (service == "blipflash")
        return ProducerKind::Blip;
    if (service == "frei0r.test_pat_B")
        return ProducerKind::ColorBars;
    if (service == "frei0r.ising0r")
        return ProducerKind::Ising;
    if (service == "frei0r.lissajous0r")
        return ProducerKind::Lissajous;
    if (service == "frei0r.plasma")
        return ProducerKind::Plasma;
    if (service == "noise")
        return ProducerKind::Noise;
    if (service == "xml-clip")
        return ProducerKind::XmlClip;
    return ProducerKind::Unknown;
}

QVariantList values(const QVariantList &list)
{
    return list;
}

QList<ProducerProperty> descriptors(Mlt::Producer &producer)
{
    QList<ProducerProperty> result;
    if (!producer.is_valid() || MLT.isLiveProducer(&producer))
        return result;

    result.append({"name",
                   kShotcutCaptionProperty,
                   "string",
                   Util::clipDisplayName(&producer),
                   {},
                   {},
                   {},
                   false});
    result.append({"comment", kCommentProperty, "string", QString(), {}, {}, {}, false});
    result.append({"duration",
                   QString(),
                   "integer",
                   producer.get_playtime(),
                   1,
                   std::numeric_limits<int>::max(),
                   {},
                   true,
                   true});

    switch (producerKind(producer)) {
    case ProducerKind::Avformat: {
        result.append({"speed", QString(), "number", 1.0, 0.0025, 50.0, {}, true, true, "speed"});
        result.append({"pitchCorrection", "warp_pitch", "boolean", false});
        bool hasVideo = false;
        bool hasAudio = false;
        for (int i = 0; i < producer.get_int("meta.media.nb_streams"); ++i) {
            const QString type = QString::fromUtf8(producer.get(
                QStringLiteral("meta.media.%1.stream.type").arg(i).toUtf8().constData()));
            hasVideo = hasVideo || type == "video";
            hasAudio = hasAudio || type == "audio";
        }
        if (hasVideo || !producer.get_int("meta.media.nb_streams")) {
            result.append({"rotation", "rotate", "integer", 0, {}, {}, {0, 90, 180, 270}});
            result.append({"scanMode",
                           "force_progressive",
                           "integer",
                           producer.get_int("meta.media.progressive"),
                           {},
                           {},
                           {0, 1}});
            result.append({"fieldOrder",
                           "force_tff",
                           "integer",
                           producer.get_int("meta.media.top_field_first"),
                           {},
                           {},
                           {0, 1}});
            result.append(
                {"colorRange", "color_range", "string", "video", {}, {}, {"video", "full"}});
        }
        if (hasAudio || !producer.get_int("meta.media.nb_streams"))
            result.append({"audioSync", "video_delay", "number", 0.0});
        break;
    }
    case ProducerKind::Image:
        break;
    case ProducerKind::Color:
        result.append({"color", "resource", "string", "#000000"});
        break;
    case ProducerKind::Glaxnimate:
        result.append({"backgroundColor", "background", "string", "#00000000"});
        break;
    case ProducerKind::Tone:
        result.append({"frequency", "frequency", "integer", 1000, 20, 20000});
        result.append({"level", "level", "integer", 0, -90, 0});
        break;
    case ProducerKind::Count:
        result.append({"direction", "direction", "string", "down", {}, {}, {"down", "up"}});
        result.append({"style",
                       "style",
                       "string",
                       "seconds",
                       {},
                       {},
                       {"seconds", "seconds+1", "frames", "timecode", "clock"}});
        result.append({"sound", "sound", "string", "2pop", {}, {}, {"2pop", "silent", "frame0"}});
        result.append({"background", "background", "string", "clock", {}, {}, {"clock", "none"}});
        result.append({"drop", "drop", "boolean", true});
        break;
    case ProducerKind::Blip:
        result.append({"period", "period", "integer", 1, 1, 10});
        break;
    case ProducerKind::ColorBars:
        result.append({"type", "0", "integer", 4, 0, 7});
        result.append({"aspect", "1", "number", producer.get_double("1"), 0.0, 1.0});
        break;
    case ProducerKind::Ising:
        result.append({"temperature", "0", "number", 0.0, 0.0, 1.0});
        result.append({"borderGrowth", "1", "number", 1.0, 0.0, 1.0});
        result.append({"spontaneousGrowth", "2", "number", 1.0, 0.0, 1.0});
        break;
    case ProducerKind::Lissajous:
        result.append({"ratioX", "0", "number", 0.0, 0.0, 1.0});
        result.append({"ratioY", "1", "number", 0.0, 0.0, 1.0});
        break;
    case ProducerKind::Plasma:
        result.append({"speed1", "0", "number", 1.0, 0.0, 1.0});
        result.append({"speed2", "1", "number", 1.0, 0.0, 1.0});
        result.append({"speed3", "2", "number", 1.0, 0.0, 1.0});
        result.append({"speed4", "3", "number", 1.0, 0.0, 1.0});
        result.append({"move1", "4", "number", 1.0, 0.0, 1.0});
        result.append({"move2", "5", "number", 1.0, 0.0, 1.0});
        break;
    case ProducerKind::Noise:
    case ProducerKind::XmlClip:
    case ProducerKind::Unknown:
        break;
    }
    return result;
}

const ProducerProperty *findDescriptor(const QList<ProducerProperty> &descriptors,
                                       const QString &name)
{
    auto it = std::find_if(descriptors.cbegin(), descriptors.cend(), [&](const auto &descriptor) {
        return descriptor.name == name;
    });
    return it == descriptors.cend() ? nullptr : &*it;
}

QVariant readProperty(Mlt::Producer &producer,
                      const ProducerProperty &descriptor,
                      Mlt::Producer *clip = nullptr)
{
    if (descriptor.name == "speed")
        return Util::GetSpeedFromProducer(&producer);
    if (descriptor.name == "duration")
        return clip ? clip->get_playtime() : producer.get_playtime();
    if (descriptor.name == "colorRange") {
        bool full = !qstrcmp(producer.get("meta.media.color_range"), "full");
        const int selectedVideo = producer.get_int(kVideoIndexProperty);
        int videoIndex = 0;
        for (int i = 0; i < producer.get_int("meta.media.nb_streams"); ++i) {
            const QString type = QString::fromUtf8(producer.get(
                QStringLiteral("meta.media.%1.stream.type").arg(i).toUtf8().constData()));
            if (type != "video")
                continue;
            if (videoIndex == selectedVideo) {
                const QString pixfmt = QString::fromUtf8(producer.get(
                    QStringLiteral("meta.media.%1.codec.pix_fmt").arg(i).toUtf8().constData()));
                if (pixfmt.startsWith("yuvj") || pixfmt.contains("gbr") || pixfmt.contains("rgb"))
                    full = true;
                break;
            }
            ++videoIndex;
        }
        if (producer.property_exists("color_range"))
            full = producer.get_int("color_range") == 2;
        else if (producer.property_exists("force_full_range"))
            full = producer.get_int("force_full_range") != 0;
        return full ? QStringLiteral("full") : QStringLiteral("video");
    }
    if (descriptor.name == "rotation" && !producer.property_exists("rotate")) {
        const int selectedVideo = producer.get_int(kVideoIndexProperty);
        int videoIndex = 0;
        for (int i = 0; i < producer.get_int("meta.media.nb_streams"); ++i) {
            const QString type = QString::fromUtf8(producer.get(
                QStringLiteral("meta.media.%1.stream.type").arg(i).toUtf8().constData()));
            if (type != "video")
                continue;
            if (videoIndex == selectedVideo)
                return producer.get_int(
                    QStringLiteral("meta.media.%1.codec.rotate").arg(i).toUtf8().constData());
            ++videoIndex;
        }
        return 0;
    }
    if (descriptor.name == "scanMode" && !producer.property_exists("force_progressive"))
        return producer.get_int("meta.media.progressive");
    if (descriptor.name == "fieldOrder" && !producer.property_exists("force_tff"))
        return producer.get_int("meta.media.top_field_first");
    if (descriptor.type == "boolean")
        return producer.property_exists(descriptor.key.toUtf8().constData())
                   ? producer.get_int(descriptor.key.toUtf8().constData()) != 0
                   : descriptor.defaultValue;
    if (descriptor.type == "integer")
        return producer.property_exists(descriptor.key.toUtf8().constData())
                   ? producer.get_int(descriptor.key.toUtf8().constData())
                   : descriptor.defaultValue;
    if (descriptor.type == "number")
        return producer.property_exists(descriptor.key.toUtf8().constData())
                   ? producer.get_double(descriptor.key.toUtf8().constData())
                   : descriptor.defaultValue;
    return producer.property_exists(descriptor.key.toUtf8().constData())
               ? QString::fromUtf8(producer.get(descriptor.key.toUtf8().constData()))
               : descriptor.defaultValue;
}

bool setPropertyValue(Mlt::Producer &producer,
                      const ProducerProperty &descriptor,
                      const QVariant &value,
                      QString &errorMessage)
{
    if (descriptor.semantic) {
        if (descriptor.name == "duration") {
            bool ok = false;
            const int frames = value.toInt(&ok);
            if (!ok || frames < 1) {
                errorMessage = QCoreApplication::translate("ApiClip",
                                                           "duration must be a positive integer.");
                return false;
            }
            if (producer.get_in() > std::numeric_limits<int>::max() - frames) {
                errorMessage = QCoreApplication::translate("ApiClip",
                                                           "The resulting duration is too large.");
                return false;
            }
            producer.set("length",
                         producer.frames_to_time(producer.get_in() + frames, mlt_time_clock));
            producer.set_in_and_out(producer.get_in(), producer.get_in() + frames - 1);
            return true;
        }
        errorMessage = QCoreApplication::translate("ApiClip",
                                                   "Use the dedicated option for property \"%1\".")
                           .arg(descriptor.name);
        return false;
    }
    if (descriptor.name == "colorRange")
        return producer.set("color_range", value.toString() == "full" ? 2 : 1) == 0;
    if (descriptor.type == "boolean")
        return producer.set(descriptor.key.toUtf8().constData(), value.toBool() ? 1 : 0) == 0;
    if (descriptor.type == "integer")
        return producer.set(descriptor.key.toUtf8().constData(), value.toInt()) == 0;
    if (descriptor.type == "number")
        return producer.set(descriptor.key.toUtf8().constData(), value.toDouble()) == 0;
    return producer.set_string(descriptor.key.toUtf8().constData(),
                               value.toString().toUtf8().constData())
           == 0;
}

bool validPropertyValue(const ProducerProperty &descriptor,
                        const QVariant &value,
                        QString &errorMessage)
{
    bool matches = false;
    if (descriptor.type == "boolean")
        matches = value.typeId() == QMetaType::Bool;
    else if (descriptor.type == "integer") {
        bool ok = false;
        const double number = value.toDouble(&ok);
        matches = ok && std::trunc(number) == number;
    } else if (descriptor.type == "number") {
        bool ok = false;
        const double number = value.toDouble(&ok);
        matches = ok && std::isfinite(number);
    } else
        matches = value.typeId() == QMetaType::QString;
    if (!matches) {
        errorMessage = QCoreApplication::translate("ApiClip", "Property \"%1\" must be of type %2.")
                           .arg(descriptor.name, descriptor.type);
        return false;
    }
    const double number = value.toDouble();
    if ((!descriptor.minimum.isNull() && number < descriptor.minimum.toDouble())
        || (!descriptor.maximum.isNull() && number > descriptor.maximum.toDouble())) {
        errorMessage = QCoreApplication::translate("ApiClip", "Property \"%1\" is out of range.")
                           .arg(descriptor.name);
        return false;
    }
    if (!descriptor.values.isEmpty() && !descriptor.values.contains(value)) {
        errorMessage = QCoreApplication::translate("ApiClip",
                                                   "Property \"%1\" does not accept that value.")
                           .arg(descriptor.name);
        return false;
    }
    return true;
}

} // namespace

QString clipId(Mlt::ClipInfo &info)
{
    if (info.cut && info.cut->is_blank())
        return MLT.ensureHasUuid(*info.cut).toString(QUuid::WithoutBraces);
    if (info.producer && info.producer->is_valid())
        return producerId(*info.producer);
    return QString();
}

QString producerId(Mlt::Producer &producer)
{
    return MLT.ensureHasUuid(producer).toString(QUuid::WithoutBraces);
}

std::unique_ptr<Mlt::Producer> prepareMedia(const QVariantMap &options,
                                            QString &errorCode,
                                            QString &errorMessage)
{
    auto fail = [&](const QString &code, const QString &message) {
        errorCode = code;
        errorMessage = message;
        return std::unique_ptr<Mlt::Producer>();
    };
    auto tr = [](const char *text) { return QCoreApplication::translate("ApiMedia", text); };
    if (options.contains("resource") == options.contains("playlistClipId"))
        return fail(ErrorCode::InvalidArgument, tr("Give exactly one resource or playlistClipId."));
    std::unique_ptr<Mlt::Producer> producer;
    if (options.contains("playlistClipId")) {
        auto playlist = MAIN.playlistDock()->model()->playlist();
        const int index = playlistClipIndex(options.value("playlistClipId").toString());
        if (!playlist || index < 0 || index >= playlist->count())
            return fail(ErrorCode::NotFound,
                        tr("Playlist clip %1 does not exist.")
                            .arg(options.value("playlistClipId").toString()));
        std::unique_ptr<Mlt::ClipInfo> info(playlist->clip_info(index));
        if (!info || !info->producer || !info->producer->is_valid())
            return fail(ErrorCode::Unavailable, tr("The playlist item cannot be read."));
        producer = std::make_unique<Mlt::Producer>(MLT.profile(),
                                                   "xml-string",
                                                   MLT.XML(info->producer).toUtf8().constData());
        if (producer->is_valid())
            producer->set_in_and_out(info->frame_in, info->frame_out);
    } else {
        const QString resource = options.value("resource").toString();
        const QString service = resource.section(':', 0, 0);
        const bool virtualResource = service == "color" || service == "tone"
                                     || service == "blipflash" || service == "noise"
                                     || service == "count" || service.startsWith("frei0r.");
        const QFileInfo file(resource);
        if (!virtualResource && (!file.exists() || !file.isFile() || !file.isReadable()))
            return fail(ErrorCode::NotFound,
                        tr("Media file does not exist or is not readable: %1.").arg(file.filePath()));
        const QString path = virtualResource ? resource : file.absoluteFilePath();
        if (!virtualResource && MAIN.isSourceClipMyProject(path, false))
            return fail(ErrorCode::InvalidArgument,
                        tr("The open project cannot be added to itself."));
        if (!virtualResource && MLT.checkFile(path))
            return fail(ErrorCode::Unavailable, tr("Shotcut cannot open media file: %1.").arg(path));
        Mlt::Producer source = !virtualResource
                                       && (file.suffix().compare("mlt", Qt::CaseInsensitive) == 0
                                           || file.suffix().compare("xml", Qt::CaseInsensitive) == 0)
                                   ? Util::openMltVirtualClip(path)
                                   : Mlt::Producer(MLT.profile(), path.toUtf8().constData());
        if (!source.is_valid())
            return fail(ErrorCode::Unavailable,
                        virtualResource ? tr("Shotcut cannot create producer: %1.").arg(path)
                                        : tr("Shotcut cannot open media file: %1.").arg(path));
        if (virtualResource)
            MLT.setDurationFromDefault(&source);
        producer.reset(MLT.setupNewProducer(&source));
    }
    if (!producer || !producer->is_valid()
        || (MLT.isLiveProducer(producer.get()) && !producer->get_int(kShotcutVirtualClip)))
        return fail(ErrorCode::Unavailable, tr("The media must have a finite duration."));
    const int in = options.value("in", producer->get_in()).toInt();
    const int out = options.value("out", producer->get_out()).toInt();
    if (in < 0 || out < in || out >= producer->get_length())
        return fail(ErrorCode::InvalidArgument,
                    tr("Use source frames 0 <= in <= out < %1.").arg(producer->get_length()));
    producer->set_in_and_out(in, out);
    producer->set(kShotcutSkipConvertProperty, 1);
    const auto uuid = QUuid::createUuid();
    MLT.setUuid(*producer, uuid);
    MLT.setUuid(producer->parent(), uuid);
    ProxyManager::generateIfNotExists(*producer);
    return producer;
}

QVariantMap producerSnapshot(Mlt::Producer *producer)
{
    QVariantMap result;
    if (!producer || !producer->is_valid())
        return result;

    Mlt::Producer named(producer->is_cut() ? producer->parent() : Mlt::Producer(*producer));
    if (!named.is_valid())
        return result;
    result["id"] = producerId(named);
    result["name"] = Util::clipDisplayName(&named);
    result["service"] = QString::fromUtf8(named.get("mlt_service"));
    result["resource"] = QString::fromUtf8(named.get("resource"));
    result["comment"] = QString::fromUtf8(named.get(kCommentProperty));
    result["isProxy"] = named.get_int(kIsProxyProperty) != 0;
    result["in"] = producer->get_in();
    result["out"] = producer->get_out();
    result["duration"] = producer->get_playtime();
    result["length"] = producer->get_length();
    result["speed"] = Util::GetSpeedFromProducer(&named);
    return result;
}

int playlistClipIndex(const QString &id)
{
    const QUuid uuid = QUuid::fromString(id);
    if (uuid.isNull())
        return -1;
    auto playlist = MAIN.playlistDock()->model()->playlist();
    if (!playlist)
        return -1;
    for (int index = 0; index < playlist->count(); ++index) {
        std::unique_ptr<Mlt::ClipInfo> info(playlist->clip_info(index));
        if (info && info->producer) {
            Mlt::Producer named(info->producer->is_cut() ? info->producer->parent()
                                                         : Mlt::Producer(*info->producer));
            if (producerId(named) == id)
                return index;
        }
    }
    return -1;
}

QVariantMap producerProperties(Mlt::Producer *producer)
{
    QVariantMap result;
    if (!producer || !producer->is_valid())
        return result;
    Mlt::Producer value = effectiveProducer(*producer);
    for (const auto &descriptor : descriptors(value)) {
        const QVariant current = readProperty(value, descriptor, producer);
        QVariantMap property{{"type", descriptor.type},
                             {"value", current},
                             {"default", descriptor.defaultValue},
                             {"isDefault", current == descriptor.defaultValue},
                             {"semantic", descriptor.semantic},
                             {"changesDuration", descriptor.changesDuration},
                             {"option", descriptor.option}};
        if (!descriptor.minimum.isNull())
            property["minimum"] = descriptor.minimum;
        if (!descriptor.maximum.isNull())
            property["maximum"] = descriptor.maximum;
        if (!descriptor.values.isEmpty())
            property["allowedValues"] = descriptor.values;
        result.insert(descriptor.name, property);
    }
    return result;
}

bool applyProducerProperties(Mlt::Producer &producer,
                             const QVariantMap &properties,
                             QString &errorMessage)
{
    Mlt::Producer source = effectiveProducer(producer);
    const auto supported = descriptors(source);
    for (auto it = properties.cbegin(); it != properties.cend(); ++it) {
        const auto *descriptor = findDescriptor(supported, it.key());
        if (!descriptor || (descriptor->semantic && descriptor->option != "properties")) {
            errorMessage = QCoreApplication::translate("ApiClip",
                                                       "Property \"%1\" is not supported.")
                               .arg(it.key());
            return false;
        }
        if (!validPropertyValue(*descriptor, it.value(), errorMessage))
            return false;
        Mlt::Producer &target = descriptor->name == "duration" ? producer : source;
        if (!setPropertyValue(target, *descriptor, it.value(), errorMessage)) {
            errorMessage = QCoreApplication::translate("ApiClip",
                                                       "Property \"%1\" could not be set.")
                               .arg(it.key());
            return false;
        }
        if (readProperty(source, *descriptor, &producer) != it.value()) {
            errorMessage
                = QCoreApplication::translate("ApiClip",
                                              "Property \"%1\" did not accept the requested value.")
                      .arg(it.key());
            return false;
        }
    }
    return true;
}

std::unique_ptr<Mlt::Producer> changeProducerSpeed(Mlt::Producer &producer,
                                                   double speed,
                                                   QString &errorMessage)
{
    if (!std::isfinite(speed) || speed < 0.0025 || speed > 50.0) {
        errorMessage
            = QCoreApplication::translate("ApiClip",
                                          "Speed must be a finite number between 0.0025 and 50.");
        return {};
    }
    Mlt::Producer source(producer.is_cut() ? producer.parent() : Mlt::Producer(producer));
    const QString service = QString::fromUtf8(source.get("mlt_service"));
    const QString shotcutProducer = QString::fromUtf8(source.get(kShotcutProducerProperty));
    if (service != "timewarp" && !service.startsWith("avformat") && shotcutProducer != "avformat") {
        errorMessage = QCoreApplication::translate("ApiClip",
                                                   "Speed is not supported by this producer type.");
        return {};
    }
    const double oldSpeed = Util::GetSpeedFromProducer(&source);
    if (qAbs(oldSpeed - speed) < 0.000001)
        return std::make_unique<Mlt::Producer>(MLT.profile(),
                                               "xml-string",
                                               MLT.XML(&producer).toUtf8().constData());

    const QString filename = Util::GetFilenameFromProducer(&source, false);
    std::unique_ptr<Mlt::Producer> result;
    if (qAbs(speed - 1.0) < 0.000001) {
        result = std::make_unique<Mlt::Chain>(MLT.profile(), filename.toUtf8().constData());
    } else {
        Mlt::Properties temp;
        temp.set("speed", speed);
        const QString resource
            = QStringLiteral("timewarp:%1:%2").arg(QString::fromUtf8(temp.get("speed")), filename);
        result = std::make_unique<Mlt::Producer>(MLT.profile(), resource.toUtf8().constData());
        if (result->is_valid())
            result->set(kShotcutProducerProperty, "avformat");
    }
    if (!result || !result->is_valid()) {
        errorMessage = QCoreApplication::translate(
            "ApiClip", "The producer could not be recreated at the requested speed.");
        return {};
    }
    Util::passProducerProperties(&source, result.get());
    result->pass_list(source, kShotcutBinsProperty);
    Util::updateCaption(result.get());
    Mlt::Controller::copyFilters(source, *result, false, MLT.FILTER_INDEX_ALL);

    const double ratio = oldSpeed / speed;
    if (producer.get_length() * ratio > std::numeric_limits<int>::max()) {
        errorMessage
            = QCoreApplication::translate("ApiClip",
                                          "The requested speed produces a clip that is too long.");
        return {};
    }
    const int length = qRound(producer.get_length() * ratio);
    const int in = qMin(qRound(producer.get_in() * ratio), length - 1);
    const int out = qMin(qRound(producer.get_out() * ratio), length - 1);
    result->set("length", result->frames_to_time(length, mlt_time_clock));
    result->set_in_and_out(in, out);
    for (int i = 0; i < result->filter_count(); ++i) {
        std::unique_ptr<Mlt::Filter> filter(result->filter(i));
        if (!filter || !filter->is_valid())
            continue;
        const int filterIn = qRound(filter->get_in() * ratio);
        const int filterOut = qMin(qRound(filter->get_out() * ratio), length - 1);
        filter->set_in_and_out(filterIn, filterOut);
        for (const char *property : {kShotcutAnimInProperty, kShotcutAnimOutProperty}) {
            if (filter->property_exists(property))
                filter->set(property, qRound(filter->get_int(property) * ratio));
        }
        for (int p = 0; p < filter->count(); ++p) {
            MltPropertiesLocker locker(*filter);
            Mlt::Animation animation = filter->get_animation(filter->get_name(p));
            if (animation.is_valid())
                animation.set_length(filter->get_length());
        }
    }
    Mlt::Producer identity(producer.is_cut() ? producer.parent() : Mlt::Producer(producer));
    const auto uuid = MLT.ensureHasUuid(identity);
    MLT.setUuid(*result, uuid);
    MLT.setUuid(result->parent(), uuid);
    return result;
}

} // namespace Api
} // namespace Shotcut
