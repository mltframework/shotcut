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

#ifndef SHOTCUT_API_APIPLAYLIST_H
#define SHOTCUT_API_APIPLAYLIST_H

#include "api/apiobject.h"

#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class PlaylistModel;

namespace Mlt {
class Producer;
}

namespace Shotcut {
namespace Api {

class ApiPlaylist : public ApiObject
{
    Q_OBJECT
    Q_CLASSINFO("doc", "The playlist (source bin) of media used by the project.")
    Q_CLASSINFO("doc.count", "Number of playlist items.")
    Q_PROPERTY(int count READ count NOTIFY changed)

public:
    explicit ApiPlaylist(QObject *parent = nullptr);

    int count() const;

    Q_CLASSINFO("mcp.clips", "read")
    Q_CLASSINFO("doc.clips",
                "Lists playlist items with index, name, resource, media type, bin, in, out, "
                "and duration in frames.")
    Q_CLASSINFO("arg.clips.selectedOnly",
                "boolean|Restrict to currently selected items. Defaults to false.")
    Q_INVOKABLE QVariantList clips(const QVariantMap &options = {}) const;

    Q_CLASSINFO("mcp.clipIds", "read")
    Q_CLASSINFO("doc.clipIds",
                "Returns playlist clip IDs in complete playlist order. With selectedOnly, only "
                "currently selected clips are returned.")
    Q_CLASSINFO("arg.clipIds.selectedOnly",
                "boolean|Only currently selected clips. Defaults to false.")
    Q_INVOKABLE QStringList clipIds(const QVariantMap &options = {}) const;

    Q_CLASSINFO("mcp.clip", "read")
    Q_CLASSINFO("doc.clip", "Returns one playlist clip by ID.")
    Q_CLASSINFO("arg.clip.clipId", "Clip id.")
    Q_INVOKABLE QVariant clip(const QString &clipId) const;

    Q_CLASSINFO("mcp.selection", "read")
    Q_CLASSINFO("doc.selection", "Lists the items selected in the playlist.")
    Q_INVOKABLE QVariantList selection() const;

    Q_CLASSINFO("mcp.setSelection", "action")
    Q_CLASSINFO("doc.setSelection",
                "Selects playlist items, replacing the selection, and returns the new selection. "
                "An empty list clears it. Items hidden by the current bin or search cannot be "
                "selected.")
    Q_CLASSINFO("arg.setSelection.clipIds", "Clip ids.")
    Q_INVOKABLE QVariant setSelection(const QStringList &clipIds);

    Q_CLASSINFO("mcp.addClip", "edit")
    Q_CLASSINFO("doc.addClip",
                "Adds a local media file or MLT virtual clip to the playlist and returns the "
                "item. Defaults to appending the full clip (images use Shotcut's default "
                "duration). Does not open the file in the player or change timeline clips. "
                "Proxy generation follows Shotcut settings and is not undone.")
    Q_CLASSINFO("arg.addClip.resource",
                "string!|Local file path or finite MLT producer resource such as color:#000000.")
    Q_CLASSINFO("arg.addClip.index", "integer|Insert before this index; defaults to count.")
    Q_CLASSINFO("arg.addClip.in", "integer|Inclusive source in frame; defaults to the file's in.")
    Q_CLASSINFO("arg.addClip.out", "integer|Inclusive source out frame; defaults to the file's out.")
    Q_INVOKABLE QVariant addClip(const QVariantMap &options);

    Q_CLASSINFO("mcp.removeClip", "edit")
    Q_CLASSINFO("doc.removeClip",
                "Removes a playlist item and returns what it was. Does not remove timeline "
                "clips or delete media files. Later playlist indexes shift down.")
    Q_CLASSINFO("arg.removeClip.clipId", "Clip id.")
    Q_INVOKABLE QVariant removeClip(const QString &clipId);

    Q_CLASSINFO("mcp.moveClip", "edit")
    Q_CLASSINFO("doc.moveClip",
                "Reorders a playlist item and returns it at its new index. Both indexes refer "
                "to the complete playlist, not the currently displayed bin.")
    Q_CLASSINFO("arg.moveClip.clipId", "Clip id.")
    Q_CLASSINFO("arg.moveClip.toIndex", "Final playlist index, between 0 and count minus 1.")
    Q_INVOKABLE QVariant moveClip(const QString &clipId, int toIndex);

    Q_CLASSINFO("mcp.trimClip", "edit")
    Q_CLASSINFO("doc.trimClip",
                "Sets inclusive source in/out frames on a playlist item and returns it. "
                "Omitted ends stay unchanged. Does not trim timeline instances.")
    Q_CLASSINFO("arg.trimClip.clipId", "Clip id.")
    Q_CLASSINFO("arg.trimClip.in", "integer|New inclusive source in frame.")
    Q_CLASSINFO("arg.trimClip.out", "integer|New inclusive source out frame.")
    Q_INVOKABLE QVariant trimClip(const QString &clipId, const QVariantMap &options);

    Q_CLASSINFO("mcp.properties", "read")
    Q_CLASSINFO("doc.properties",
                "Lists producer properties supported by Shotcut for a playlist clip, including "
                "current/default values, types, allowed ranges, and the update option to use.")
    Q_CLASSINFO("arg.properties.clipId", "Clip id.")
    Q_INVOKABLE QVariant properties(const QString &clipId) const;

    Q_CLASSINFO("mcp.updateClip", "edit")
    Q_CLASSINFO("doc.updateClip",
                "Changes Shotcut-supported producer properties or clip speed and returns the "
                "clip. Query properties(clipId) to see the capability descriptors for that clip.")
    Q_CLASSINFO("arg.updateClip.clipId", "Clip id.")
    Q_CLASSINFO("arg.updateClip.properties", "object|Supported producer properties to set.")
    Q_CLASSINFO("arg.updateClip.speed", "number|Playback speed, between 0.0025 and 50.")
    Q_INVOKABLE QVariant updateClip(const QString &clipId, const QVariantMap &options);

signals:
    void changed();
    void selectionChanged();

private:
    PlaylistModel *model() const;
    QVariantMap clipSnapshot(int index) const;
    int findClipIndex(const QString &clipId) const;
    std::unique_ptr<Mlt::Producer> updatedProducer(const QString &clipId,
                                                   const QVariantMap &options,
                                                   int *index) const;
};

} // namespace Api
} // namespace Shotcut

#endif // SHOTCUT_API_APIPLAYLIST_H
