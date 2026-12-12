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

#include "api/apiplaylist.h"

#include "api/apiutil.h"
#include "api/transaction.h"
#include "commands/playlistcommands.h"
#include "docks/playlistdock.h"
#include "mainwindow.h"
#include "mltcontroller.h"
#include "models/playlistmodel.h"
#include "shotcut_mlt_properties.h"

#include <Mlt.h>
#include <QUndoStack>
#include <QUuid>

#include <memory>

namespace Shotcut {
namespace Api {

ApiPlaylist::ApiPlaylist(QObject *parent)
    : ApiObject(parent)
{
    auto dock = MAIN.playlistDock();
    auto m = dock->model();
    connect(m, &PlaylistModel::created, this, &ApiPlaylist::changed);
    connect(m, &PlaylistModel::cleared, this, &ApiPlaylist::changed);
    connect(m, &PlaylistModel::closed, this, &ApiPlaylist::changed);
    connect(m, &PlaylistModel::loaded, this, &ApiPlaylist::changed);
    connect(m, &PlaylistModel::modified, this, &ApiPlaylist::changed);
    connect(m, &QAbstractItemModel::rowsInserted, this, &ApiPlaylist::changed);
    connect(m, &QAbstractItemModel::rowsRemoved, this, &ApiPlaylist::changed);
    connect(m, &QAbstractItemModel::rowsMoved, this, &ApiPlaylist::changed);
    connect(m, &QAbstractItemModel::modelReset, this, &ApiPlaylist::changed);
    connect(dock, &PlaylistDock::selectionChanged, this, &ApiPlaylist::selectionChanged);
}

PlaylistModel *ApiPlaylist::model() const
{
    return MAIN.playlistDock()->model();
}

int ApiPlaylist::count() const
{
    auto playlist = model()->playlist();
    return playlist && playlist->is_valid() ? playlist->count() : 0;
}

QVariantList ApiPlaylist::clips(const QVariantMap &options) const
{
    if (!checkOptions("clips", options))
        return {};
    if (options.value("selectedOnly", false).toBool())
        return selection();
    QVariantList result;
    const int n = count();
    for (int i = 0; i < n; ++i)
        result.append(clipSnapshot(i));
    return result;
}

QStringList ApiPlaylist::clipIds(const QVariantMap &options) const
{
    QStringList result;
    if (!checkOptions("clipIds", options))
        return result;
    const bool selectedOnly = options.value("selectedOnly", false).toBool();
    const auto snapshots = selectedOnly ? selection() : clips();
    for (const auto &snapshot : snapshots)
        result.append(snapshot.toMap().value("id").toString());
    return result;
}

QVariant ApiPlaylist::clip(const QString &clipId) const
{
    const int index = findClipIndex(clipId);
    if (index < 0)
        return QVariant();
    return clipSnapshot(index);
}

QVariantList ApiPlaylist::selection() const
{
    QVariantList result;
    for (const int index : MAIN.playlistDock()->selection()) {
        if (index >= 0 && index < count())
            result.append(clipSnapshot(index));
    }
    return result;
}

QVariant ApiPlaylist::setSelection(const QStringList &clipIds)
{
    QList<int> sourceIndexes;
    for (const auto &clipId : clipIds) {
        const int index = findClipIndex(clipId);
        if (index < 0)
            return QVariant();
        if (!sourceIndexes.contains(index))
            sourceIndexes.append(index);
    }
    if (!MAIN.playlistDock()->setSelection(sourceIndexes)) {
        return fail(ErrorCode::Unavailable,
                    tr("A requested playlist item is hidden by the current bin or search."));
    }
    return selection();
}

QVariant ApiPlaylist::addClip(const QVariantMap &options)
{
    ApiCallGuard callGuard;
    if (!checkOptions("addClip", options))
        return QVariant();
    const int index = options.value("index", count()).toInt();
    if (index < 0 || index > count())
        return fail(ErrorCode::InvalidArgument,
                    tr("Insert index must be between 0 and %1.").arg(count()));
    QString errorCode, errorMessage;
    auto producer = prepareMedia(options, errorCode, errorMessage);
    if (!producer)
        return fail(errorCode, errorMessage);
    const int in = producer->get_in();
    const int out = producer->get_out();
    const int before = count();
    Transaction::singleton().touch(tr("Add playlist item"));
    if (index == before)
        MAIN.undoStack()->push(new Playlist::AppendCommand(*model(), MLT.XML(producer.get())));
    else
        MAIN.undoStack()->push(
            new Playlist::InsertCommand(*model(), MLT.XML(producer.get()), index));
    const auto added = clipSnapshot(index);
    if (count() != before + 1 || added.value("in").toInt() != in
        || added.value("out").toInt() != out) {
        const QString error = tr(
            "The playlist item could not be added; the edits are rolled back.");
        Transaction::singleton().fail(error);
        return fail(ErrorCode::Unavailable, error);
    }
    return added;
}

QVariant ApiPlaylist::removeClip(const QString &clipId)
{
    ApiCallGuard callGuard;
    const int index = findClipIndex(clipId);
    if (index < 0)
        return QVariant();
    const auto removed = clipSnapshot(index);
    Transaction::singleton().touch();
    MAIN.undoStack()->push(new Playlist::RemoveCommand(*model(), index));
    return removed;
}

QVariant ApiPlaylist::moveClip(const QString &clipId, int toIndex)
{
    ApiCallGuard callGuard;
    const int index = findClipIndex(clipId);
    if (index < 0)
        return QVariant();
    if (toIndex < 0 || toIndex >= count())
        return fail(ErrorCode::InvalidArgument,
                    tr("Destination index must be between 0 and %1.").arg(count() - 1));
    if (index != toIndex) {
        Transaction::singleton().touch();
        MAIN.undoStack()->push(new Playlist::MoveCommand(*model(), index, toIndex));
    }
    return clipSnapshot(toIndex);
}

QVariant ApiPlaylist::trimClip(const QString &clipId, const QVariantMap &options)
{
    ApiCallGuard callGuard;
    if (!checkOptions("trimClip", options))
        return QVariant();
    const int index = findClipIndex(clipId);
    if (index < 0)
        return QVariant();
    if (options.isEmpty())
        return fail(ErrorCode::InvalidArgument, tr("Give an in frame, an out frame, or both."));
    const auto before = clipSnapshot(index);
    const int in = options.value("in", before.value("in")).toInt();
    const int out = options.value("out", before.value("out")).toInt();
    const int length = before.value("length").toInt();
    if (in < 0 || out < in || out >= length)
        return fail(ErrorCode::InvalidArgument,
                    tr("Use source frames 0 <= in <= out < %1.").arg(length));
    const int oldIn = before.value("in").toInt();
    const int oldOut = before.value("out").toInt();
    if (in == oldIn && out == oldOut)
        return before;
    Transaction::singleton().touch(tr("Trim playlist item"));
    if (in > oldOut && out != oldOut)
        MAIN.undoStack()->push(new Playlist::TrimClipOutCommand(*model(), index, out));
    if (in != oldIn)
        MAIN.undoStack()->push(new Playlist::TrimClipInCommand(*model(), index, in));
    if (in <= oldOut && out != oldOut)
        MAIN.undoStack()->push(new Playlist::TrimClipOutCommand(*model(), index, out));
    return clipSnapshot(index);
}

QVariant ApiPlaylist::properties(const QString &clipId) const
{
    const int index = findClipIndex(clipId);
    if (index < 0)
        return QVariant();
    std::unique_ptr<Mlt::ClipInfo> info(model()->playlist()->clip_info(index));
    if (!info || !info->producer)
        return fail(ErrorCode::Unavailable, tr("The playlist clip cannot be read."));
    return producerProperties(info->producer);
}

QVariant ApiPlaylist::updateClip(const QString &clipId, const QVariantMap &options)
{
    ApiCallGuard callGuard;
    if (!checkOptions("updateClip", options))
        return QVariant();
    if (options.isEmpty())
        return fail(ErrorCode::InvalidArgument, tr("Nothing to change."));
    int index;
    auto updated = updatedProducer(clipId, options, &index);
    if (!updated)
        return QVariant();
    std::unique_ptr<Mlt::ClipInfo> before(model()->playlist()->clip_info(index));
    if (before && before->producer && MLT.XML(before->producer) == MLT.XML(updated.get()))
        return clipSnapshot(index);
    Transaction::singleton().touch(tr("Update playlist clip"));
    MAIN.undoStack()->push(new Playlist::UpdateCommand(*model(), MLT.XML(updated.get()), index));
    const auto result = clipSnapshot(index);
    if (result.value("id").toString() != clipId
        || (options.contains("speed")
            && qAbs(result.value("speed").toDouble() - options.value("speed").toDouble())
                   > 0.000001)) {
        const QString error = tr(
            "The playlist clip could not be updated; the edit is rolled back.");
        Transaction::singleton().fail(error);
        return fail(ErrorCode::Unavailable, error);
    }
    return result;
}

std::unique_ptr<Mlt::Producer> ApiPlaylist::updatedProducer(const QString &clipId,
                                                            const QVariantMap &options,
                                                            int *index) const
{
    *index = findClipIndex(clipId);
    if (*index < 0)
        return {};
    std::unique_ptr<Mlt::ClipInfo> info(model()->playlist()->clip_info(*index));
    if (!info || !info->producer) {
        fail(ErrorCode::Unavailable, tr("The playlist clip cannot be read."));
        return {};
    }
    std::unique_ptr<Mlt::Producer> result
        = std::make_unique<Mlt::Producer>(MLT.profile(),
                                          "xml-string",
                                          MLT.XML(info->producer).toUtf8().constData());
    result->set_in_and_out(info->frame_in, info->frame_out);
    if (options.contains("speed")) {
        QString error;
        result = changeProducerSpeed(*result, options.value("speed").toDouble(), error);
        if (!result) {
            fail(ErrorCode::InvalidArgument, error);
            return {};
        }
    }
    if (options.contains("properties")) {
        QString error;
        if (!applyProducerProperties(*result, options.value("properties").toMap(), error)) {
            fail(ErrorCode::InvalidArgument, error);
            return {};
        }
    }
    return result;
}

int ApiPlaylist::findClipIndex(const QString &clipId) const
{
    if (QUuid::fromString(clipId).isNull()) {
        fail(ErrorCode::InvalidArgument, tr("Invalid clip id: %1").arg(clipId));
        return -1;
    }
    const int index = playlistClipIndex(clipId);
    if (index < 0) {
        fail(ErrorCode::NotFound, tr("Clip %1 is not in the playlist.").arg(clipId));
        return -1;
    }
    return index;
}

QVariantMap ApiPlaylist::clipSnapshot(int index) const
{
    QVariantMap result;
    std::unique_ptr<Mlt::ClipInfo> info(model()->playlist()->clip_info(index));
    if (!info || !info->producer || !info->producer->is_valid())
        return result;

    result = producerSnapshot(info->producer);
    result["index"] = index;
    result["in"] = info->frame_in;
    result["out"] = info->frame_out;
    result["duration"] = info->frame_count;
    result["bin"] = QString::fromUtf8(info->producer->get(kShotcutBinsProperty));
    switch (model()->data(model()->index(index, 0), PlaylistModel::FIELD_MEDIA_TYPE_ENUM).toInt()) {
    case PlaylistModel::Video:
        result["mediaType"] = QStringLiteral("video");
        break;
    case PlaylistModel::Image:
        result["mediaType"] = QStringLiteral("image");
        break;
    case PlaylistModel::Audio:
        result["mediaType"] = QStringLiteral("audio");
        break;
    default:
        result["mediaType"] = QStringLiteral("other");
        break;
    }
    return result;
}

} // namespace Api
} // namespace Shotcut
