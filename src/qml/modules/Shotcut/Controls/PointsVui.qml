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
import QtQuick
import Shotcut.Controls as Shotcut

Shotcut.VuiBase {
    id: root

    property var points: []
    property real zoom: (video.zoom > 0) ? video.zoom : 1

    Component.onCompleted: {
        if (points && points.length > 1)
            application.showStatusMessage(qsTr('Hold Shift while dragging any point to drag all points'));
        else
            application.showStatusMessage(qsTr('Drag the point handle to adjust its position'));
        videoItem.enabled = filter.get('disable') !== '1';
    }

    Item {
        anchors.fill: parent
        clip: true

        Item {
            id: videoItem

            x: video.rect.x - video.offset.x
            y: video.rect.y - video.offset.y
            width: video.rect.width
            height: video.rect.height
            scale: zoom

            Shotcut.PointHandles {
                id: pointHandles

                anchors.fill: parent
                points: root.points
                zoom: root.zoom
            }
        }
    }

    Connections {
        function onChanged() {
            videoItem.enabled = filter.get('disable') !== '1';
        }

        target: filter
    }
}
