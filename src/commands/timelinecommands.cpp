/*
 * Copyright (c) 2013-2027 Meltytech, LLC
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

#include "timelinecommands.h"

#include "Logger.h"
#include "controllers/filtercontroller.h"
#include "dialogs/longuitask.h"
#include "mainwindow.h"
#include "mltcontroller.h"
#include "proxymanager.h"
#include "qmltypes/qmlmetadata.h"
#include "settings.h"
#include "shotcut_mlt_properties.h"
#include "util.h"

#include <QMetaObject>
#include <QSet>
#include <QUuid>

namespace Timeline {

Mlt::Producer *deserializeProducer(QString &xml)
{
    return new Mlt::Producer(MLT.profile(), "xml-string", xml.toUtf8().constData());
}

QVector<QUuid> getProducerUuids(Mlt::Producer *producer)
{
    QVector<QUuid> uuids;
    if (producer->type() == mlt_service_playlist_type) {
        Mlt::Playlist playlist(*producer);
        int count = playlist.count();
        for (int i = 0; i < count; i++) {
            QScopedPointer<Mlt::ClipInfo> info(playlist.clip_info(i));
            Mlt::Producer clip = Mlt::Producer(info->producer);
            uuids << MLT.ensureHasUuid(clip.parent());
        }
    } else {
        uuids << MLT.ensureHasUuid(*producer);
    }
    return uuids;
}

int getUniqueGroupNumber(MultitrackModel &model)
{
    QSet<int> groups;
    for (int trackIndex = 0; trackIndex < model.trackList().size(); trackIndex++) {
        int i = model.trackList().at(trackIndex).mlt_index;
        QScopedPointer<Mlt::Producer> track(model.tractor()->track(i));
        if (track) {
            Mlt::Playlist playlist(*track);
            for (int clipIndex = 0; clipIndex < playlist.count(); clipIndex++) {
                QScopedPointer<Mlt::ClipInfo> info(playlist.clip_info(clipIndex));
                if (info && info->cut && info->cut->property_exists(kShotcutGroupProperty)) {
                    groups.insert(info->cut->get_int(kShotcutGroupProperty));
                }
            }
        }
    }
    static const int MAX_GROUPS = 5000;
    for (int i = 0; i < MAX_GROUPS; i++) {
        if (!groups.contains(i)) {
            return i;
        }
    }
    LOG_ERROR() << "More than" << MAX_GROUPS << "groups!";
    return 0;
}

Mlt::Transition *getMixTransitionByTrackIndex(int trackIndex)
{
    if (!MLT.isMultitrack() || !MLT.producer() || !MLT.producer()->is_valid())
        return nullptr;

    Mlt::Tractor tractor(*MLT.producer());
    if (!tractor.is_valid())
        return nullptr;

    QScopedPointer<Mlt::Service> service(tractor.producer());
    while (service && service->is_valid()) {
        if (service->type() == mlt_service_transition_type) {
            Mlt::Transition transition((mlt_transition) service->get_service());
            if (QString::fromLatin1(transition.get("mlt_service")) == QStringLiteral("mix")
                && transition.get_b_track() == trackIndex) {
                return new Mlt::Transition(transition);
            }
        }
        service.reset(service->producer());
    }

    return nullptr;
}

// Restore a moved/restored clip's tracked identity after overwrite()/insert()/moveClip() made a
// fresh cut, so undo can find it by uuid again. Keyed on the parent producer uuid: that is what the
// rest of this branch and the whole-track snapshot restore (the undo fallback) preserve.
static void applyMovedClipIdentity(
    MultitrackModel &model, int trackIndex, int start, const QUuid &uuid, int group)
{
    int clipIndex = model.clipIndex(trackIndex, start);
    auto info = model.getClipInfo(trackIndex, clipIndex);
    if (info && info->producer)
        MLT.setUuid(*info->producer, uuid);
    model.setClipGroup(trackIndex, start, group);
}

// Re-wire mix transitions (and mix_in/mix_out) around a clip that was just put back.
static void reconnectTransitionsAround(MultitrackModel &model, int trackIndex, int start)
{
    model.relinkTransitions(trackIndex, model.clipIndex(trackIndex, start));
}

// A tractor entry (transition) reinserted as a plain producer needs its type reset first.
static void prepareRestoredProducer(Mlt::Producer &producer)
{
    if (producer.type() == mlt_service_tractor_type)
        producer.set("mlt_type", "mlt_producer");
}

AppendCommand::AppendCommand(MultitrackModel &model,
                             int trackIndex,
                             const QString &xml,
                             bool skipProxy,
                             bool seek,
                             QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_xml(xml)
    , m_undoHelper(m_model)
    , m_skipProxy(skipProxy)
    , m_seek(seek)
{
    setText(QObject::tr("Append to track"));
    m_undoHelper.setText(text());
}

void AppendCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex;
    LongUiTask longTask(QObject::tr("Append to Timeline"));
    // Append only adds at the end; SkipXML + one track avoids serializing every clip.
    m_undoHelper.setHints(UndoHelper::SkipXML);
    m_undoHelper.recordBeforeState({m_trackIndex});
    Mlt::Producer *producer = longTask.runAsync<Mlt::Producer *>(QObject::tr("Preparing"), [=]() {
        return deserializeProducer(m_xml);
    });
    if (!producer || !producer->is_valid()) {
        LOG_ERROR() << "Invalid producer";
        m_undoHelper.recordAfterState();
        return;
    }
    if (m_uuids.empty()) {
        m_uuids = getProducerUuids(producer);
    }
    if (producer->type() == mlt_service_playlist_type) {
        Mlt::Playlist playlist(*producer);
        int count = playlist.count();
        for (int i = 0; i < count; i++) {
            longTask.reportProgress(QObject::tr("Appending"), i, count);
            QScopedPointer<Mlt::ClipInfo> info(playlist.clip_info(i));
            Mlt::Producer clip = Mlt::Producer(info->producer);
            if (!m_skipProxy)
                ProxyManager::generateIfNotExists(clip);
            clip.set_in_and_out(info->frame_in, info->frame_out);
            MLT.setUuid(clip.parent(), m_uuids[i]);
            bool lastClip = i == (count - 1);
            m_model.appendClip(m_trackIndex, clip, false, lastClip);
        }
    } else {
        MLT.setUuid(*producer, m_uuids[0]);
        if (!m_skipProxy)
            ProxyManager::generateIfNotExists(*producer);
        m_model.appendClip(m_trackIndex, *producer, m_seek);
    }
    longTask.reportProgress(QObject::tr("Finishing"), 0, 0);
    delete producer;
    m_undoHelper.recordAfterState();
}

void AppendCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex;
    m_undoHelper.undoChanges();
}

InsertCommand::InsertCommand(MultitrackModel &model,
                             MarkersModel &markersModel,
                             int trackIndex,
                             int position,
                             const QString &xml,
                             bool seek,
                             bool rippleAllTracks,
                             bool rippleMarkers,
                             QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_markersModel(markersModel)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_position(position)
    , m_xml(xml)
    , m_undoHelper(m_model)
    , m_seek(seek)
    , m_rippleAllTracks(rippleAllTracks)
    , m_rippleMarkers(rippleMarkers)
    , m_markersShift(0)
{
    setText(QObject::tr("Insert into track"));
    m_undoHelper.setText(text());
}

void InsertCommand::snapshotSplitDest()
{
    if (m_trackIndex < 0 || m_trackIndex >= m_model.trackList().size())
        return;
    int mltIndex = m_model.trackList().at(m_trackIndex).mlt_index;
    QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mltIndex));
    if (!track || !track->is_valid())
        return;
    Mlt::Playlist playlist(*track);
    // insertClip appends without splitting when position is at/after the end.
    if (m_position >= playlist.get_playtime() - 1)
        return;
    int targetIndex = playlist.get_clip_index_at(m_position);
    if (m_position <= playlist.clip_start(targetIndex) || playlist.is_blank(targetIndex))
        return;
    auto info = m_model.getClipInfo(m_trackIndex, targetIndex);
    if (!info || !info->producer || !info->producer->is_valid() || !info->cut)
        return;
    m_splitDest.uuid = MLT.ensureHasUuid(*info->producer);
    m_splitDest.xml = MLT.XML(info->producer, false);
    m_splitDest.start = info->start;
    m_splitDest.frame_in = info->frame_in;
    m_splitDest.frame_out = info->frame_out;
    m_splitDest.group = info->cut->property_exists(kShotcutGroupProperty)
                            ? info->cut->get_int(kShotcutGroupProperty)
                            : -1;
}

void InsertCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "position" << m_position;
    int shift = 0;
    // Ripple-all-tracks shifts clips on other tracks, which the fine-grained diff does not track
    // across tracks; fall back to whole-track restore only then.
    if (m_rippleAllTracks)
        m_undoHelper.setHints(UndoHelper::RestoreTracks);
    if (m_uuids.empty())
        snapshotSplitDest();
    m_undoHelper.recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
    Mlt::Producer clip(MLT.profile(), "xml-string", m_xml.toUtf8().constData());
    if (!clip.is_valid()) {
        LOG_ERROR() << "Invalid producer";
        m_undoHelper.recordAfterState();
        return;
    }
    if (m_uuids.empty()) {
        m_uuids = getProducerUuids(&clip);
    }
    if (clip.type() == mlt_service_playlist_type) {
        LongUiTask longTask(QObject::tr("Add Files"));
        Mlt::Playlist playlist(clip);
        int n = playlist.count();
        int i = n;
        while (i--) {
            QScopedPointer<Mlt::ClipInfo> info(playlist.clip_info(i));
            clip = Mlt::Producer(info->producer);
            longTask.reportProgress(QFileInfo(ProxyManager::resource(clip)).fileName(),
                                    n - i - 1,
                                    n);
            ProxyManager::generateIfNotExists(clip);
            clip.set_in_and_out(info->frame_in, info->frame_out);
            MLT.setUuid(clip.parent(), m_uuids[i]);
            bool lastClip = i == 0;
            m_model.insertClip(m_trackIndex, clip, m_position, m_rippleAllTracks, false, lastClip);
            shift += info->frame_count;
        }
    } else {
        shift = clip.get_playtime();
        MLT.setUuid(clip, m_uuids[0]);
        ProxyManager::generateIfNotExists(clip);
        m_model.insertClip(m_trackIndex, clip, m_position, m_rippleAllTracks, m_seek);
    }
    m_undoHelper.recordAfterState();
    if (m_rippleMarkers && shift > 0) {
        m_markersShift = shift;
        m_markersModel.doShift(m_position, m_markersShift);
    }
}

void InsertCommand::restoreSplitDest()
{
    if (!m_splitDest.isValid())
        return;
    int rightTrack = -1;
    int rightIndex = -1;
    auto right = m_model.findClipByUuid(m_splitDest.uuid, rightTrack, rightIndex);
    int leftIndex = m_model.clipIndex(m_trackIndex, m_splitDest.start);
    if (right && rightIndex >= 0 && leftIndex >= 0) {
        m_model.liftClip(m_trackIndex, qMax(leftIndex, rightIndex));
        if (leftIndex != rightIndex)
            m_model.liftClip(m_trackIndex, qMin(leftIndex, rightIndex));
    }
    Mlt::Producer restored(MLT.profile(), "xml-string", m_splitDest.xml.toUtf8().constData());
    if (!restored.is_valid()) {
        LOG_ERROR() << "Failed to restore split clip" << m_splitDest.uuid.toString();
        return;
    }
    if (restored.type() == mlt_service_tractor_type)
        restored.set("mlt_type", "mlt_producer");
    restored.set_in_and_out(m_splitDest.frame_in, m_splitDest.frame_out);
    MLT.setUuid(restored, m_splitDest.uuid);
    m_model.overwrite(m_trackIndex, restored, m_splitDest.start, false);
    m_model.setClipGroup(m_trackIndex, m_splitDest.start, m_splitDest.group);
    m_model.relinkTransitions(m_trackIndex, m_model.clipIndex(m_trackIndex, m_splitDest.start));
}

bool InsertCommand::undoByRemovingInserted()
{
    if (m_uuids.isEmpty())
        return false;
    for (const auto &uid : std::as_const(m_uuids)) {
        int trackIndex = -1;
        int clipIndex = -1;
        if (!m_model.findClipByUuid(uid, trackIndex, clipIndex))
            return false;
    }
    for (int i = m_uuids.size() - 1; i >= 0; --i) {
        int trackIndex = -1;
        int clipIndex = -1;
        if (!m_model.findClipByUuid(m_uuids[i], trackIndex, clipIndex)) {
            LOG_ERROR() << "Unable to find inserted clip to undo" << m_uuids[i].toString();
            continue;
        }
        m_model.removeClip(trackIndex, clipIndex, m_rippleAllTracks);
    }
    if (m_splitDest.isValid())
        restoreSplitDest();
    return true;
}

void InsertCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "position" << m_position;
    if (m_rippleAllTracks || !undoByRemovingInserted())
        m_undoHelper.undoChanges();
    if (m_rippleMarkers && m_markersShift > 0) {
        m_markersModel.doShift(m_position + m_markersShift, -m_markersShift);
    }
}

OverwriteCommand::OverwriteCommand(MultitrackModel &model,
                                   int trackIndex,
                                   int position,
                                   const QString &xml,
                                   bool seek,
                                   QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_position(position)
    , m_xml(xml)
    , m_undoHelper(m_model)
    , m_seek(seek)
{
    setText(QObject::tr("Overwrite onto track"));
    m_undoHelper.setText(text());
}

void OverwriteCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "position" << m_position;
    Mlt::Producer clip(MLT.profile(), "xml-string", m_xml.toUtf8().constData());
    // Snapshot the clips the overwrite replaces or splits so undo restores them cheaply.
    if (clip.is_valid()) {
        auto mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
        QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mlt_index));
        if (track && track->is_valid()) {
            Mlt::Playlist playlist(*track);
            int first = qMax(0, playlist.get_clip_index_at(m_position));
            int last = playlist.get_clip_index_at(m_position + clip.get_playtime() - 1);
            if (last < 0)
                last = playlist.count() - 1;
            for (int idx = first; idx <= last && idx < playlist.count(); ++idx) {
                QScopedPointer<Mlt::Producer> c(playlist.get_clip(idx));
                if (c && c->is_valid() && !c->is_blank())
                    m_undoHelper.storeXmlForClip(MLT.ensureHasUuid(c->parent()));
            }
        }
    }
    m_undoHelper.recordBeforeState({m_trackIndex});
    if (m_uuids.empty()) {
        m_uuids = getProducerUuids(&clip);
    }
    if (clip.type() == mlt_service_playlist_type) {
        LongUiTask longTask(QObject::tr("Add Files"));
        Mlt::Playlist playlist(clip);
        int position = m_position;
        int n = playlist.count();
        for (int i = 0; i < n; i++) {
            QScopedPointer<Mlt::ClipInfo> info(playlist.clip_info(i));
            clip = Mlt::Producer(info->producer);
            longTask.reportProgress(QFileInfo(ProxyManager::resource(clip)).fileName(), i, n);
            ProxyManager::generateIfNotExists(clip);
            clip.set_in_and_out(info->frame_in, info->frame_out);
            MLT.setUuid(clip.parent(), m_uuids[i]);
            bool lastClip = i == (n - 1);
            m_model.overwrite(m_trackIndex, clip, position, false, lastClip);
            position += info->frame_count;
        }
    } else {
        MLT.setUuid(clip, m_uuids[0]);
        ProxyManager::generateIfNotExists(clip);
        m_model.overwrite(m_trackIndex, clip, m_position, m_seek);
    }
    m_undoHelper.recordAfterState();
}

void OverwriteCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "position" << m_position;
    m_undoHelper.undoChanges();
}

LiftCommand::LiftCommand(MultitrackModel &model, int trackIndex, int clipIndex, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_undoHelper(m_model)
{
    setText(QObject::tr("Lift from track"));
    m_undoHelper.setText(text());
}

void LiftCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;
    if (auto info = m_model.getClipInfo(m_trackIndex, m_clipIndex)) {
        if (info->producer && info->producer->is_valid())
            m_undoHelper.storeXmlForClip(MLT.ensureHasUuid(*info->producer));
    }
    m_undoHelper.recordBeforeState({m_trackIndex});
    m_model.liftClip(m_trackIndex, m_clipIndex);
    m_undoHelper.recordAfterState();
}

void LiftCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;
    m_undoHelper.undoChanges();
}

RemoveCommand::RemoveCommand(MultitrackModel &model,
                             MarkersModel &markersModel,
                             int trackIndex,
                             int clipIndex,
                             bool rippleAllTracks,
                             bool rippleMarkers,
                             QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_markersModel(markersModel)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_undoHelper(m_model)
    , m_rippleAllTracks(rippleAllTracks)
    , m_rippleMarkers(rippleMarkers)
    , m_markerRemoveStart(-1)
    , m_markerRemoveEnd(-1)
{
    setText(QObject::tr("Remove from track"));
    m_undoHelper.setText(text());
}

void RemoveCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;

    if (m_rippleMarkers) {
        // Remove and shift markers as appropriate
        bool markersModified = false;
        m_markers = m_markersModel.getMarkers();
        if (m_markers.size() > 0) {
            auto mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
            QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mlt_index));
            if (track && track->is_valid()) {
                Mlt::Playlist playlist(*track);
                m_markerRemoveStart = playlist.clip_start(m_clipIndex);
                m_markerRemoveEnd = m_markerRemoveStart + playlist.clip_length(m_clipIndex);
            }
        }
        if (m_markers.size() > 0 && m_markerRemoveStart >= 0) {
            QList<Markers::Marker> newMarkers = m_markers;
            for (int i = 0; i < newMarkers.size(); i++) {
                Markers::Marker &marker = newMarkers[i];
                if (marker.start >= m_markerRemoveStart && marker.start < m_markerRemoveEnd) {
                    // This marker is in the removed segment. Remove it
                    newMarkers.removeAt(i);
                    i--;
                    markersModified = true;
                } else if (marker.start >= m_markerRemoveEnd) {
                    // This marker is after the removed segment. Shift it left
                    marker.start -= m_markerRemoveEnd - m_markerRemoveStart;
                    marker.end -= m_markerRemoveEnd - m_markerRemoveStart;
                    markersModified = true;
                }
            }
            if (markersModified) {
                m_markersModel.doReplace(newMarkers);
            }
        }
        if (!markersModified) {
            m_markerRemoveStart = -1;
            m_markers.clear();
        }
    }

    // Ripple-all-tracks can shift clips on any track, which the fine-grained diff does not
    // track across tracks; fall back to whole-track restore only then.
    if (m_rippleAllTracks) {
        m_undoHelper.setHints(UndoHelper::RestoreTracks);
    }
    m_undoHelper.recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
    m_model.removeClip(m_trackIndex, m_clipIndex, m_rippleAllTracks);
    m_undoHelper.recordAfterState();
}

void RemoveCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;
    m_undoHelper.undoChanges();
    if (m_rippleMarkers && m_markerRemoveStart >= 0) {
        m_markersModel.doReplace(m_markers);
    }
}

GroupCommand::GroupCommand(MultitrackModel &model, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
{}

void GroupCommand::addToGroup(int trackIndex, int clipIndex)
{
    auto clipInfo = m_model.getClipInfo(trackIndex, clipIndex);
    if (clipInfo && clipInfo->cut && !clipInfo->cut->is_blank()) {
        ClipPosition position(trackIndex, clipIndex);
        m_clips.append(position);
        if (clipInfo->cut->property_exists(kShotcutGroupProperty)) {
            m_prevGroups.insert(position, clipInfo->cut->get_int(kShotcutGroupProperty));
        }
    }
}

void GroupCommand::redo()
{
    int groupNumber = getUniqueGroupNumber(m_model);
    setText(QObject::tr("Group %n clips", nullptr, m_clips.size()));
    for (auto &clip : m_clips) {
        auto clipInfo = m_model.getClipInfo(clip.trackIndex, clip.clipIndex);
        if (clipInfo && clipInfo->cut) {
            clipInfo->cut->set(kShotcutGroupProperty, groupNumber);
            QModelIndex modelIndex = m_model.index(clip.clipIndex,
                                                   0,
                                                   m_model.index(clip.trackIndex));
            emit m_model.dataChanged(modelIndex,
                                     modelIndex,
                                     QVector<int>() << MultitrackModel::GroupRole);
        }
    }
}

void GroupCommand::undo()
{
    for (auto &clip : m_clips) {
        auto clipInfo = m_model.getClipInfo(clip.trackIndex, clip.clipIndex);
        if (clipInfo && clipInfo->cut) {
            if (m_prevGroups.contains(clip)) {
                clipInfo->cut->set(kShotcutGroupProperty, m_prevGroups[clip]);
            } else {
                clipInfo->cut->Mlt::Properties::clear(kShotcutGroupProperty);
            }
            QModelIndex modelIndex = m_model.index(clip.clipIndex,
                                                   0,
                                                   m_model.index(clip.trackIndex));
            emit m_model.dataChanged(modelIndex,
                                     modelIndex,
                                     QVector<int>() << MultitrackModel::GroupRole);
        }
    }
}

UngroupCommand::UngroupCommand(MultitrackModel &model, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
{}

void UngroupCommand::removeFromGroup(int trackIndex, int clipIndex)
{
    auto clipInfo = m_model.getClipInfo(trackIndex, clipIndex);
    if (clipInfo && clipInfo->cut) {
        ClipPosition position(trackIndex, clipIndex);
        if (clipInfo->cut->property_exists(kShotcutGroupProperty)) {
            m_prevGroups.insert(position, clipInfo->cut->get_int(kShotcutGroupProperty));
        }
    }
}

void UngroupCommand::redo()
{
    setText(QObject::tr("Ungroup %n clips", nullptr, m_prevGroups.size()));
    for (auto &clip : m_prevGroups.keys()) {
        auto clipInfo = m_model.getClipInfo(clip.trackIndex, clip.clipIndex);
        if (clipInfo && clipInfo->cut) {
            clipInfo->cut->Mlt::Properties::clear(kShotcutGroupProperty);
            QModelIndex modelIndex = m_model.index(clip.clipIndex,
                                                   0,
                                                   m_model.index(clip.trackIndex));
            emit m_model.dataChanged(modelIndex,
                                     modelIndex,
                                     QVector<int>() << MultitrackModel::GroupRole);
        }
    }
}

void UngroupCommand::undo()
{
    for (auto &clip : m_prevGroups.keys()) {
        auto clipInfo = m_model.getClipInfo(clip.trackIndex, clip.clipIndex);
        if (clipInfo && clipInfo->cut) {
            clipInfo->cut->set(kShotcutGroupProperty, m_prevGroups[clip]);
            QModelIndex modelIndex = m_model.index(clip.clipIndex,
                                                   0,
                                                   m_model.index(clip.trackIndex));
            emit m_model.dataChanged(modelIndex,
                                     modelIndex,
                                     QVector<int>() << MultitrackModel::GroupRole);
        }
    }
}

NameTrackCommand::NameTrackCommand(MultitrackModel &model,
                                   int trackIndex,
                                   const QString &name,
                                   QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_name(name)
    , m_oldName(model.data(m_model.index(trackIndex), MultitrackModel::NameRole).toString())
{
    setText(QObject::tr("Change track name"));
}

void NameTrackCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "name" << m_name;
    m_model.setTrackName(m_trackIndex, m_name);
}

void NameTrackCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "name" << m_name;
    m_model.setTrackName(m_trackIndex, m_oldName);
}

ChangeTrackRoleCommand::ChangeTrackRoleCommand(MultitrackModel &model,
                                               int trackIndex,
                                               AudioTrackRole role,
                                               QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_role(role)
    , m_oldRole(model.getTrackRole(trackIndex))
{
    setText(QObject::tr("Change track role"));
}

void ChangeTrackRoleCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "role" << m_role;
    m_model.setTrackRole(m_trackIndex, m_role);
}

void ChangeTrackRoleCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "role" << m_oldRole;
    m_model.setTrackRole(m_trackIndex, m_oldRole);
}

MergeCommand::MergeCommand(MultitrackModel &model,
                           int trackIndex,
                           int clipIndex,
                           QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_undoHelper(m_model)
{
    setText(QObject::tr("Merge adjacent clips"));
    m_undoHelper.setText(text());
}

void MergeCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipindex" << m_clipIndex;
    m_undoHelper.recordBeforeState({m_trackIndex});
    m_model.mergeClipWithNext(m_trackIndex, m_clipIndex, false);
    m_undoHelper.recordAfterState();
}

void MergeCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipindex" << m_clipIndex;
    m_undoHelper.undoChanges();
}

MuteTrackCommand::MuteTrackCommand(MultitrackModel &model, int trackIndex, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_oldValue(model.data(m_model.index(trackIndex), MultitrackModel::IsMuteRole).toBool())
{
    setText(m_oldValue ? QObject::tr("Unmute track") : QObject::tr("Mute track"));
}

void MuteTrackCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "mute" << !m_oldValue;
    m_model.setTrackMute(m_trackIndex, !m_oldValue);
}

void MuteTrackCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "mute" << !m_oldValue;
    m_model.setTrackMute(m_trackIndex, m_oldValue);
}

HideTrackCommand::HideTrackCommand(MultitrackModel &model, int trackIndex, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_oldValue(model.data(m_model.index(trackIndex), MultitrackModel::IsHiddenRole).toBool())
{
    setText(m_oldValue ? QObject::tr("Show track") : QObject::tr("Hide track"));
}

void HideTrackCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "hide" << !m_oldValue;
    m_model.setTrackHidden(m_trackIndex, !m_oldValue);
}

void HideTrackCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "hide" << !m_oldValue;
    m_model.setTrackHidden(m_trackIndex, m_oldValue);
}

CompositeTrackCommand::CompositeTrackCommand(MultitrackModel &model,
                                             int trackIndex,
                                             bool value,
                                             QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_value(value)
    , m_oldValue(model.data(m_model.index(trackIndex), MultitrackModel::IsCompositeRole).toBool())
{
    setText(QObject::tr("Change track compositing"));
}

void CompositeTrackCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "composite" << m_value;
    m_model.setTrackComposite(m_trackIndex, m_value);
}

void CompositeTrackCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "composite" << m_value;
    m_model.setTrackComposite(m_trackIndex, m_oldValue);
}

LockTrackCommand::LockTrackCommand(MultitrackModel &model,
                                   int trackIndex,
                                   bool value,
                                   QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_value(value)
    , m_oldValue(model.data(m_model.index(trackIndex), MultitrackModel::IsLockedRole).toBool())
{
    setText(value ? QObject::tr("Lock track") : QObject::tr("Unlock track"));
}

void LockTrackCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "lock" << m_value;
    m_model.setTrackLock(m_trackIndex, m_value);
}

void LockTrackCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "lock" << m_value;
    m_model.setTrackLock(m_trackIndex, m_oldValue);
}

MoveClipCommand::MoveClipCommand(TimelineDock &timeline,
                                 int trackDelta,
                                 int positionDelta,
                                 bool ripple,
                                 bool rippleAllTracks,
                                 bool rippleMarkers,
                                 QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_timeline(timeline)
    , m_model(*timeline.model())
    , m_markersModel(*timeline.markersModel())
    , m_trackDelta(trackDelta)
    , m_positionDelta(positionDelta)
    , m_ripple(ripple)
    , m_rippleAllTracks(rippleAllTracks)
    , m_rippleMarkers(rippleMarkers)
    , m_undoHelper(m_model)
    , m_redo(false)
    , m_earliestStart(-1)
    , m_markersModified(-1)
{
    // recordBeforeState() is deferred to redo(), once addClip() has populated m_clips and a
    // precise track scope can be computed instead of scanning the whole project.
}

QSet<int> MoveClipCommand::trackScope() const
{
    if (m_ripple && m_rippleAllTracks)
        return QSet<int>(); // ripple can touch any unlocked track; fall back to all of them
    QSet<int> scope;
    int maxTrackIndex = qMax(int(m_model.trackList().size()) - 1, 0);
    for (auto &clip : m_clips) {
        scope << clip.trackIndex;
        if (m_trackDelta)
            scope << qBound(0, clip.trackIndex + m_trackDelta, maxTrackIndex);
    }
    return scope;
}

void MoveClipCommand::addClip(int trackIndex, int clipIndex)
{
    auto info = m_model.getClipInfo(trackIndex, clipIndex);
    if (info && info->cut) {
        Info saveInfo;
        saveInfo.trackIndex = trackIndex;
        saveInfo.clipIndex = clipIndex;
        saveInfo.frame_in = info->frame_in;
        saveInfo.frame_out = info->frame_out;
        saveInfo.start = info->start;
        if (m_earliestStart == -1 || saveInfo.start < m_earliestStart) {
            m_earliestStart = saveInfo.start;
        }
        if (info->cut->property_exists(kShotcutGroupProperty)) {
            saveInfo.group = info->cut->get_int(kShotcutGroupProperty);
        }
        // Parent producer uuid: the whole-track snapshot restore (undo fallback) preserves this,
        // where a cut uuid would be lost.
        saveInfo.uuid = MLT.ensureHasUuid(*info->producer);
        m_clips.insert(saveInfo.start, saveInfo);
    }
}

void MoveClipCommand::redo()
{
    LOG_DEBUG() << "track delta" << m_trackDelta << "position delta" << m_positionDelta;

    if (!m_redo) {
        if (m_clips.size() > 1)
            setText(QObject::tr("Move %n timeline clips", nullptr, m_clips.size()));
        else
            setText(QObject::tr("Move timeline clip"));
        m_undoHelper.setText(text());
        // Ripple moves undo by restoring whole tracks from a snapshot, so capture it. Non-ripple
        // moves undo by explicit inverse, so skip the costly whole-track XML serialization.
        if (m_ripple) {
            m_undoHelper.setHints(UndoHelper::RestoreTracks);
            m_undoHelper.recordBeforeState(trackScope());
        }
    }
    QList<QPoint> selection;
    if (!m_trackDelta && m_clips.size() == 1) {
        auto trackIndex = m_clips.first().trackIndex;
        auto mlt_index = m_model.trackList().at(trackIndex).mlt_index;
        QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mlt_index));
        if (track) {
            Mlt::Playlist playlist(*track);
            int newStart = m_clips.first().start + m_positionDelta;
            auto targetIndex = playlist.get_clip_index_at(newStart);
            auto clipIndex = m_clips.first().clipIndex;
            const bool resizeTransitionIn = !m_ripple
                                            && m_model.resizeTransitionInByMoveValid(trackIndex,
                                                                                     clipIndex,
                                                                                     newStart);
            if (resizeTransitionIn || targetIndex >= clipIndex || // pushing clips on same track
                // pulling clips on same track
                (playlist.is_blank_at(newStart) && targetIndex == clipIndex - 1)) {
                bool done = true;
                if (targetIndex == clipIndex && m_model.isTransition(playlist, clipIndex - 1)) {
                    // Increase duration of transition
                    m_specialMove = GrowTransitionOut;
                    m_model.trimTransitionOut(trackIndex, clipIndex, m_positionDelta, true);
                    if (!m_ripple)
                        m_model.trimClipIn(trackIndex, clipIndex + 1, m_positionDelta, true, false);
                } else if (m_ripple) {
                    // Push or pull clips on the same track; moveClip() round-trips the producer
                    // through XML and drops the uuid, so restamp it for undo lookup.
                    m_model.moveClip(trackIndex,
                                     trackIndex,
                                     clipIndex,
                                     newStart,
                                     m_ripple,
                                     m_rippleAllTracks);
                    applyMovedClipIdentity(m_model,
                                           trackIndex,
                                           newStart,
                                           m_clips.first().uuid,
                                           m_clips.first().group);
                } else if (resizeTransitionIn) {
                    // Increase duration of transition
                    m_specialMove = GrowTransitionIn;
                    m_model.trimTransitionIn(trackIndex, clipIndex, -m_positionDelta, true);
                    m_model.trimClipOut(trackIndex, clipIndex - 1, -m_positionDelta, true, false);
                } else {
                    done = false;
                }
                if (done) {
                    if (!m_redo) {
                        m_redo = true;
                        if (m_ripple)
                            m_undoHelper.recordAfterState();
                    }
                    redoMarkers();
                    selection = m_timeline.uuidsToSelection(QVector<QUuid>()
                                                            << m_clips.first().uuid);
                    m_timeline.setSelection(selection);
                    return;
                }
            }
        }
    }

    // Snapshot the dest clips this non-ripple drop will delete/split so undo restores them
    // without rebuilding the whole track. After the transition-grow early-out so it saves only
    // real overwrites.
    if (!m_redo)
        snapshotOverwritten();

    QVector<Mlt::Producer> producers;
    QVector<QUuid> uuids;

    // First, save each clip and uuid
    for (auto &clip : m_clips) {
        uuids.append(clip.uuid);
        auto info = m_model.getClipInfo(clip.trackIndex, clip.clipIndex);
        if (info && info->producer && info->producer->is_valid() && info->cut) {
            producers.append(info->producer);
        } else {
            LOG_ERROR() << "Unable to find clip to move" << clip.trackIndex << clip.clipIndex;
            return;
        }
    }

    // Next, remove each clip
    QSet<int> liftedTracks;
    for (auto &clip : m_clips) {
        // Need to look up each one by UUID because indexes will change as clips are removed and
        // some clips may be removed due to ripple.
        int trackIndex, clipIndex;
        auto info = m_model.findClipByUuid(clip.uuid, trackIndex, clipIndex);
        if (info && info->producer && info->producer->is_valid() && info->cut) {
            if (m_ripple) {
                m_model.removeClip(trackIndex, clipIndex, m_rippleAllTracks);
            } else {
                // Defer consolidateBlanks: it is O(clips-on-track) per call, so consolidate
                // each lifted track once after all lifts instead of once per clip.
                m_model.liftClip(trackIndex, clipIndex, false);
                liftedTracks.insert(trackIndex);
            }
        } else {
            // This can happen with ripple since a clip my be removed due to ripple
            if (!m_ripple) {
                LOG_ERROR() << "Unable to find clip to move" << trackIndex << clipIndex;
                return;
            }
        }
    }
    for (int trackIndex : std::as_const(liftedTracks))
        m_model.consolidateBlanks(trackIndex);

    // Finally, place each clip in the new location
    for (auto &clip : m_clips) {
        if (producers.size() == 0) {
            LOG_ERROR() << "Missing producer in move command" << clip.trackIndex << clip.clipIndex;
            return;
        }
        Mlt::Producer &producer = producers.front();
        int newTrackIndex = qBound(0,
                                   clip.trackIndex + m_trackDelta,
                                   qMax(int(m_model.trackList().size()) - 1, 0));
        int newStart = clip.start + m_positionDelta;
        producer.set_in_and_out(clip.frame_in, clip.frame_out);
        if (newStart + producer.get_playtime() >= 0) {
            if (m_ripple)
                m_model.insertClip(newTrackIndex, producer, newStart, m_rippleAllTracks);
            else
                m_model.overwrite(newTrackIndex, producer, newStart, false);
            int newClipIndex = m_model.clipIndex(newTrackIndex, newStart);
            auto clipInfo = m_model.getClipInfo(newTrackIndex, newClipIndex);
            if (clipInfo && clipInfo->cut) {
                applyMovedClipIdentity(m_model, newTrackIndex, newStart, clip.uuid, clip.group);
                uuids << clip.uuid;
            }
        }
        producers.pop_front();
    }

    captureGeneratedCuts();

    if (!m_redo) {
        m_redo = true;
        if (m_ripple)
            m_undoHelper.recordAfterState();
    }
    redoMarkers();
    selection = m_timeline.uuidsToSelection(uuids);
    m_timeline.setSelection(selection);
    if (m_trackDelta && !selection.isEmpty())
        m_timeline.setCurrentTrack(selection.first().y());
}

void MoveClipCommand::undo()
{
    LOG_DEBUG() << "track delta" << m_trackDelta;
    // A transition grow is reversed in place (ripple-safe). A non-ripple move is reversed by
    // reinserting clips at their original positions via its explicit inverse, which is
    // authoritative — non-ripple moves record no whole-track snapshot. Ripple (and ripple-all)
    // moves restore the whole tracks from the snapshot, which is also their failure fallback.
    if (m_specialMove != NoSpecialMove) {
        // Only a ripple special-move has a snapshot to fall back to; a non-ripple one does not.
        if (!undoTransitionGrow() && m_ripple)
            m_undoHelper.undoChanges();
    } else if (m_ripple) {
        m_undoHelper.undoChanges();
    } else if (!undoExplicitMove()) {
        // undoExplicitMove() aborts before mutating on failure, so the move is left intact; there
        // is no non-ripple snapshot to restore from.
        LOG_ERROR() << "MoveClipCommand: could not reverse non-ripple move";
        return;
    }
    if (m_rippleMarkers && m_markersModified == 1) {
        m_markersModel.doReplace(m_markers);
    }
    // Select the original clips after undo.
    QList<QPoint> selection;
    for (auto &clip : m_clips) {
        selection << QPoint(clip.clipIndex, clip.trackIndex);
    }
    m_timeline.setSelection(selection);
    if (m_trackDelta && !selection.isEmpty())
        m_timeline.setCurrentTrack(selection.first().y());
}

// Opposite trim of the grow-by-drag redo, mutating the existing mix in place. Restoring the mix
// from XML would leave mix_in/mix_out pointing at freed cuts and the consumer would segfault.
bool MoveClipCommand::undoTransitionGrow()
{
    if (m_clips.isEmpty())
        return false;
    const Info &clip = m_clips.first();
    int trackIndex = -1;
    int clipIndex = -1;
    auto info = m_model.findClipByUuid(clip.uuid, trackIndex, clipIndex);
    if (!info || !info->cut) {
        LOG_WARNING() << "MoveClipCommand: transition-grow undo could not find clip" << clip.uuid;
        return false;
    }
    if (m_specialMove == GrowTransitionOut) {
        m_model.trimTransitionOut(trackIndex, clipIndex, -m_positionDelta, true);
        if (!m_ripple)
            m_model.trimClipIn(trackIndex, clipIndex + 1, -m_positionDelta, true, false);
    } else {
        m_model.trimTransitionIn(trackIndex, clipIndex, m_positionDelta, true);
        m_model.trimClipOut(trackIndex, clipIndex - 1, m_positionDelta, true, false);
    }
    return true;
}

// Inverse of redo: remove every moved clip and reinsert it at its original start, then put back
// the dest clips the drop overwrote. Sequential moveClip() is not the inverse for >=2 ripple clips,
// so the removal/insertion is done explicitly here.
bool MoveClipCommand::undoExplicitMove()
{
    // Validate every lookup up front so a miss aborts before any mutation; once past this point
    // the reversal runs to completion (non-ripple moves have no whole-track snapshot fallback).
    QVector<Mlt::Producer> producers;
    QSet<int> liftedTracks;
    for (auto &clip : m_clips) {
        int trackIndex = -1;
        int clipIndex = -1;
        auto info = m_model.findClipByUuid(clip.uuid, trackIndex, clipIndex);
        if (!info || !info->producer || !info->producer->is_valid() || !info->cut) {
            LOG_WARNING() << "MoveClipCommand: move undo could not find clip" << clip.uuid;
            return false;
        }
        producers.append(info->producer);
    }
    QSet<QUuid> cutsToRemove = m_generatedCuts;
    for (const auto &clip : m_clips)
        cutsToRemove.insert(clip.uuid);
    for (const auto &uuid : std::as_const(cutsToRemove)) {
        int trackIndex = -1;
        int clipIndex = -1;
        auto info = m_model.findClipByUuid(uuid, trackIndex, clipIndex);
        if (!info)
            // A moving clip uuid was validated above; a generated cut may already be gone.
            continue;
        if (m_ripple) {
            m_model.removeClip(trackIndex, clipIndex, m_rippleAllTracks);
        } else {
            // Defer consolidateBlanks to once per track after all lifts (see redo()).
            m_model.liftClip(trackIndex, clipIndex, false);
            liftedTracks.insert(trackIndex);
        }
    }
    for (int trackIndex : std::as_const(liftedTracks))
        m_model.consolidateBlanks(trackIndex);
    int i = 0;
    for (auto &clip : m_clips) {
        Mlt::Producer &producer = producers[i++];
        producer.set_in_and_out(clip.frame_in, clip.frame_out);
        if (clip.start + producer.get_playtime() >= 0) {
            if (m_ripple)
                m_model.insertClip(clip.trackIndex, producer, clip.start, m_rippleAllTracks);
            else
                m_model.overwrite(clip.trackIndex, producer, clip.start, false);
            applyMovedClipIdentity(m_model, clip.trackIndex, clip.start, clip.uuid, clip.group);
        }
    }
    if (!m_ripple)
        restoreOverwritten();
    return true;
}

// Dest clips overwrite() will delete/split. Snapshot them (skipping the moving set and blanks) so
// undo can put them back. Keyed by cut uuid.
void MoveClipCommand::snapshotOverwritten()
{
    if (m_ripple)
        return;
    QSet<QUuid> moving;
    for (auto &clip : m_clips)
        moving.insert(clip.uuid);
    QSet<QUuid> seen;
    const int last = qMax(int(m_model.trackList().size()) - 1, 0);
    for (auto &clip : m_clips) {
        const int destTrack = qBound(0, clip.trackIndex + m_trackDelta, last);
        const int destStart = clip.start + m_positionDelta;
        const int destEnd = destStart + (clip.frame_out - clip.frame_in + 1);
        auto mltIndex = m_model.trackList().at(destTrack).mlt_index;
        QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mltIndex));
        if (!track || !track->is_valid())
            continue;
        Mlt::Playlist playlist(*track);
        const int from = playlist.get_clip_index_at(qMax(0, destStart));
        const int to = playlist.get_clip_index_at(qMax(0, destEnd - 1));
        for (int i = from; i <= to && i < playlist.count(); ++i) {
            if (playlist.is_blank(i))
                continue;
            auto info = m_model.getClipInfo(destTrack, i);
            if (!info || !info->producer || !info->producer->is_valid() || !info->cut)
                continue;
            QUuid uid = MLT.ensureHasUuid(*info->producer);
            if (moving.contains(uid) || seen.contains(uid))
                continue;
            seen.insert(uid);
            Overwritten dest;
            dest.trackIndex = destTrack;
            dest.start = info->start;
            dest.frame_in = info->frame_in;
            dest.frame_out = info->frame_out;
            dest.group = info->cut->property_exists(kShotcutGroupProperty)
                             ? info->cut->get_int(kShotcutGroupProperty)
                             : -1;
            dest.uuid = uid;
            dest.xml = MLT.XML(info->producer, false, false);
            if (!dest.xml.isEmpty())
                m_overwritten.append(dest);
        }
    }
}

void MoveClipCommand::captureGeneratedCuts()
{
    m_generatedCuts.clear();
    if (m_ripple)
        return;

    QSet<QUuid> expectedCuts;
    for (const auto &clip : m_clips)
        expectedCuts.insert(clip.uuid);
    for (const auto &clip : m_overwritten)
        expectedCuts.insert(clip.uuid);

    const int last = qMax(int(m_model.trackList().size()) - 1, 0);
    for (const auto &clip : m_clips) {
        const int trackIndex = qBound(0, clip.trackIndex + m_trackDelta, last);
        const int start = clip.start + m_positionDelta;
        const int end = start + clip.frame_out - clip.frame_in;
        auto mltIndex = m_model.trackList().at(trackIndex).mlt_index;
        QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mltIndex));
        if (!track || !track->is_valid())
            continue;
        Mlt::Playlist playlist(*track);
        const int from = playlist.get_clip_index_at(qMax(0, start));
        const int to = playlist.get_clip_index_at(qMax(0, end));
        for (int i = from; i <= to && i < playlist.count(); ++i) {
            if (playlist.is_blank(i))
                continue;
            auto info = m_model.getClipInfo(trackIndex, i);
            if (!info || !info->producer || !info->producer->is_valid())
                continue;
            QUuid uuid = MLT.ensureHasUuid(*info->producer);
            if (!expectedCuts.contains(uuid))
                m_generatedCuts.insert(uuid);
        }
    }
}

bool MoveClipCommand::restoreOverwritten()
{
    bool ok = true;
    for (const auto &dest : std::as_const(m_overwritten)) {
        Mlt::Producer restored(MLT.profile(), "xml-string", dest.xml.toUtf8().constData());
        if (!restored.is_valid()) {
            LOG_WARNING() << "MoveClipCommand: could not restore overwritten clip" << dest.uuid;
            ok = false;
            continue;
        }
        prepareRestoredProducer(restored);
        restored.set_in_and_out(dest.frame_in, dest.frame_out);
        MLT.setUuid(restored, dest.uuid);
        m_model.overwrite(dest.trackIndex, restored, dest.start, false);
        applyMovedClipIdentity(m_model, dest.trackIndex, dest.start, dest.uuid, dest.group);
        reconnectTransitionsAround(m_model, dest.trackIndex, dest.start);
    }
    return ok;
}

bool MoveClipCommand::mergeWith(const QUndoCommand *other)
{
    const MoveClipCommand *that = static_cast<const MoveClipCommand *>(other);
    LOG_DEBUG() << "this delta" << m_positionDelta << "that delta" << that->m_positionDelta;
    if (that->id() != id() || that->m_clips.size() != m_clips.size() || that->m_ripple != m_ripple
        || that->m_rippleAllTracks != m_rippleAllTracks || that->m_rippleMarkers != m_rippleMarkers)
        return false;
    if (that->trackScope() != trackScope()) {
        return false;
    }
    if (that->m_specialMove != m_specialMove)
        return false;
    // Merged nudges would lose the dest snapshots captured by a later drop.
    if (!m_overwritten.isEmpty() || !that->m_overwritten.isEmpty())
        return false;
    if (that->m_trackDelta || m_trackDelta) {
        // Do not merge move commands if the move is between tracks.
        // In particular, if a clip is moved to a track and then back to the original track,
        // there is no change and a single undo command is left with nothing to undo.
        return false;
    }
    auto thisIterator = m_clips.begin();
    auto thatIterator = that->m_clips.begin();
    while (thisIterator != m_clips.end() && thatIterator != that->m_clips.end()) {
        if (thisIterator.value().uuid != thatIterator.value().uuid)
            return false;
        thisIterator++;
        thatIterator++;
    }
    m_positionDelta += that->m_positionDelta;
    if (m_ripple)
        m_undoHelper.recordAfterState();
    return true;
}

void MoveClipCommand::redoMarkers()
{
    if (m_rippleMarkers && m_markersModified == -1) {
        m_markersModified = 0;
        if (m_markers.size() == 0) {
            m_markers = m_markersModel.getMarkers();
        }
        QList<Markers::Marker> newMarkers = m_markers;
        for (int i = 0; i < newMarkers.size(); i++) {
            Markers::Marker &marker = newMarkers[i];
            if (marker.start >= m_earliestStart) {
                // This marker is after the start of the moved segment. Shift it with the move
                marker.start += m_positionDelta;
                marker.end += m_positionDelta;
                m_markersModified = 1;
            }
        }
        if (m_markersModified == 1) {
            m_markersModel.doReplace(newMarkers);
        } else {
            m_markers.clear();
        }
    }
}

TrimClipInCommand::TrimClipInCommand(MultitrackModel &model,
                                     MarkersModel &markersModel,
                                     int trackIndex,
                                     int clipIndex,
                                     int delta,
                                     bool ripple,
                                     bool rippleAllTracks,
                                     bool rippleMarkers,
                                     bool redo,
                                     QUndoCommand *parent)
    : TrimCommand(parent)
    , m_model(model)
    , m_markersModel(markersModel)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_delta(delta)
    , m_ripple(ripple)
    , m_rippleAllTracks(rippleAllTracks)
    , m_rippleMarkers(rippleMarkers && m_ripple)
    , m_redo(redo)
{
    setText(QObject::tr("Trim clip in point"));
}

void TrimClipInCommand::redo()
{
    MAIN.filterController()->pauseUndoTracking();
    if (m_rippleMarkers) {
        // Remove and shift markers as appropriate
        bool markersModified = false;
        m_markers = m_markersModel.getMarkers();
        if (m_markers.size() > 0) {
            auto mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
            QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mlt_index));
            if (track && track->is_valid()) {
                Mlt::Playlist playlist(*track);
                m_markerRemoveStart = playlist.clip_start(m_clipIndex);
                m_markerRemoveEnd = m_markerRemoveStart + m_delta;
            }
        }
        if (m_markers.size() > 0 && m_markerRemoveStart >= 0) {
            QList<Markers::Marker> newMarkers = m_markers;
            for (int i = 0; i < newMarkers.size(); i++) {
                Markers::Marker &marker = newMarkers[i];
                if (marker.start >= m_markerRemoveStart && marker.start <= m_markerRemoveEnd) {
                    // This marker is in the removed segment. Remove it
                    newMarkers.removeAt(i);
                    i--;
                    markersModified = true;
                } else if (marker.start > m_markerRemoveEnd) {
                    // This marker is after the removed segment. Shift it left
                    marker.start -= m_markerRemoveEnd - m_markerRemoveStart;
                    marker.end -= m_markerRemoveEnd - m_markerRemoveStart;
                    markersModified = true;
                }
            }
            if (markersModified) {
                m_markersModel.doReplace(newMarkers);
            }
        }
        if (!markersModified) {
            m_markerRemoveStart = -1;
            m_markers.clear();
        }
    }

    if (m_redo) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta"
                    << m_delta;
        m_undoHelper.reset(new UndoHelper(m_model));
        m_undoHelper->setText(text());
        if (m_ripple)
            m_undoHelper->setHints(UndoHelper::RestoreTracks);
        m_undoHelper->recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
        m_model.trimClipIn(m_trackIndex, m_clipIndex, m_delta, m_ripple, m_rippleAllTracks);
        m_undoHelper->recordAfterState();
    } else {
        Q_ASSERT(m_undoHelper);
        m_undoHelper->recordAfterState();
        m_redo = true;
    }
    MAIN.filterController()->resumeUndoTracking();
}

void TrimClipInCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta" << m_delta;
    Q_ASSERT(m_undoHelper);
    MAIN.filterController()->pauseUndoTracking();
    m_undoHelper->undoChanges();
    if (m_rippleMarkers && m_markerRemoveStart >= 0) {
        m_markersModel.doReplace(m_markers);
    }
    MAIN.filterController()->resumeUndoTracking();
}

bool TrimClipInCommand::mergeWith(const QUndoCommand *other)
{
    const TrimClipInCommand *that = static_cast<const TrimClipInCommand *>(other);
    LOG_DEBUG() << "this clipIndex" << m_clipIndex << "that clipIndex" << that->m_clipIndex;
    if (that->id() != id() || that->m_trackIndex != m_trackIndex || that->m_clipIndex != m_clipIndex
        || that->m_ripple != m_ripple || that->m_rippleAllTracks != m_rippleAllTracks
        || that->m_rippleMarkers != m_rippleMarkers)
        return false;
    Q_ASSERT(m_undoHelper);
    m_undoHelper->recordAfterState();
    m_delta += static_cast<const TrimClipInCommand *>(other)->m_delta;
    return true;
}

TrimClipOutCommand::TrimClipOutCommand(MultitrackModel &model,
                                       MarkersModel &markersModel,
                                       int trackIndex,
                                       int clipIndex,
                                       int delta,
                                       bool ripple,
                                       bool rippleAllTracks,
                                       bool rippleMarkers,
                                       bool redo,
                                       QUndoCommand *parent)
    : TrimCommand(parent)
    , m_model(model)
    , m_markersModel(markersModel)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_delta(delta)
    , m_ripple(ripple)
    , m_rippleAllTracks(rippleAllTracks)
    , m_rippleMarkers(rippleMarkers && m_ripple)
    , m_redo(redo)
{
    setText(QObject::tr("Trim clip out point"));
}

void TrimClipOutCommand::redo()
{
    MAIN.filterController()->pauseUndoTracking();
    if (m_rippleMarkers) {
        // Remove and shift markers as appropriate
        bool markersModified = false;
        m_markers = m_markersModel.getMarkers();
        if (m_markers.size() > 0) {
            auto mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
            QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mlt_index));
            if (track && track->is_valid()) {
                Mlt::Playlist playlist(*track);
                m_markerRemoveStart = playlist.clip_start(m_clipIndex)
                                      + playlist.clip_length(m_clipIndex) - m_delta;
                if (!m_redo) {
                    // For the first redo, the clip has already been trimmed by the timeline dock.
                    // So remove the delta that has already been applied
                    m_markerRemoveStart += m_delta;
                }
                m_markerRemoveEnd = m_markerRemoveStart + m_delta;
            }
        }
        if (m_markers.size() > 0 && m_markerRemoveStart >= 0) {
            QList<Markers::Marker> newMarkers = m_markers;
            for (int i = 0; i < newMarkers.size(); i++) {
                Markers::Marker &marker = newMarkers[i];
                if (marker.start >= m_markerRemoveStart && marker.start < m_markerRemoveEnd) {
                    // This marker is in the removed segment. Remove it
                    newMarkers.removeAt(i);
                    i--;
                    markersModified = true;
                } else if (marker.start >= m_markerRemoveEnd) {
                    // This marker is after the removed segment. Shift it left
                    marker.start -= m_markerRemoveEnd - m_markerRemoveStart;
                    marker.end -= m_markerRemoveEnd - m_markerRemoveStart;
                    markersModified = true;
                }
            }
            if (markersModified) {
                m_markersModel.doReplace(newMarkers);
            }
        }
        if (!markersModified) {
            m_markerRemoveStart = -1;
            m_markers.clear();
        }
    }

    if (m_redo) {
        m_undoHelper.reset(new UndoHelper(m_model));
        m_undoHelper->setText(text());
        if (!m_ripple)
            m_undoHelper->setHints(UndoHelper::SkipXML);
        m_undoHelper->recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
        m_clipIndex
            = m_model.trimClipOut(m_trackIndex, m_clipIndex, m_delta, m_ripple, m_rippleAllTracks);
        m_undoHelper->recordAfterState();
    } else {
        Q_ASSERT(m_undoHelper);
        m_undoHelper->recordAfterState();
        m_redo = true;
    }
    MAIN.filterController()->resumeUndoTracking();
}

void TrimClipOutCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta" << m_delta;
    Q_ASSERT(m_undoHelper);
    MAIN.filterController()->pauseUndoTracking();
    m_undoHelper->undoChanges();
    if (m_rippleMarkers && m_markerRemoveStart >= 0) {
        m_markersModel.doReplace(m_markers);
    }
    MAIN.filterController()->resumeUndoTracking();
}

bool TrimClipOutCommand::mergeWith(const QUndoCommand *other)
{
    const TrimClipOutCommand *that = static_cast<const TrimClipOutCommand *>(other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex || that->m_clipIndex != m_clipIndex
        || that->m_ripple != m_ripple || that->m_rippleAllTracks != m_rippleAllTracks
        || that->m_rippleMarkers != m_rippleMarkers)
        return false;
    Q_ASSERT(m_undoHelper);
    m_undoHelper->recordAfterState();
    m_delta += static_cast<const TrimClipOutCommand *>(other)->m_delta;
    return true;
}

SplitCommand::SplitCommand(MultitrackModel &model,
                           const std::vector<int> &trackIndex,
                           const std::vector<int> &clipIndex,
                           int position,
                           QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(trackIndex)
    , m_clipIndex(clipIndex)
    , m_position(position)
    , m_undoHelper(m_model)
{
    if (m_clipIndex.size() == 1) {
        setText(QObject::tr("Split clip"));
    } else {
        setText(QObject::tr("Split clips"));
    }
    m_undoHelper.setText(text());
}

void SplitCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex[0] << "clipIndex" << m_clipIndex[0] << "position"
                << m_position;
    MAIN.filterController()->pauseUndoTracking();
    for (int i = 0; i < m_trackIndex.size(); i++) {
        if (auto info = m_model.getClipInfo(m_trackIndex[i], m_clipIndex[i])) {
            if (info->producer && info->producer->is_valid())
                m_undoHelper.storeXmlForClip(MLT.ensureHasUuid(*info->producer));
        }
    }
    m_undoHelper.recordBeforeState(QSet<int>(m_trackIndex.begin(), m_trackIndex.end()));
    for (int i = 0; i < m_trackIndex.size(); i++) {
        m_model.splitClip(m_trackIndex[i], m_clipIndex[i], m_position);
    }
    m_undoHelper.recordAfterState();
    MAIN.filterController()->resumeUndoTracking();
}

void SplitCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex[0] << "clipIndex" << m_clipIndex[0] << "position"
                << m_position;
    MAIN.filterController()->pauseUndoTracking();
    m_undoHelper.undoChanges();
    MAIN.filterController()->resumeUndoTracking();
}

FadeInCommand::FadeInCommand(
    MultitrackModel &model, int trackIndex, int clipIndex, int duration, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_duration(qMax(duration, 0))
{
    QModelIndex modelIndex = m_model.index(clipIndex, 0, m_model.index(trackIndex));
    m_previous = model.data(modelIndex, MultitrackModel::FadeInRole).toInt();
    setText(QObject::tr("Adjust fade in"));
}

void FadeInCommand::redo()
{
    m_model.fadeIn(m_trackIndex, m_clipIndex, m_duration);
}

void FadeInCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "duration"
                << m_duration;
    m_model.fadeIn(m_trackIndex, m_clipIndex, m_previous);
}

bool FadeInCommand::mergeWith(const QUndoCommand *other)
{
    const FadeInCommand *that = static_cast<const FadeInCommand *>(other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex || that->m_clipIndex != m_clipIndex
        || (!that->m_duration && m_duration != that->m_duration))
        return false;
    m_duration = static_cast<const FadeInCommand *>(other)->m_duration;
    return true;
}

FadeOutCommand::FadeOutCommand(
    MultitrackModel &model, int trackIndex, int clipIndex, int duration, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_duration(qMax(duration, 0))
{
    QModelIndex modelIndex = m_model.index(clipIndex, 0, m_model.index(trackIndex));
    m_previous = model.data(modelIndex, MultitrackModel::FadeOutRole).toInt();
    setText(QObject::tr("Adjust fade out"));
}

void FadeOutCommand::redo()
{
    m_model.fadeOut(m_trackIndex, m_clipIndex, m_duration);
}

void FadeOutCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "duration"
                << m_duration;
    m_model.fadeOut(m_trackIndex, m_clipIndex, m_previous);
}

bool FadeOutCommand::mergeWith(const QUndoCommand *other)
{
    const FadeOutCommand *that = static_cast<const FadeOutCommand *>(other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex || that->m_clipIndex != m_clipIndex
        || (!that->m_duration && m_duration != that->m_duration))
        return false;
    m_duration = static_cast<const FadeOutCommand *>(other)->m_duration;
    return true;
}

AddTransitionCommand::AddTransitionCommand(TimelineDock &timeline,
                                           int trackIndex,
                                           int clipIndex,
                                           int position,
                                           bool ripple,
                                           QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_timeline(timeline)
    , m_model(*m_timeline.model())
    , m_markersModel(*m_timeline.markersModel())
    , m_trackIndex(trackIndex)
    , m_clipIndex(clipIndex)
    , m_position(position)
    , m_transitionIndex(-1)
    , m_ripple(ripple)
    , m_undoHelper(*m_timeline.model())
    , m_rippleAllTracks(Settings.timelineRippleAllTracks())
    , m_rippleMarkers(Settings.timelineRippleMarkers())
    , m_markerOldStart(-1)
    , m_markerNewStart(-1)
{
    setText(QObject::tr("Add transition"));
    m_undoHelper.setText(text());
}

void AddTransitionCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "position"
                << m_position;

    if (m_rippleMarkers) {
        // Calculate the marker delta before moving anything
        auto mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
        QScopedPointer<Mlt::Producer> track(m_model.tractor()->track(mlt_index));
        if (track && track->is_valid()) {
            Mlt::Playlist playlist(*track);
            m_markerOldStart = playlist.clip_start(m_clipIndex);
            m_markerNewStart = m_position;
        }
    }

    // Ripple-all-tracks can shift clips on other tracks, which the fine-grained diff does not
    // track across tracks; fall back to whole-track restore only then.
    if (m_rippleAllTracks) {
        m_undoHelper.setHints(UndoHelper::RestoreTracks);
    } else {
        // Snapshot the clips the mix re-cuts so undo restores them without parsing the track.
        for (int idx : {m_clipIndex - 1, m_clipIndex, m_clipIndex + 1}) {
            if (auto info = m_model.getClipInfo(m_trackIndex, idx)) {
                if (info->producer && info->producer->is_valid())
                    m_undoHelper.storeXmlForClip(MLT.ensureHasUuid(*info->producer));
            }
        }
    }
    m_undoHelper.recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
    m_transitionIndex
        = m_model.addTransition(m_trackIndex, m_clipIndex, m_position, m_ripple, m_rippleAllTracks);
    LOG_DEBUG() << "m_transitionIndex" << m_transitionIndex;
    m_undoHelper.recordAfterState();

    // Remove and shift markers as appropriate
    bool markersModified = false;
    if (m_transitionIndex >= 0 && m_rippleMarkers && m_markerOldStart >= 0) {
        m_markers = m_markersModel.getMarkers();
        QList<Markers::Marker> newMarkers = m_markers;
        int startDelta = m_markerNewStart - m_markerOldStart;
        for (int i = 0; i < newMarkers.size(); i++) {
            Markers::Marker &marker = newMarkers[i];
            if (marker.start <= m_markerOldStart && marker.start > m_markerNewStart) {
                // This marker is in the overwritten segment. Ignore it
            } else if (marker.start >= m_markerOldStart) {
                // This marker is after the start of the moved segment. Shift it with the move
                marker.start += startDelta;
                marker.end += startDelta;
                markersModified = true;
            }
        }
        if (markersModified) {
            m_markersModel.doReplace(newMarkers);
        }
    }
    if (!markersModified) {
        m_markerOldStart = -1;
        m_markers.clear();
    }
}

void AddTransitionCommand::undo()
{
    if (m_transitionIndex >= 0) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "position"
                    << m_position;
        m_undoHelper.undoChanges();
        m_timeline.setSelection(QList<QPoint>() << QPoint(m_clipIndex, m_trackIndex));

        if (m_rippleMarkers && m_markerOldStart >= 0) {
            m_markersModel.doReplace(m_markers);
        }
    }
}

CreateTransitionCommand::CreateTransitionCommand(MultitrackModel &model,
                                                 int trackIndex,
                                                 int leftIndex,
                                                 int rightIndex,
                                                 int duration,
                                                 bool preserve,
                                                 bool ripple,
                                                 bool rippleAllTracks,
                                                 QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(trackIndex)
    , m_leftIndex(leftIndex)
    , m_rightIndex(rightIndex)
    , m_duration(duration)
    , m_preserve(preserve)
    , m_ripple(ripple)
    , m_rippleAllTracks(ripple && rippleAllTracks)
    , m_undoHelper(model)
{
    setText(QObject::tr("Add transition"));
    m_undoHelper.setText(text());
    m_undoHelper.setHints(UndoHelper::RestoreTracks);
}

void CreateTransitionCommand::redo()
{
    LOG_DEBUG() << m_trackIndex << m_leftIndex << m_rightIndex << m_duration << m_preserve
                << m_ripple << m_rippleAllTracks;
    m_undoHelper.recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
    const auto left = m_model.makeIndex(m_trackIndex, m_leftIndex);
    const int boundary = m_model.data(left, MultitrackModel::StartRole).toInt()
                         + m_model.data(left, MultitrackModel::DurationRole).toInt();
    int rightIndex = m_rightIndex;
    m_transitionIndex = -1;
    if (m_preserve) {
        if (rightIndex > m_leftIndex + 1) {
            if (m_ripple) {
                m_model.removeClip(m_trackIndex, m_leftIndex + 1, m_rippleAllTracks);
            } else if (!m_model.moveClip(m_trackIndex,
                                         m_trackIndex,
                                         rightIndex,
                                         boundary,
                                         false,
                                         false)) {
                LOG_ERROR() << "Failed to close transition gap";
                m_undoHelper.recordAfterState();
                return;
            }
            rightIndex = m_leftIndex + 1;
        }
        // Extend the right clip, then overlap exactly that extension. This avoids mix_out's
        // whole-clip special case when the source in point equals the transition duration.
        m_model.trimClipIn(m_trackIndex, rightIndex, -m_duration, true, false);
        m_transitionIndex
            = m_model.addTransition(m_trackIndex, rightIndex, boundary - m_duration, true, false);
    } else {
        m_transitionIndex = m_model.addTransition(m_trackIndex,
                                                  rightIndex,
                                                  boundary - m_duration,
                                                  m_ripple,
                                                  m_rippleAllTracks);
    }
    m_undoHelper.recordAfterState();
}

void CreateTransitionCommand::undo()
{
    LOG_DEBUG() << m_trackIndex << m_leftIndex << m_rightIndex;
    m_undoHelper.undoChanges();
}

TrimTransitionInCommand::TrimTransitionInCommand(MultitrackModel &model,
                                                 int trackIndex,
                                                 int clipIndex,
                                                 int delta,
                                                 bool redo,
                                                 QUndoCommand *parent)
    : TrimCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_delta(delta)
    , m_notify(false)
    , m_redo(redo)
{
    setText(QObject::tr("Trim transition in point"));
}

void TrimTransitionInCommand::redo()
{
    if (m_redo) {
        MAIN.filterController()->pauseUndoTracking();
        m_model.trimTransitionIn(m_trackIndex, m_clipIndex, m_delta);
        if (m_notify && m_clipIndex >= 0)
            m_model.notifyClipIn(m_trackIndex, m_clipIndex);
        MAIN.filterController()->resumeUndoTracking();
    } else {
        m_redo = true;
    }
}

void TrimTransitionInCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta" << m_delta;
    if (m_clipIndex >= 0) {
        MAIN.filterController()->pauseUndoTracking();
        m_model.trimTransitionIn(m_trackIndex, m_clipIndex, -m_delta);
        m_model.notifyClipIn(m_trackIndex, m_clipIndex);
        m_notify = true;
        MAIN.filterController()->resumeUndoTracking();
    } else
        LOG_WARNING() << "invalid clip index" << m_clipIndex;
}

bool TrimTransitionInCommand::mergeWith(const QUndoCommand *other)
{
    const TrimTransitionInCommand *that = static_cast<const TrimTransitionInCommand *>(other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex || that->m_clipIndex != m_clipIndex)
        return false;
    m_delta += static_cast<const TrimTransitionInCommand *>(other)->m_delta;
    return true;
}

TrimTransitionOutCommand::TrimTransitionOutCommand(MultitrackModel &model,
                                                   int trackIndex,
                                                   int clipIndex,
                                                   int delta,
                                                   bool redo,
                                                   QUndoCommand *parent)
    : TrimCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_delta(delta)
    , m_notify(false)
    , m_redo(redo)
{
    setText(QObject::tr("Trim transition out point"));
}

void TrimTransitionOutCommand::redo()
{
    if (m_redo) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;
        MAIN.filterController()->pauseUndoTracking();
        m_model.trimTransitionOut(m_trackIndex, m_clipIndex, m_delta);
        if (m_notify && m_clipIndex >= 0)
            m_model.notifyClipOut(m_trackIndex, m_clipIndex);
        MAIN.filterController()->resumeUndoTracking();
    } else {
        m_redo = true;
    }
}

void TrimTransitionOutCommand::undo()
{
    if (m_clipIndex >= 0) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta"
                    << m_delta;
        MAIN.filterController()->pauseUndoTracking();
        m_model.trimTransitionOut(m_trackIndex, m_clipIndex, -m_delta);
        m_model.notifyClipOut(m_trackIndex, m_clipIndex);
        m_notify = true;
        MAIN.filterController()->resumeUndoTracking();
    } else
        LOG_WARNING() << "invalid clip index" << m_clipIndex;
}

bool TrimTransitionOutCommand::mergeWith(const QUndoCommand *other)
{
    const TrimTransitionOutCommand *that = static_cast<const TrimTransitionOutCommand *>(other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex || that->m_clipIndex != m_clipIndex)
        return false;
    m_delta += static_cast<const TrimTransitionOutCommand *>(other)->m_delta;
    return true;
}

ResizeTransitionCommand::ResizeTransitionCommand(MultitrackModel &model,
                                                 int trackIndex,
                                                 int transitionIndex,
                                                 int delta,
                                                 bool redo,
                                                 QUndoCommand *parent)
    : TrimCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_transitionIndex(transitionIndex)
    , m_delta(delta)
    , m_redo(redo)
{
    setText(QObject::tr("Resize transition"));
}

void ResizeTransitionCommand::redo()
{
    if (m_redo) {
        MAIN.filterController()->pauseUndoTracking();
        m_model.trimTransitionIn(m_trackIndex, m_transitionIndex - 1, -m_delta);
        m_model.trimTransitionOut(m_trackIndex, m_transitionIndex + 1, -m_delta);
        MAIN.filterController()->resumeUndoTracking();
    } else {
        m_redo = true;
    }
}

void ResizeTransitionCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "transitionIndex" << m_transitionIndex << "delta"
                << m_delta;
    MAIN.filterController()->pauseUndoTracking();
    m_model.trimTransitionIn(m_trackIndex, m_transitionIndex - 1, m_delta);
    m_model.trimTransitionOut(m_trackIndex, m_transitionIndex + 1, m_delta);
    MAIN.filterController()->resumeUndoTracking();
}

bool ResizeTransitionCommand::mergeWith(const QUndoCommand *other)
{
    const ResizeTransitionCommand *that = static_cast<const ResizeTransitionCommand *>(other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex
        || that->m_transitionIndex != m_transitionIndex)
        return false;
    m_delta += that->m_delta;
    return true;
}

AddTransitionByTrimInCommand::AddTransitionByTrimInCommand(TimelineDock &timeline,
                                                           int trackIndex,
                                                           int clipIndex,
                                                           int duration,
                                                           int trimDelta,
                                                           bool redo,
                                                           QUndoCommand *parent)
    : TrimCommand(parent)
    , m_timeline(timeline)
    , m_trackIndex(qBound(0, trackIndex, qMax(timeline.model()->rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_duration(duration)
    , m_trimDelta(trimDelta)
    , m_notify(false)
    , m_redo(redo)
{
    setText(QObject::tr("Add transition"));
}

void AddTransitionByTrimInCommand::redo()
{
    if (m_redo) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta"
                    << m_trimDelta << "duration" << m_duration;
        if (m_trimDelta)
            m_timeline.model()->trimClipIn(m_trackIndex, m_clipIndex + 1, m_trimDelta, false, false);
        m_timeline.model()->addTransitionByTrimIn(m_trackIndex, m_clipIndex, m_duration);
        if (m_notify && m_clipIndex > 0)
            m_timeline.model()->notifyClipOut(m_trackIndex, m_clipIndex - 1);
        m_timeline.setSelection(QList<QPoint>() << QPoint(m_clipIndex + 1, m_trackIndex));
    } else {
        m_redo = true;
    }
}

void AddTransitionByTrimInCommand::undo()
{
    if (m_clipIndex > 0) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta"
                    << m_trimDelta;
        m_timeline.model()->removeTransitionByTrimIn(m_trackIndex, m_clipIndex, -m_trimDelta);
        m_notify = true;
        m_timeline.setSelection(QList<QPoint>() << QPoint(m_clipIndex, m_trackIndex));
    } else
        LOG_WARNING() << "invalid clip index" << m_clipIndex;
}

bool AddTransitionByTrimInCommand::mergeWith(const QUndoCommand *other)
{
    const AddTransitionByTrimInCommand *that = static_cast<const AddTransitionByTrimInCommand *>(
        other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex
        || (that->m_clipIndex != m_clipIndex && m_clipIndex != that->m_clipIndex - 1))
        return false;
    return true;
}

RemoveTransitionByTrimInCommand::RemoveTransitionByTrimInCommand(MultitrackModel &model,
                                                                 int trackIndex,
                                                                 int clipIndex,
                                                                 int delta,
                                                                 QString xml,
                                                                 bool redo,
                                                                 QUndoCommand *parent)
    : TrimCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_delta(delta)
    , m_xml(xml)
    , m_redo(redo)
{
    setText(QObject::tr("Remove transition"));
}

void RemoveTransitionByTrimInCommand::redo()
{
    if (m_redo) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;
        QModelIndex modelIndex = m_model.makeIndex(m_trackIndex, m_clipIndex);
        int n = m_model.data(modelIndex, MultitrackModel::DurationRole).toInt();
        m_model.liftClip(m_trackIndex, m_clipIndex);
        m_model.trimClipIn(m_trackIndex, m_clipIndex + 1, -n, false, false);
        m_model.notifyClipIn(m_trackIndex, m_clipIndex + 1);
    } else {
        m_redo = true;
    }
}

void RemoveTransitionByTrimInCommand::undo()
{
    if (m_clipIndex > 0) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta"
                    << m_delta;
        m_model.addTransitionByTrimOut(m_trackIndex, m_clipIndex - 1, m_delta);
        // Copy properties from old transition to new transition
        auto clipInfo = m_model.getClipInfo(m_trackIndex, m_clipIndex);
        Mlt::Service oldService = Mlt::Producer(MLT.profile(),
                                                "xml-string",
                                                m_xml.toUtf8().constData());
        while (oldService.is_valid()) {
            if (oldService.type() == mlt_service_transition_type) {
                Mlt::Service newService(clipInfo->producer);
                while (newService.is_valid()) {
                    if (newService.type() == mlt_service_transition_type
                        && QString(oldService.get("mlt_service"))
                               == QString(newService.get("mlt_service"))) {
                        Util::copyPublicProperties(newService, oldService);
                        break;
                    }
                    Mlt::Service *tmpNewService = newService.producer();
                    newService = Mlt::Service(*tmpNewService);
                    delete tmpNewService;
                }
            }
            Mlt::Service *tmpOldService = oldService.producer();
            oldService = Mlt::Service(*tmpOldService);
            delete tmpOldService;
        }
        m_model.notifyClipIn(m_trackIndex, m_clipIndex + 1);
    } else
        LOG_WARNING() << "invalid clip index" << m_clipIndex;
}

RemoveTransitionByTrimOutCommand::RemoveTransitionByTrimOutCommand(MultitrackModel &model,
                                                                   int trackIndex,
                                                                   int clipIndex,
                                                                   int delta,
                                                                   QString xml,
                                                                   bool redo,
                                                                   QUndoCommand *parent)
    : TrimCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_delta(delta)
    , m_xml(xml)
    , m_redo(redo)
{
    setText(QObject::tr("Remove transition"));
}

void RemoveTransitionByTrimOutCommand::redo()
{
    if (m_redo) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;
        QModelIndex modelIndex = m_model.makeIndex(m_trackIndex, m_clipIndex);
        int n = m_model.data(modelIndex, MultitrackModel::DurationRole).toInt();
        m_model.liftClip(m_trackIndex, m_clipIndex);
        m_model.trimClipOut(m_trackIndex, m_clipIndex - 1, -n, false, false);
        m_model.notifyClipOut(m_trackIndex, m_clipIndex - 1);
    } else {
        m_redo = true;
    }
}

void RemoveTransitionByTrimOutCommand::undo()
{
    if (m_clipIndex > 0) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta"
                    << m_delta;
        m_model.addTransitionByTrimIn(m_trackIndex, m_clipIndex, m_delta);
        // Copy properties from old transition to new transition
        auto clipInfo = m_model.getClipInfo(m_trackIndex, m_clipIndex);
        Mlt::Service oldService = Mlt::Producer(MLT.profile(),
                                                "xml-string",
                                                m_xml.toUtf8().constData());
        while (oldService.is_valid()) {
            if (oldService.type() == mlt_service_transition_type) {
                Mlt::Service newService(clipInfo->producer);
                while (newService.is_valid()) {
                    if (newService.type() == mlt_service_transition_type
                        && QString(oldService.get("mlt_service"))
                               == QString(newService.get("mlt_service"))) {
                        Util::copyPublicProperties(newService, oldService);
                        break;
                    }
                    Mlt::Service *tmpNewService = newService.producer();
                    newService = Mlt::Service(*tmpNewService);
                    delete tmpNewService;
                }
            }
            Mlt::Service *tmpOldService = oldService.producer();
            oldService = Mlt::Service(*tmpOldService);
            delete tmpOldService;
        }
        m_model.notifyClipOut(m_trackIndex, m_clipIndex - 1);
    } else
        LOG_WARNING() << "invalid clip index" << m_clipIndex;
}

AddTransitionByTrimOutCommand::AddTransitionByTrimOutCommand(MultitrackModel &model,
                                                             int trackIndex,
                                                             int clipIndex,
                                                             int duration,
                                                             int trimDelta,
                                                             bool redo,
                                                             QUndoCommand *parent)
    : TrimCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_duration(duration)
    , m_trimDelta(trimDelta)
    , m_notify(false)
    , m_redo(redo)
{
    setText(QObject::tr("Add transition"));
}

void AddTransitionByTrimOutCommand::redo()
{
    if (m_redo) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta"
                    << m_trimDelta << "duration" << m_duration;
        if (m_trimDelta)
            m_model.trimClipOut(m_trackIndex, m_clipIndex, m_trimDelta, false, false);
        m_model.addTransitionByTrimOut(m_trackIndex, m_clipIndex, m_duration);
        if (m_notify)
            m_model.notifyClipIn(m_trackIndex, m_clipIndex + 2);
    } else {
        m_redo = true;
    }
}

void AddTransitionByTrimOutCommand::undo()
{
    if (m_clipIndex + 2 < m_model.rowCount(m_model.index(m_trackIndex))) {
        LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "delta"
                    << m_trimDelta;
        m_model.removeTransitionByTrimOut(m_trackIndex, m_clipIndex, -m_trimDelta);
        m_notify = true;
    } else
        LOG_WARNING() << "invalid clip index" << m_clipIndex;
}

bool AddTransitionByTrimOutCommand::mergeWith(const QUndoCommand *other)
{
    const AddTransitionByTrimOutCommand *that = static_cast<const AddTransitionByTrimOutCommand *>(
        other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex || that->m_clipIndex != m_clipIndex)
        return false;
    return true;
}

AddTrackCommand::AddTrackCommand(MultitrackModel &model, bool isVideo, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_isVideo(isVideo)
{
    if (isVideo)
        setText(QObject::tr("Add video track"));
    else
        setText(QObject::tr("Add audio track"));
}

void AddTrackCommand::redo()
{
    LOG_DEBUG() << (m_isVideo ? "video" : "audio");
    if (m_isVideo)
        m_trackIndex = m_model.addVideoTrack();
    else
        m_trackIndex = m_model.addAudioTrack();
    int mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
    std::unique_ptr<Mlt::Multitrack> multitrack(m_model.tractor()->multitrack());
    if (!multitrack || !multitrack->is_valid())
        return;
    std::unique_ptr<Mlt::Producer> producer(multitrack->track(mlt_index));
    if (producer && producer->is_valid()) {
        if (m_uuid.isNull()) {
            m_uuid = MLT.ensureHasUuid(*producer);
        } else {
            MLT.setUuid(*producer, m_uuid);
        }
    }
}

void AddTrackCommand::undo()
{
    LOG_DEBUG() << (m_isVideo ? "video" : "audio") << m_uuid;
    m_model.removeTrack(m_trackIndex);
}

InsertTrackCommand::InsertTrackCommand(MultitrackModel &model,
                                       int trackIndex,
                                       TrackType trackType,
                                       QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_trackType(trackType)
{
    if (trackType != AudioTrackType && trackType != VideoTrackType) {
        m_trackType = model.trackList().size() > 0 ? model.trackList().at(m_trackIndex).type
                                                   : VideoTrackType;
    }
    if (m_trackType == AudioTrackType)
        setText(QObject::tr("Insert audio track"));
    else if (m_trackType == VideoTrackType)
        setText(QObject::tr("Insert video track"));
}

void InsertTrackCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "type"
                << (m_trackType == AudioTrackType ? "audio" : "video");
    m_model.insertTrack(m_trackIndex, m_trackType);
    int mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
    std::unique_ptr<Mlt::Multitrack> multitrack(m_model.tractor()->multitrack());
    if (!multitrack || !multitrack->is_valid())
        return;
    std::unique_ptr<Mlt::Producer> producer(multitrack->track(mlt_index));
    if (producer && producer->is_valid()) {
        if (m_uuid.isNull()) {
            m_uuid = MLT.ensureHasUuid(*producer);
        } else {
            MLT.setUuid(*producer, m_uuid);
        }
    }
}

void InsertTrackCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "type"
                << (m_trackType == AudioTrackType ? "audio" : "video");
    m_model.removeTrack(m_trackIndex);
}

RemoveTrackCommand::RemoveTrackCommand(MultitrackModel &model, int trackIndex, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_trackType(model.trackList().at(m_trackIndex).type)
    , m_undoHelper(model)
{
    if (m_trackType == AudioTrackType)
        setText(QObject::tr("Remove audio track"));
    else if (m_trackType == VideoTrackType)
        setText(QObject::tr("Remove video track"));
    m_undoHelper.setText(text());

    // Get the track as MLT playlist.
    int mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
    QScopedPointer<Mlt::Producer> producer(m_model.tractor()->track(mlt_index));
    if (producer && producer->is_valid()) {
        // Save track name.
        m_trackName = QString::fromUtf8(producer->get(kTrackNameProperty));
        // Save producer UUID.
        m_uuid = MLT.ensureHasUuid(*producer);
        // Save the track filters.
        if (producer->filter_count() > 0) {
            m_filtersProducer.reset(new Mlt::Producer(MLT.profile(), "color"));
            if (m_filtersProducer->is_valid())
                MLT.copyFilters(*producer, *m_filtersProducer);
        }
    }
}

void RemoveTrackCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "type"
                << (m_trackType == AudioTrackType ? "audio" : "video");
    m_undoHelper.setHints(UndoHelper::RestoreTracks);
    m_undoHelper.recordBeforeState({m_trackIndex});
    int mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
    QScopedPointer<Mlt::Producer> producer(m_model.tractor()->track(mlt_index));
    Mlt::Playlist playlist(*producer);
    for (int i = 0; i < playlist.count(); ++i) {
        if (!playlist.is_blank(i))
            emit m_model.removing(playlist.get_clip(i));
    }
    playlist.clear();
    m_undoHelper.recordAfterState();
    m_model.removeTrack(m_trackIndex);
}

void RemoveTrackCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "type"
                << (m_trackType == AudioTrackType ? "audio" : "video");
    m_model.insertTrack(m_trackIndex, m_trackType);
    m_model.setTrackName(m_trackIndex, m_trackName);

    // Restore track contents from UndoHelper.
    m_undoHelper.undoChanges();

    // Re-attach filters.
    int mlt_index = m_model.trackList().at(m_trackIndex).mlt_index;
    QScopedPointer<Mlt::Producer> producer(m_model.tractor()->track(mlt_index));
    Mlt::Playlist playlist(*producer);
    if (playlist.is_valid() && m_filtersProducer && m_filtersProducer->is_valid()) {
        MLT.setUuid(playlist, m_uuid);
        MLT.copyFilters(*m_filtersProducer, playlist);
        QModelIndex modelIndex = m_model.index(m_trackIndex);
        emit m_model.dataChanged(modelIndex,
                                 modelIndex,
                                 QVector<int>() << MultitrackModel::IsFilteredRole);
    }
}

MoveTrackCommand::MoveTrackCommand(MultitrackModel &model,
                                   int fromTrackIndex,
                                   int toTrackIndex,
                                   QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_fromTrackIndex(qBound(0, fromTrackIndex, qMax(model.rowCount() - 1, 0)))
    , m_toTrackIndex(qBound(0, toTrackIndex, qMax(model.rowCount() - 1, 0)))
{
    if (m_toTrackIndex > m_fromTrackIndex)
        setText(QObject::tr("Move track down"));
    else
        setText(QObject::tr("Move track up"));
}

void MoveTrackCommand::redo()
{
    LOG_DEBUG() << "fromTrackIndex" << m_fromTrackIndex << "toTrackIndex" << m_toTrackIndex;
    m_model.moveTrack(m_fromTrackIndex, m_toTrackIndex);
}

void MoveTrackCommand::undo()
{
    LOG_DEBUG() << "fromTrackIndex" << m_fromTrackIndex << "toTrackIndex" << m_toTrackIndex;
    m_model.moveTrack(m_toTrackIndex, m_fromTrackIndex);
}

ChangeBlendModeCommand::ChangeBlendModeCommand(Mlt::Transition &transition,
                                               const QString &propertyName,
                                               const QString &mode,
                                               QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_transition(transition)
    , m_propertyName(propertyName)
    , m_newMode(mode)
{
    setText(QObject::tr("Change track blend mode"));
    m_oldMode = m_transition.get(m_propertyName.toLatin1().constData());
}

void ChangeBlendModeCommand::redo()
{
    LOG_DEBUG() << "mode" << m_propertyName << m_newMode;
    if (!m_newMode.isEmpty()) {
        m_transition.set("disable", 0);
        m_transition.set(m_propertyName.toLatin1().constData(), m_newMode.toUtf8().constData());
    } else {
        m_transition.set("disable", 1);
    }
    MLT.refreshConsumer();
    emit modeChanged(m_newMode);
}

void ChangeBlendModeCommand::undo()
{
    LOG_DEBUG() << "mode" << m_propertyName << m_newMode;
    if (!m_oldMode.isEmpty()) {
        m_transition.set("disable", 0);
        m_transition.set(m_propertyName.toLatin1().constData(), m_oldMode.toUtf8().constData());
    } else {
        m_transition.set("disable", 1);
    }
    MLT.refreshConsumer();
    emit modeChanged(m_oldMode);
}

ChangeTransitionPropertyCommand::ChangeTransitionPropertyCommand(int trackIndex,
                                                                 const QString &propertyName,
                                                                 double value,
                                                                 const QString &text,
                                                                 bool mergeable,
                                                                 QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_trackIndex(trackIndex)
    , m_propertyName(propertyName)
    , m_newValue(value)
    , m_oldValue(value)
    , m_mergeable(mergeable)
{
    setText(text);
    QScopedPointer<Mlt::Transition> transition(getMixTransitionByTrackIndex(m_trackIndex));
    if (transition && transition->is_valid()) {
        m_oldValue = transition->get_double(m_propertyName.toLatin1().constData());
    }
}

void ChangeTransitionPropertyCommand::redo()
{
    LOG_DEBUG() << "property" << m_propertyName << m_newValue;
    QScopedPointer<Mlt::Transition> transition(getMixTransitionByTrackIndex(m_trackIndex));
    if (!transition || !transition->is_valid()) {
        LOG_WARNING() << "Could not find mix transition for track" << m_trackIndex;
        return;
    }
    transition->set(m_propertyName.toLatin1().constData(), m_newValue);
    MLT.refreshConsumer();
    emit valueChanged(m_newValue);
}

void ChangeTransitionPropertyCommand::undo()
{
    LOG_DEBUG() << "property" << m_propertyName << m_oldValue;
    QScopedPointer<Mlt::Transition> transition(getMixTransitionByTrackIndex(m_trackIndex));
    if (!transition || !transition->is_valid()) {
        LOG_WARNING() << "Could not find mix transition for track" << m_trackIndex;
        return;
    }
    transition->set(m_propertyName.toLatin1().constData(), m_oldValue);
    MLT.refreshConsumer();
    emit valueChanged(m_oldValue);
}

bool ChangeTransitionPropertyCommand::mergeWith(const QUndoCommand *other)
{
    const ChangeTransitionPropertyCommand *that
        = static_cast<const ChangeTransitionPropertyCommand *>(other);
    if (!m_mergeable || !that->m_mergeable || that->id() != id()
        || that->m_trackIndex != m_trackIndex || that->m_propertyName != m_propertyName) {
        return false;
    }
    m_newValue = that->m_newValue;
    return true;
}

ChangeDuckThresholdCommand::ChangeDuckThresholdCommand(int trackIndex,
                                                       double value,
                                                       bool enabled,
                                                       const QString &text,
                                                       bool isToggle,
                                                       QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_trackIndex(trackIndex)
    , m_enabled(enabled)
    , m_isToggle(isToggle)
    , m_newValue(value)
    , m_oldValue(value)
    , m_oldRealValue(0.0)
{
    setText(text.isEmpty() ? QObject::tr("Change track duck threshold") : text);
    QScopedPointer<Mlt::Transition> transition(getMixTransitionByTrackIndex(m_trackIndex));
    if (transition && transition->is_valid()) {
        if (transition->property_exists(kShotcutDuckThresholdProperty))
            m_oldValue = transition->get_double(kShotcutDuckThresholdProperty);
        else
            m_oldValue = transition->get_double("duck_threshold");
        m_oldRealValue = transition->get_double("duck_threshold");
    }
}

void ChangeDuckThresholdCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "value" << m_newValue;
    QScopedPointer<Mlt::Transition> transition(getMixTransitionByTrackIndex(m_trackIndex));
    if (!transition || !transition->is_valid())
        return;
    transition->set(kShotcutDuckEnabledProperty, m_enabled ? 1 : 0);
    transition->set(kShotcutDuckThresholdProperty, m_newValue);
    transition->set("duck_threshold", m_enabled ? m_newValue : 0.0);
    MLT.refreshConsumer();
    emit valueChanged(m_newValue);
}

void ChangeDuckThresholdCommand::undo()
{
    QScopedPointer<Mlt::Transition> transition(getMixTransitionByTrackIndex(m_trackIndex));
    if (!transition || !transition->is_valid())
        return;
    const bool oldEnabled = transition->property_exists(kShotcutDuckEnabledProperty)
                                ? transition->get_int(kShotcutDuckEnabledProperty) != 0
                                : !qFuzzyIsNull(m_oldRealValue);
    transition->set(kShotcutDuckEnabledProperty, oldEnabled ? 1 : 0);
    transition->set(kShotcutDuckThresholdProperty, m_oldValue);
    transition->set("duck_threshold", oldEnabled ? m_oldRealValue : 0.0);
    MLT.refreshConsumer();
    emit valueChanged(m_oldValue);
}

bool ChangeDuckThresholdCommand::mergeWith(const QUndoCommand *other)
{
    const ChangeDuckThresholdCommand *that = static_cast<const ChangeDuckThresholdCommand *>(other);
    if (m_isToggle || that->m_isToggle || that->id() != id() || that->m_trackIndex != m_trackIndex
        || that->m_enabled != m_enabled)
        return false;
    m_newValue = that->m_newValue;
    return true;
}

UpdateCommand::UpdateCommand(
    TimelineDock &timeline, int trackIndex, int clipIndex, int position, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_timeline(timeline)
    , m_trackIndex(trackIndex)
    , m_clipIndex(clipIndex)
    , m_position(position)
    , m_isFirstRedo(true)
    , m_undoHelper(*timeline.model())
    , m_ripple(Settings.timelineRipple())
    , m_rippleAllTracks(Settings.timelineRippleAllTracks())
{
    setText(QObject::tr("Change clip properties"));
    m_undoHelper.setText(text());
    m_undoHelper.recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
    auto info = timeline.model()->getClipInfo(m_trackIndex, m_clipIndex);
    if (info && info->producer && info->producer->is_valid())
        m_uuid = MLT.ensureHasUuid(*info->producer);
}

void UpdateCommand::setXmlAfter(const QString &xml)
{
    m_xmlAfter = xml;
}

void UpdateCommand::setPosition(int trackIndex, int clipIndex, int position)
{
    if (trackIndex >= 0)
        m_trackIndex = trackIndex;
    if (clipIndex >= 0)
        m_clipIndex = clipIndex;
    if (position >= 0)
        m_position = position;
    m_undoHelper.recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
}

void UpdateCommand::setRipple(bool ripple, bool rippleAllTracks)
{
    m_ripple = ripple;
    m_rippleAllTracks = rippleAllTracks;
    m_undoHelper.recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
}

void UpdateCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "position"
                << m_position;
    if (!m_isFirstRedo)
        m_undoHelper.recordBeforeState(m_rippleAllTracks ? QSet<int>() : QSet<int>{m_trackIndex});
    Mlt::Producer clip(MLT.profile(), "xml-string", m_xmlAfter.toUtf8().constData());
    if (!m_uuid.isNull())
        MLT.setUuid(clip, m_uuid);
    if (m_ripple) {
        m_timeline.model()->removeClip(m_trackIndex, m_clipIndex, m_rippleAllTracks);
        m_timeline.model()->insertClip(m_trackIndex, clip, m_position, m_rippleAllTracks, false);
    } else {
        m_timeline.model()->liftClip(m_trackIndex, m_clipIndex);
        m_timeline.model()->overwrite(m_trackIndex, clip, m_position, false);
    }
    m_undoHelper.recordAfterState();
}

void UpdateCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "position"
                << m_position;
    m_undoHelper.undoChanges();
    m_timeline.setSelection(QList<QPoint>() << QPoint(m_clipIndex, m_trackIndex));
    m_isFirstRedo = false;
}

DetachAudioCommand::DetachAudioCommand(TimelineDock &timeline,
                                       int trackIndex,
                                       int clipIndex,
                                       int position,
                                       const QString &xml,
                                       QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_timeline(timeline)
    , m_trackIndex(qBound(0, trackIndex, qMax(timeline.model()->rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_position(position)
    , m_targetTrackIndex(-1)
    , m_xml(xml)
    , m_undoHelper(*timeline.model())
    , m_trackAdded(false)
{
    setText(QObject::tr("Detach Audio"));
    m_undoHelper.setText(text());
}

void DetachAudioCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "position"
                << m_position;
    Mlt::Producer audioClip(MLT.profile(), "xml-string", m_xml.toUtf8().constData());
    Mlt::Producer videoClip(MLT.profile(), "xml-string", m_xml.toUtf8().constData());
    int groupNumber = -1;
    if (audioClip.is_valid() && videoClip.is_valid()) {
        auto model = m_timeline.model();

        // Save the group number if it exists
        {
            auto videoClipInfo = model->getClipInfo(m_trackIndex, m_clipIndex);
            if (videoClipInfo && videoClipInfo->cut
                && videoClipInfo->cut->property_exists(kShotcutGroupProperty)) {
                groupNumber = videoClipInfo->cut->get_int(kShotcutGroupProperty);
            }
        }

        // Disable audio on the video clip.
        videoClip.set("astream", -1);
        videoClip.set("audio_index", -1);
        // Remove audio filters from the video clip.
        for (int i = 0; i < videoClip.filter_count(); i++) {
            Mlt::Filter *filter = videoClip.filter(i);
            if (Util::isUserFilter(filter)) {
                QmlMetadata *newMeta = MAIN.filterController()->metadataForService(filter);
                if (newMeta && newMeta->isAudio()) {
                    videoClip.detach(*filter);
                    i--;
                }
            }
            delete filter;
        }

        // Disable video on the audio clip.
        audioClip.set("vstream", -1);
        audioClip.set("video_index", -1);
        // Remove video filters from the audio clip.
        for (int i = 0; i < audioClip.filter_count(); i++) {
            Mlt::Filter *filter = audioClip.filter(i);
            if (Util::isUserFilter(filter)) {
                QmlMetadata *newMeta = MAIN.filterController()->metadataForService(filter);
                if (newMeta && !newMeta->isAudio()) {
                    audioClip.detach(*filter);
                    i--;
                }
            }
            delete filter;
        }

        // Add an audio track if needed.
        int n = model->trackList().size();
        for (int i = 0; i < n; i++) {
            QScopedPointer<Mlt::Producer> track(
                model->tractor()->track(model->trackList()[i].mlt_index));
            if (!track->is_valid())
                continue;
            if (track->get(kAudioTrackProperty)) {
                Mlt::Playlist playlist(*track.data());
                int out = videoClip.get_playtime() - 1;
                // If the audio track is blank in the target region.
                if (playlist.is_blank_at(m_position) && playlist.is_blank_at(m_position + out)
                    && playlist.get_clip_index_at(m_position)
                           == playlist.get_clip_index_at(m_position + out)) {
                    // Save the target track index.
                    m_targetTrackIndex = i;
                    break;
                }
            }
        }
        if (m_targetTrackIndex == -1) {
            // No target audio track
            m_targetTrackIndex = model->addAudioTrack();
            m_trackAdded = m_targetTrackIndex > -1;
        }

        if (m_targetTrackIndex > -1) {
            // Set the producer UUID on the new track.
            int mlt_index = model->trackList().at(m_targetTrackIndex).mlt_index;
            std::unique_ptr<Mlt::Multitrack> multitrack(model->tractor()->multitrack());
            if (multitrack && !multitrack->is_valid()) {
                std::unique_ptr<Mlt::Producer> producer(multitrack->track(mlt_index));
                if (producer && producer->is_valid()) {
                    if (m_uuid.isNull()) {
                        m_uuid = MLT.ensureHasUuid(*producer);
                    } else {
                        MLT.setUuid(*producer, m_uuid);
                    }
                }
            }
            m_undoHelper.recordBeforeState({m_trackIndex, m_targetTrackIndex});
            // Add the clip to the new audio track.
            model->overwrite(m_targetTrackIndex, audioClip, m_position, false);
            // Replace the original clip with the video only clip
            model->overwrite(m_trackIndex, videoClip, m_position, false);
            // Restore the video clip group
            if (groupNumber >= 0) {
                auto videoClipInfo = model->getClipInfo(m_trackIndex, m_clipIndex);
                if (videoClipInfo && videoClipInfo->cut) {
                    videoClipInfo->cut->set(kShotcutGroupProperty, groupNumber);
                }
            }
            m_undoHelper.recordAfterState();
            QModelIndex modelIndex = model->makeIndex(m_trackIndex, m_clipIndex);
            emit model->dataChanged(modelIndex,
                                    modelIndex,
                                    QVector<int>() << MultitrackModel::AudioIndexRole
                                                   << MultitrackModel::GroupRole);
            m_timeline.setSelection(QList<QPoint>() << QPoint(m_clipIndex, m_trackIndex));
        }
    }
}

void DetachAudioCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "position"
                << m_position;
    auto model = m_timeline.model();
    m_undoHelper.undoChanges();
    if (m_trackAdded) {
        // Remove the new audio track.
        model->removeTrack(m_targetTrackIndex);
        m_targetTrackIndex = -1;
    }
    Mlt::Producer originalClip(MLT.profile(), "xml-string", m_xml.toUtf8().constData());
    model->overwrite(m_trackIndex, originalClip, m_position, true);
    QModelIndex modelIndex = model->makeIndex(m_trackIndex, m_clipIndex);
    emit model->dataChanged(modelIndex,
                            modelIndex,
                            QVector<int>()
                                << MultitrackModel::AudioIndexRole
                                << MultitrackModel::AudioLevelsRole << MultitrackModel::GroupRole);
    m_timeline.setSelection(QList<QPoint>() << QPoint(m_clipIndex, m_trackIndex));
}

ReplaceCommand::ReplaceCommand(
    MultitrackModel &model, int trackIndex, int clipIndex, const QString &xml, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_xml(xml)
    , m_isFirstRedo(true)
    , m_undoHelper(model)
{
    setText(QObject::tr("Replace timeline clip"));
    m_undoHelper.setText(text());
    m_undoHelper.recordBeforeState({m_trackIndex});
}

void ReplaceCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;
    if (!m_isFirstRedo)
        m_undoHelper.recordBeforeState({m_trackIndex});
    Mlt::Producer clip(MLT.profile(), "xml-string", m_xml.toUtf8().constData());
    m_model.replace(m_trackIndex, m_clipIndex, clip);
    m_undoHelper.recordAfterState();
}

void ReplaceCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex;
    m_undoHelper.undoChanges();
    m_isFirstRedo = false;
}

AlignClipsCommand::AlignClipsCommand(MultitrackModel &model, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_undoHelper(m_model)
    , m_redo(false)
{
    // recordBeforeState() is deferred to redo(), once addAlignment() has populated
    // m_alignments and a precise track scope can be computed instead of scanning the
    // whole project.
    setText(QObject::tr("Align clips to reference track"));
    m_undoHelper.setText(text());
}

void AlignClipsCommand::addAlignment(QUuid uuid, int offset, double speed)
{
    Alignment alignment;
    alignment.uuid = uuid;
    alignment.offset = offset;
    alignment.speed = speed;
    m_alignments.append(alignment);
}

void AlignClipsCommand::redo()
{
    LOG_DEBUG() << "Alignment Clips:" << m_alignments.size();
    if (!m_redo) {
        // Alignment only repositions a clip within its own track, so the scope is just the
        // tracks the aligned clips currently live on.
        QSet<int> scope;
        for (auto &alignment : m_alignments) {
            int trackIndex, clipIndex;
            if (m_model.findClipByUuid(alignment.uuid, trackIndex, clipIndex))
                scope << trackIndex;
        }
        m_undoHelper.setHints(UndoHelper::RestoreTracks);
        m_undoHelper.recordBeforeState(scope);
    }
    struct ClipItem
    {
        Mlt::Producer *clip;
        int track;
        int start;
    };
    QVector<ClipItem> clipMemory;

    // Remove all the clips and remember them.
    for (auto &alignment : m_alignments) {
        int trackIndex, clipIndex;
        auto info = m_model.findClipByUuid(alignment.uuid, trackIndex, clipIndex);
        if (!info || !info->cut || !info->cut->is_valid()) {
            continue;
        }
        ClipItem item;
        if (alignment.speed != 1.0) {
            double warpspeed = Util::GetSpeedFromProducer(info->producer) * alignment.speed;
            QString filename = Util::GetFilenameFromProducer(info->producer, false);
            QString s = QStringLiteral("%1:%2:%3").arg("timewarp").arg(warpspeed).arg(filename);
            item.clip = new Mlt::Producer(MLT.profile(), s.toUtf8().constData());
            if (!item.clip || !item.clip->is_valid()) {
                delete item.clip;
                continue;
            }
            Util::passProducerProperties(info->producer, item.clip);
            Util::updateCaption(item.clip);
            int length = qRound(info->producer->get_length() / alignment.speed);
            int in = qRound(info->cut->get_in() / alignment.speed);
            int out = qRound(info->cut->get_out() / alignment.speed);
            item.clip->set("length", item.clip->frames_to_time(length, mlt_time_clock));
            item.clip->set_in_and_out(in, out);
            MLT.copyFilters(*info->producer, *item.clip);
        } else {
            item.clip = new Mlt::Producer(info->cut);
        }
        item.track = trackIndex;
        item.start = alignment.offset;
        clipMemory.append(item);
        m_model.liftClip(trackIndex, clipIndex);
    }

    // Place all the clips back in the new spot.
    for (auto &item : clipMemory) {
        m_model.overwrite(item.track, *item.clip, item.start, false, false);
        delete item.clip;
    }

    if (!m_redo) {
        m_redo = true;
        m_undoHelper.recordAfterState();
    }
}

void AlignClipsCommand::undo()
{
    m_undoHelper.undoChanges();
}

ApplyFiltersCommand::ApplyFiltersCommand(MultitrackModel &model,
                                         const QString &filterProducerXml,
                                         QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_xml(filterProducerXml)
{
    setText(QObject::tr("Apply copied filters"));
}

void ApplyFiltersCommand::addClip(int trackIndex, int clipIndex)
{
    auto clipInfo = m_model.getClipInfo(trackIndex, clipIndex);
    if (clipInfo && clipInfo->producer && !clipInfo->cut->is_blank()) {
        ClipPosition position(trackIndex, clipIndex);
        m_prevFilters.insert(position, MLT.XML(clipInfo->producer));
    }
}

void ApplyFiltersCommand::redo()
{
    LOG_DEBUG() << "clips:" << m_prevFilters.size();

    Mlt::Producer filtersProducer(MLT.profile(), "xml-string", m_xml.toUtf8().constData());
    if (!filtersProducer.is_valid() || filtersProducer.filter_count() < 1
        || !filtersProducer.get_int(kShotcutFiltersClipboard)) {
        LOG_ERROR() << "Invalid filters producer";
        return;
    }

    // Get the metadata for all the applied filters
    QList<QmlMetadata *> m_applyMeta;
    for (int i = 0; i < filtersProducer.filter_count(); i++) {
        Mlt::Filter *filter = filtersProducer.filter(i);
        if (Util::isUserFilter(filter)) {
            m_applyMeta.append(MAIN.filterController()->metadataForService(filter));
        }
        delete filter;
    }

    for (auto &clip : m_prevFilters.keys()) {
        auto clipInfo = m_model.getClipInfo(clip.trackIndex, clip.clipIndex);
        if (clipInfo && clipInfo->producer) {
            // Remove any filters that would be duplicated by the new filters
            for (int i = 0; i < clipInfo->producer->filter_count(); i++) {
                Mlt::Filter *filter = clipInfo->producer->filter(i);
                if (Util::isUserFilter(filter)) {
                    QmlMetadata *currentMeta = MAIN.filterController()->metadataForService(filter);
                    for (int j = 0; j < m_applyMeta.size(); j++) {
                        if (m_applyMeta[j] == currentMeta) {
                            clipInfo->producer->detach(*filter);
                            i--;
                            break;
                        }
                    }
                }
                delete filter;
            }
            // Apply the new filters
            MLT.pasteFilters(clipInfo->producer, &filtersProducer);
            // Report that the filters have changed.
            m_model.filterAddedOrRemoved(clipInfo->producer);
        } else {
            LOG_ERROR() << "Unable to find clip" << clip.trackIndex << clip.clipIndex;
        }
    }
}

void ApplyFiltersCommand::undo()
{
    LOG_DEBUG() << "clips:" << m_prevFilters.size();
    for (auto &clip : m_prevFilters.keys()) {
        auto clipInfo = m_model.getClipInfo(clip.trackIndex, clip.clipIndex);
        if (clipInfo && clipInfo->producer) {
            // Remove existing filters
            for (int i = 0; i < clipInfo->producer->filter_count(); i++) {
                Mlt::Filter *filter = clipInfo->producer->filter(i);
                if (Util::isUserFilter(filter)) {
                    clipInfo->producer->detach(*filter);
                    i--;
                }
                delete filter;
            }
            // Copy the previous filters
            Mlt::Producer previousProducer(MLT.profile(),
                                           "xml-string",
                                           m_prevFilters[clip].toUtf8().constData());
            if (previousProducer.is_valid()) {
                // Apply the previous filters
                MLT.pasteFilters(clipInfo->producer, &previousProducer);
                // Report that the filters have changed.
                m_model.filterAddedOrRemoved(clipInfo->producer);
            } else {
                LOG_ERROR() << "Unable to restore previous producer";
            }
        } else {
            LOG_ERROR() << "Unable to find clip" << clip.trackIndex << clip.clipIndex;
        }
    }
}

ChangeGainCommand::ChangeGainCommand(
    MultitrackModel &model, int trackIndex, int clipIndex, double gain, QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_clipIndex(clipIndex)
    , m_gain(gain)
{
    QModelIndex modelIndex = m_model.index(clipIndex, 0, m_model.index(trackIndex));
    m_previous = model.data(modelIndex, MultitrackModel::GainRole).toInt();
    setText(QObject::tr("Adjust gain/volume"));
}

void ChangeGainCommand::redo()
{
    m_model.changeGain(m_trackIndex, m_clipIndex, m_gain);
}

void ChangeGainCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "clipIndex" << m_clipIndex << "gain" << m_gain;
    m_model.changeGain(m_trackIndex, m_clipIndex, m_previous);
}

bool ChangeGainCommand::mergeWith(const QUndoCommand *other)
{
    const ChangeGainCommand *that = static_cast<const ChangeGainCommand *>(other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex || that->m_clipIndex != m_clipIndex
        || (!that->m_gain && m_gain != that->m_gain))
        return false;
    m_gain = static_cast<const ChangeGainCommand *>(other)->m_gain;
    return true;
}

ChangeTrackGainCommand::ChangeTrackGainCommand(MultitrackModel &model,
                                               int trackIndex,
                                               double gain,
                                               QUndoCommand *parent)
    : QUndoCommand(parent)
    , m_model(model)
    , m_trackIndex(qBound(0, trackIndex, qMax(model.rowCount() - 1, 0)))
    , m_gain(gain)
    , m_previous(model.data(model.index(trackIndex), MultitrackModel::GainRole).toDouble())
{
    setText(QObject::tr("Adjust track gain/volume"));
}

void ChangeTrackGainCommand::redo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "gain" << m_gain;
    m_model.setTrackGain(m_trackIndex, m_gain);
}

void ChangeTrackGainCommand::undo()
{
    LOG_DEBUG() << "trackIndex" << m_trackIndex << "gain" << m_previous;
    m_model.setTrackGain(m_trackIndex, m_previous);
}

bool ChangeTrackGainCommand::mergeWith(const QUndoCommand *other)
{
    const ChangeTrackGainCommand *that = static_cast<const ChangeTrackGainCommand *>(other);
    if (that->id() != id() || that->m_trackIndex != m_trackIndex)
        return false;
    m_gain = that->m_gain;
    return true;
}

} // namespace Timeline

#include "moc_timelinecommands.cpp"
