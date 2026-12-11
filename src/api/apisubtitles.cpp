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

#include "api/apisubtitles.h"

#include "api/transaction.h"
#include "commands/subtitlecommands.h"
#include "docks/timelinedock.h"
#include "mainwindow.h"
#include "models/subtitlesmodel.h"
#include "models/subtitlesselectionmodel.h"

#include <QSet>

namespace Shotcut {
namespace Api {

namespace {

QString formatMilliseconds(qint64 milliseconds)
{
    const qint64 ms = milliseconds % 1000;
    const qint64 seconds = milliseconds / 1000;
    return QStringLiteral("%1:%2:%3.%4")
        .arg(seconds / 3600, 2, 10, QLatin1Char('0'))
        .arg((seconds / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(seconds % 60, 2, 10, QLatin1Char('0'))
        .arg(ms, 3, 10, QLatin1Char('0'));
}

} // namespace

ApiSubtitles::ApiSubtitles(QObject *parent)
    : ApiObject(parent)
{
    auto model = this->model();
    connect(model, &SubtitlesModel::modified, this, &ApiSubtitles::changed);
    connect(model, &SubtitlesModel::tracksChanged, this, &ApiSubtitles::changed);
}

SubtitlesModel *ApiSubtitles::model() const
{
    return MAIN.timelineDock()->subtitlesModel();
}

SubtitlesSelectionModel *ApiSubtitles::selectionModel() const
{
    return MAIN.timelineDock()->subtitlesSelectionModel();
}

QVariantList ApiSubtitles::tracks() const
{
    QVariantList result;
    for (int index = 0; index < model()->trackCount(); ++index)
        result.append(trackSnapshot(index));
    return result;
}

QVariantList ApiSubtitles::items(const QVariantMap &options) const
{
    QVariantList result;
    if (!checkOptions("items", options))
        return result;
    const bool selectedOnly = options.value("selectedOnly", false).toBool();
    int onlyTrack = -1;
    if (options.contains("trackIndex")) {
        onlyTrack = options.value("trackIndex").toInt();
        if (!checkTrackIndex(onlyTrack))
            return result;
    }
    const int selectedTrack = selectionModel()->selectedTrack();
    QSet<int> selected;
    if (selectedOnly)
        for (const auto &value : selectionModel()->selectedItems())
            selected.insert(value.toInt());
    for (int track = 0; track < model()->trackCount(); ++track) {
        if (onlyTrack >= 0 && track != onlyTrack)
            continue;
        for (int item = 0; item < model()->itemCount(track); ++item) {
            if (selectedOnly && (track != selectedTrack || !selected.contains(item)))
                continue;
            result.append(itemSnapshot(track, item));
        }
    }
    return result;
}

QVariantList ApiSubtitles::selection() const
{
    return items({{"selectedOnly", true}});
}

QVariant ApiSubtitles::addTrack(const QVariantMap &options)
{
    ApiCallGuard guard;
    if (!model()->isValid())
        return fail(ErrorCode::Unavailable, tr("There is no project timeline."));
    if (!checkOptions("addTrack", options))
        return {};
    const QString name = options.value("name").toString().trimmed();
    if (name.isEmpty())
        return fail(ErrorCode::InvalidArgument, tr("Track name cannot be empty."));
    if (model()->getTrackIndex(name) >= 0)
        return fail(ErrorCode::InvalidArgument,
                    tr("A subtitle track named %1 already exists.").arg(name));
    SubtitlesModel::SubtitleTrack track;
    track.name = name;
    track.lang = options.value("language").toString();
    Transaction::singleton().touch(tr("Add subtitle track"));
    model()->addTrack(track);
    return trackSnapshot(model()->trackCount() - 1);
}

QVariant ApiSubtitles::updateTrack(int trackIndex, const QVariantMap &options)
{
    ApiCallGuard guard;
    if (!checkOptions("updateTrack", options))
        return {};
    if (options.isEmpty())
        return fail(ErrorCode::InvalidArgument, tr("Nothing to change."));
    if (!checkTrackIndex(trackIndex))
        return {};
    auto track = model()->getTrack(trackIndex);
    if (options.contains("name")) {
        const QString name = options.value("name").toString().trimmed();
        if (name.isEmpty())
            return fail(ErrorCode::InvalidArgument, tr("Track name cannot be empty."));
        const int duplicate = model()->getTrackIndex(name);
        if (duplicate >= 0 && duplicate != trackIndex)
            return fail(ErrorCode::InvalidArgument,
                        tr("A subtitle track named %1 already exists.").arg(name));
        track.name = name;
    }
    if (options.contains("language"))
        track.lang = options.value("language").toString();
    Transaction::singleton().touch(tr("Update subtitle track"));
    model()->editTrack(trackIndex, track);
    return trackSnapshot(trackIndex);
}

QVariant ApiSubtitles::removeTrack(int trackIndex)
{
    ApiCallGuard guard;
    if (!checkTrackIndex(trackIndex))
        return {};
    const auto result = trackSnapshot(trackIndex);
    Transaction::singleton().touch(tr("Remove subtitle track"));
    MAIN.undoStack()->push(new Subtitles::RemoveTrackCommand(*model(), trackIndex));
    return result;
}

QVariant ApiSubtitles::add(const QVariantMap &options)
{
    ApiCallGuard guard;
    if (!model()->isValid())
        return fail(ErrorCode::Unavailable, tr("There is no project timeline."));
    if (!checkOptions("add", options))
        return {};
    const int trackIndex = options.value("trackIndex").toInt();
    if (!checkTrackIndex(trackIndex))
        return {};
    const qint64 start = options.value("startMs").toLongLong();
    const qint64 end = options.value("endMs").toLongLong();
    if (start < 0 || end <= start || end > model()->maxTime())
        return fail(ErrorCode::InvalidArgument,
                    tr("Use subtitle times 0 <= startMs < endMs <= %1 milliseconds.")
                        .arg(model()->maxTime()));
    for (int index = 0; index < model()->itemCount(trackIndex); ++index) {
        const auto existing = model()->getItem(trackIndex, index);
        if (start < existing.end && end > existing.start)
            return fail(ErrorCode::InvalidArgument, tr("Subtitle range overlaps an existing item."));
    }
    Subtitles::SubtitleItem item{start, end, options.value("text").toString().toStdString()};
    Transaction::singleton().touch(tr("Add subtitle"));
    model()->appendItem(trackIndex, item);
    for (int index = 0; index < model()->itemCount(trackIndex); ++index) {
        const auto inserted = model()->getItem(trackIndex, index);
        if (inserted.start == start && inserted.end == end && inserted.text == item.text)
            return itemSnapshot(trackIndex, index);
    }
    return fail(ErrorCode::Unavailable, tr("The subtitle could not be added."));
}

QVariant ApiSubtitles::update(int trackIndex, int itemIndex, const QVariantMap &options)
{
    ApiCallGuard guard;
    if (!checkOptions("update", options))
        return {};
    if (options.isEmpty())
        return fail(ErrorCode::InvalidArgument, tr("Nothing to change."));
    if (!checkItemIndex(trackIndex, itemIndex))
        return {};
    const auto before = model()->getItem(trackIndex, itemIndex);
    const qint64 start = options.value("startMs", qint64(before.start)).toLongLong();
    const qint64 end = options.value("endMs", qint64(before.end)).toLongLong();
    if (start < 0 || end <= start || end > model()->maxTime())
        return fail(ErrorCode::InvalidArgument,
                    tr("Use subtitle times 0 <= startMs < endMs <= %1 milliseconds.")
                        .arg(model()->maxTime()));
    for (int index = 0; index < model()->itemCount(trackIndex); ++index) {
        if (index == itemIndex)
            continue;
        const auto other = model()->getItem(trackIndex, index);
        if (start < other.end && end > other.start)
            return fail(ErrorCode::InvalidArgument, tr("Subtitle range overlaps an existing item."));
    }
    Transaction::singleton().touch(tr("Update subtitle"));
    if (start != before.start || end != before.end) {
        auto changed = before;
        changed.start = start;
        changed.end = end;
        MAIN.undoStack()->push(
            new Subtitles::RemoveSubtitlesCommand(*model(),
                                                  trackIndex,
                                                  QList<Subtitles::SubtitleItem>{before}));
        MAIN.undoStack()->push(
            new Subtitles::OverwriteSubtitlesCommand(*model(),
                                                     trackIndex,
                                                     QList<Subtitles::SubtitleItem>{changed}));
        itemIndex = -1;
        for (int index = 0; index < model()->itemCount(trackIndex); ++index) {
            const auto &candidate = model()->getItem(trackIndex, index);
            if (candidate.start == start && candidate.end == end && candidate.text == before.text) {
                itemIndex = index;
                break;
            }
        }
        if (itemIndex < 0)
            return fail(ErrorCode::Unavailable, tr("The subtitle moved unexpectedly."));
    }
    if (options.contains("text"))
        model()->setText(trackIndex, itemIndex, options.value("text").toString());
    return itemSnapshot(trackIndex, itemIndex);
}

QVariant ApiSubtitles::remove(int trackIndex, int itemIndex)
{
    ApiCallGuard guard;
    if (!checkItemIndex(trackIndex, itemIndex))
        return {};
    const auto result = itemSnapshot(trackIndex, itemIndex);
    Transaction::singleton().touch(tr("Remove subtitle"));
    model()->removeItems(trackIndex, itemIndex, itemIndex);
    return result;
}

bool ApiSubtitles::checkTrackIndex(int trackIndex) const
{
    if (trackIndex < 0 || trackIndex >= model()->trackCount()) {
        fail(ErrorCode::NotFound, tr("Subtitle track index %1 is out of range.").arg(trackIndex));
        return false;
    }
    return true;
}

bool ApiSubtitles::checkItemIndex(int trackIndex, int itemIndex) const
{
    if (!checkTrackIndex(trackIndex))
        return false;
    if (itemIndex < 0 || itemIndex >= model()->itemCount(trackIndex)) {
        fail(ErrorCode::NotFound,
             tr("Subtitle item index %1 on track %2 is out of range.")
                 .arg(itemIndex)
                 .arg(trackIndex));
        return false;
    }
    return true;
}

QVariantMap ApiSubtitles::trackSnapshot(int trackIndex) const
{
    const auto track = model()->getTrack(trackIndex);
    return {{"index", trackIndex},
            {"name", track.name},
            {"language", track.lang},
            {"itemCount", model()->itemCount(trackIndex)}};
}

QVariantMap ApiSubtitles::itemSnapshot(int trackIndex, int itemIndex) const
{
    const auto item = model()->getItem(trackIndex, itemIndex);
    return {{"trackIndex", trackIndex},
            {"index", itemIndex},
            {"startMs", qint64(item.start)},
            {"endMs", qint64(item.end)},
            {"durationMs", qint64(item.end - item.start)},
            {"startTime", formatMilliseconds(item.start)},
            {"endTime", formatMilliseconds(item.end)},
            {"durationTime", formatMilliseconds(item.end - item.start)},
            {"text", QString::fromStdString(item.text)}};
}

} // namespace Api
} // namespace Shotcut
