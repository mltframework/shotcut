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

#include "api/apiutil.h"

#include "api/apiobject.h"
#include "docks/playlistdock.h"
#include "mainwindow.h"
#include "mltcontroller.h"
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
        const QFileInfo file(options.value("resource").toString());
        if (!file.exists() || !file.isFile() || !file.isReadable())
            return fail(ErrorCode::NotFound,
                        tr("Media file does not exist or is not readable: %1.").arg(file.filePath()));
        const QString path = file.absoluteFilePath();
        if (MAIN.isSourceClipMyProject(path, false))
            return fail(ErrorCode::InvalidArgument,
                        tr("The open project cannot be added to itself."));
        if (MLT.checkFile(path))
            return fail(ErrorCode::Unavailable, tr("Shotcut cannot open media file: %1.").arg(path));
        Mlt::Producer source = file.suffix().compare("mlt", Qt::CaseInsensitive) == 0
                                       || file.suffix().compare("xml", Qt::CaseInsensitive) == 0
                                   ? Util::openMltVirtualClip(path)
                                   : Mlt::Producer(MLT.profile(), path.toUtf8().constData());
        if (!source.is_valid())
            return fail(ErrorCode::Unavailable, tr("Shotcut cannot open media file: %1.").arg(path));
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
    Mlt::Producer value(producer->is_cut() ? producer->parent() : Mlt::Producer(*producer));
    for (int i = 0; i < value.count(); ++i) {
        const QString name = QString::fromUtf8(value.get_name(i));
        if (name.isEmpty() || name.startsWith('_') || name.startsWith("meta.") || name == "id"
            || name == "in" || name == "out" || name == "length" || name == "disable"
            || value.get_data(name.toUtf8().constData()))
            continue;
        if (const char *text = value.get(name.toUtf8().constData()))
            result.insert(name, QString::fromUtf8(text));
    }
    return result;
}

bool applyProducerProperties(Mlt::Producer &producer,
                             const QVariantMap &properties,
                             QString &errorMessage)
{
    Mlt::Producer target(producer.is_cut() ? producer.parent() : Mlt::Producer(producer));
    const auto supported = producerProperties(&producer);
    for (auto it = properties.cbegin(); it != properties.cend(); ++it) {
        if (!supported.contains(it.key())) {
            errorMessage
                = QCoreApplication::translate("ApiClip",
                                              "Property \"%1\" is not present on this clip.")
                      .arg(it.key());
            return false;
        }
        QString value;
        if (it.value().typeId() == QMetaType::Bool)
            value = it.value().toBool() ? QStringLiteral("1") : QStringLiteral("0");
        else
            value = it.value().toString();
        if (target.set_string(it.key().toUtf8().constData(), value.toUtf8().constData()) != 0) {
            errorMessage = QCoreApplication::translate("ApiClip",
                                                       "Property \"%1\" could not be set.")
                               .arg(it.key());
            return false;
        }
        if (QString::fromUtf8(target.get(it.key().toUtf8().constData())) != value) {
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
