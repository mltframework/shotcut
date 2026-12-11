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

#ifndef SHOTCUT_API_APIUTIL_H
#define SHOTCUT_API_APIUTIL_H

#include <QString>
#include <QVariantMap>

#include <memory>

namespace Mlt {
class ClipInfo;
class Producer;
} // namespace Mlt

namespace Shotcut {
namespace Api {

// Session-stable identifier for a clip or blank; matches TimelineDock::selectionUuids().
QString clipId(Mlt::ClipInfo &info);
QString producerId(Mlt::Producer &producer);

// Common fields for any producer: id, name, service, resource, in, out, duration, length.
QVariantMap producerSnapshot(Mlt::Producer *producer);
QVariantMap producerProperties(Mlt::Producer *producer);
bool applyProducerProperties(Mlt::Producer &producer,
                             const QVariantMap &properties,
                             QString &errorMessage);
std::unique_ptr<Mlt::Producer> changeProducerSpeed(Mlt::Producer &producer,
                                                   double speed,
                                                   QString &errorMessage);
int playlistClipIndex(const QString &id);

std::unique_ptr<Mlt::Producer> prepareMedia(const QVariantMap &options,
                                            QString &errorCode,
                                            QString &errorMessage);

} // namespace Api
} // namespace Shotcut

#endif // SHOTCUT_API_APIUTIL_H
