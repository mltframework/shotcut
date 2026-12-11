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

#ifndef SHOTCUT_API_APISUBTITLES_H
#define SHOTCUT_API_APISUBTITLES_H

#include "api/apiobject.h"

#include <QStringList>
#include <QVariantList>

class SubtitlesModel;
class SubtitlesSelectionModel;

namespace Shotcut {
namespace Api {

class ApiSubtitles : public ApiObject
{
    Q_OBJECT
    Q_CLASSINFO("doc", "Subtitle tracks, items, selection, and undoable text/timing edits.")

public:
    explicit ApiSubtitles(QObject *parent = nullptr);

    Q_CLASSINFO("mcp.tracks", "read")
    Q_CLASSINFO("doc.tracks", "Lists subtitle tracks with indexes, names, and languages.")
    Q_INVOKABLE QVariantList tracks() const;

    Q_CLASSINFO("mcp.items", "read")
    Q_CLASSINFO("doc.items",
                "Lists subtitle items with explicit millisecond timestamps and display times, "
                "optionally restricted by track or selected state.")
    Q_CLASSINFO("arg.items.trackIndex", "integer|Only items on this track.")
    Q_CLASSINFO("arg.items.selectedOnly",
                "boolean|Only currently selected subtitle items. Defaults to false.")
    Q_INVOKABLE QVariantList items(const QVariantMap &options = {}) const;

    Q_CLASSINFO("mcp.selection", "read")
    Q_CLASSINFO("doc.selection", "Lists the selected subtitle items.")
    Q_INVOKABLE QVariantList selection() const;

    Q_CLASSINFO("mcp.addTrack", "edit")
    Q_CLASSINFO("doc.addTrack", "Adds a subtitle track and returns it.")
    Q_CLASSINFO("arg.addTrack.name", "string!|Track name.")
    Q_CLASSINFO("arg.addTrack.language", "string|Language code or label.")
    Q_INVOKABLE QVariant addTrack(const QVariantMap &options);

    Q_CLASSINFO("mcp.updateTrack", "edit")
    Q_CLASSINFO("doc.updateTrack", "Changes a subtitle track name and/or language.")
    Q_CLASSINFO("arg.updateTrack.trackIndex", "integer!|Track index.")
    Q_CLASSINFO("arg.updateTrack.name", "string|New track name.")
    Q_CLASSINFO("arg.updateTrack.language", "string|New language code or label.")
    Q_INVOKABLE QVariant updateTrack(int trackIndex, const QVariantMap &options);

    Q_CLASSINFO("mcp.removeTrack", "edit")
    Q_CLASSINFO("doc.removeTrack", "Removes a subtitle track and all of its items.")
    Q_CLASSINFO("arg.removeTrack.trackIndex", "integer!|Track index.")
    Q_INVOKABLE QVariant removeTrack(int trackIndex);

    Q_CLASSINFO("mcp.add", "edit")
    Q_CLASSINFO("doc.add", "Adds one subtitle item and returns it.")
    Q_CLASSINFO("arg.add.trackIndex", "integer!|Track index.")
    Q_CLASSINFO("arg.add.startMs", "integer!|Start in milliseconds.")
    Q_CLASSINFO("arg.add.endMs", "integer!|End in milliseconds.")
    Q_CLASSINFO("arg.add.text", "string!|Subtitle text.")
    Q_INVOKABLE QVariant add(const QVariantMap &options);

    Q_CLASSINFO("mcp.update", "edit")
    Q_CLASSINFO("doc.update", "Changes subtitle text or timing and returns it.")
    Q_CLASSINFO("arg.update.trackIndex", "integer!|Track index.")
    Q_CLASSINFO("arg.update.itemIndex", "integer!|Item index.")
    Q_CLASSINFO("arg.update.startMs", "integer|Start in milliseconds.")
    Q_CLASSINFO("arg.update.endMs", "integer|End in milliseconds.")
    Q_CLASSINFO("arg.update.text", "string|Subtitle text.")
    Q_INVOKABLE QVariant update(int trackIndex, int itemIndex, const QVariantMap &options);

    Q_CLASSINFO("mcp.remove", "edit")
    Q_CLASSINFO("doc.remove", "Removes a subtitle item and returns its previous snapshot.")
    Q_CLASSINFO("arg.remove.trackIndex", "integer!|Track index.")
    Q_CLASSINFO("arg.remove.itemIndex", "integer!|Item index.")
    Q_INVOKABLE QVariant remove(int trackIndex, int itemIndex);

signals:
    void changed();

private:
    SubtitlesModel *model() const;
    SubtitlesSelectionModel *selectionModel() const;
    QVariantMap trackSnapshot(int trackIndex) const;
    QVariantMap itemSnapshot(int trackIndex, int itemIndex) const;
    bool checkTrackIndex(int trackIndex) const;
    bool checkItemIndex(int trackIndex, int itemIndex) const;
};

} // namespace Api
} // namespace Shotcut

#endif
