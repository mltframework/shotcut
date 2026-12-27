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

Item {
    id: root

    property var points: []
    property real zoom: (video.zoom > 0) ? video.zoom : 1
    property rect referenceRect: Qt.rect(0, 0, profile.width, profile.height)
    property point avoidCenter: Qt.point(-1e9, -1e9)
    property int handleSize: Math.max(Math.round(20 / zoom), 8)
    property real handleOffset: handleSize / 2
    property real avoidOffset: handleSize * 0.95
    property int borderSize: Math.max(Math.round(1.5 / zoom), 1)
    property color handleColor: 'white'
    property color borderColor: 'black'
    property int snapMargin: 10
    property bool blockUpdate: false

    visible: points && points.length > 0

    function getPosition() {
        return Math.max(producer.position - (filter.in - producer.in), 0);
    }

    function isSimpleKeyframesActive(position) {
        return position <= 0 || (position >= (filter.animateIn - 1) && position <= (filter.duration - filter.animateOut)) || position >= (filter.duration - 1);
    }

    function startSlot(prop) {
        return '_shotcut:pointStart:' + prop;
    }

    function middleSlot(prop) {
        return '_shotcut:pointMiddle:' + prop;
    }

    function endSlot(prop) {
        return '_shotcut:pointEnd:' + prop;
    }

    function samePoint(a, b) {
        return Math.abs(a.x - b.x) < 1e-6 && Math.abs(a.y - b.y) < 1e-6;
    }

    function defaultPoint(entry) {
        var x = entry.defaultX !== undefined ? Number(entry.defaultX) : 0;
        var y = entry.defaultY !== undefined ? Number(entry.defaultY) : 0;
        if (isNaN(x))
            x = 0;
        if (isNaN(y))
            y = 0;
        if ((entry.normalizedDefault || entry.defaultIsPercent) && !entry.normalized) {
            x *= profile.width;
            y *= profile.height;
        }
        return Qt.rect(x, y, 0, 0);
    }

    function readPoint(entry, position) {
        var raw = filter.get(entry.property);
        if (raw === undefined || raw === null || String(raw) === '')
            return defaultPoint(entry);
        var value = filter.getRect(entry.property, position);
        return Qt.rect(isNaN(value.x) ? 0 : value.x, isNaN(value.y) ? 0 : value.y, 0, 0);
    }

    function activeReferenceRect() {
        if (referenceRect.width > 0 && referenceRect.height > 0)
            return referenceRect;
        return Qt.rect(0, 0, profile.width, profile.height);
    }

    function pointToScreen(entry, pt) {
        var widthScale = width / Math.max(profile.width, 1);
        var heightScale = height / Math.max(profile.height, 1);
        var pixelX = pt.x;
        var pixelY = pt.y;
        if (entry.normalized) {
            var ref = activeReferenceRect();
            pixelX = ref.x + pt.x * ref.width;
            pixelY = ref.y + pt.y * ref.height;
        }
        return Qt.point(pixelX * widthScale, pixelY * heightScale);
    }

    function screenToPoint(entry, screenX, screenY) {
        var widthScale = width / Math.max(profile.width, 1);
        var heightScale = height / Math.max(profile.height, 1);
        var pixelX = screenX / Math.max(widthScale, 1e-6);
        var pixelY = screenY / Math.max(heightScale, 1e-6);
        if (entry.normalized) {
            var ref = activeReferenceRect();
            return Qt.rect((pixelX - ref.x) / Math.max(ref.width, 1), (pixelY - ref.y) / Math.max(ref.height, 1), 0, 0);
        }
        return Qt.rect(pixelX, pixelY, 0, 0);
    }

    function seedPointSlot(slotName, rect) {
        var raw = filter.get(slotName);
        if (raw !== undefined && raw !== null && String(raw) !== '' && samePoint(filter.getRect(slotName), rect))
            return;
        filter.setRectNoUndo(slotName, rect);
    }

    function seedPointSlots() {
        if (!points || points.length === 0)
            return;
        var middlePos = filter.animateIn > 0 ? Math.max(filter.animateIn - 1, 0) : 0;
        var endPos = Math.max(filter.duration - 1, 0);
        for (var i = 0; i < points.length; ++i) {
            var entry = points[i];
            if (!entry.keyframes)
                continue;
            seedPointSlot(startSlot(entry.property), readPoint(entry, 0));
            seedPointSlot(middleSlot(entry.property), readPoint(entry, middlePos));
            seedPointSlot(endSlot(entry.property), readPoint(entry, endPos));
        }
    }

    function overlapsAvoidCenter(screenX, screenY) {
        if (avoidCenter.x < -1e8 || avoidCenter.y < -1e8)
            return false;
        var dx = screenX - avoidCenter.x;
        var dy = screenY - avoidCenter.y;
        return (dx * dx + dy * dy) < (handleSize * handleSize * 1.25);
    }

    function avoidDirX(index) {
        return (index % 4 === 1 || index % 4 === 2) ? -1 : 1;
    }

    function avoidDirY(index) {
        return (index % 4 === 2 || index % 4 === 3) ? -1 : 1;
    }

    function avoidRotation(index) {
        switch (index % 4) {
        case 1:
            return 135;
        case 2:
            return 225;
        case 3:
            return 315;
        default:
            return 45;
        }
    }

    function setHandles() {
        if (blockUpdate || !points || points.length === 0)
            return;
        var position = getPosition();
        var active = isSimpleKeyframesActive(position);
        for (var i = 0; i < repeater.count; ++i) {
            var item = repeater.itemAt(i);
            if (!item)
                continue;
            var entry = points[i];
            var pt = readPoint(entry, position);
            var pos = pointToScreen(entry, pt);
            var offset = overlapsAvoidCenter(pos.x, pos.y);
            item.isOffset = offset;
            item.x = pos.x + (offset ? avoidDirX(i) * avoidOffset : 0) - handleOffset;
            item.y = pos.y + (offset ? avoidDirY(i) * avoidOffset : 0) - handleOffset;
            item.enabled = !entry.keyframes || active;
        }
    }

    function writePointValue(entry, pt, position) {
        var prop = entry.property;
        if (!entry.keyframes) {
            filter.set(prop, pt);
            return;
        }
        if (position !== null) {
            filter.blockSignals = true;
            if (position <= 0 && filter.animateIn > 0)
                filter.set(startSlot(prop), pt);
            else if (position >= filter.duration - 1 && filter.animateOut > 0)
                filter.set(endSlot(prop), pt);
            else
                filter.set(middleSlot(prop), pt);
            filter.blockSignals = false;
        }
        if (filter.animateIn > 0 || filter.animateOut > 0) {
            filter.resetProperty(prop);
            if (filter.animateIn > 0) {
                filter.set(prop, filter.getRect(startSlot(prop)), 0);
                filter.set(prop, filter.getRect(middleSlot(prop)), filter.animateIn - 1);
            }
            if (filter.animateOut > 0) {
                filter.set(prop, filter.getRect(middleSlot(prop)), filter.duration - filter.animateOut);
                filter.set(prop, filter.getRect(endSlot(prop)), filter.duration - 1);
            }
        } else if (filter.keyframeCount(prop) <= 0) {
            filter.resetProperty(prop);
            filter.set(prop, filter.getRect(middleSlot(prop)));
        } else if (position !== null) {
            filter.set(prop, pt, position);
        }
    }

    function commitHandle(index, position) {
        if (blockUpdate || index < 0 || index >= repeater.count)
            return;
        var item = repeater.itemAt(index);
        if (!item)
            return;
        var entry = points[index];
        var pt = screenToPoint(entry, item.x + handleOffset, item.y + handleOffset);
        blockUpdate = true;
        writePointValue(entry, pt, position);
        blockUpdate = false;
    }

    function commitAllHandles(position) {
        if (blockUpdate)
            return;
        blockUpdate = true;
        for (var i = 0; i < repeater.count; ++i) {
            var item = repeater.itemAt(i);
            if (!item)
                continue;
            var entry = points[i];
            var pt = screenToPoint(entry, item.x + handleOffset, item.y + handleOffset);
            writePointValue(entry, pt, position);
        }
        blockUpdate = false;
    }

    function snapGrid(v, gridSize) {
        var polarity = (v < 0) ? -1 : 1;
        v = v * polarity;
        var delta = v % gridSize;
        if (delta < snapMargin)
            v = v - delta;
        else if ((gridSize - delta) < snapMargin)
            v = v + gridSize - delta;
        return v * polarity;
    }

    function snapX(x) {
        if (!video.snapToGrid || video.grid === 0)
            return x;
        if (video.grid >= 20001 && video.grid <= 29999) {
            let ratioW, ratioH;
            switch (video.grid) {
            case 20001:
                ratioW = 1;
                ratioH = 1;
                break;
            case 20169:
                ratioW = 16;
                ratioH = 9;
                break;
            case 20043:
                ratioW = 4;
                ratioH = 3;
                break;
            default:
                ratioW = 9;
                ratioH = 16;
                break;
            }
            const targetAspect = ratioW / ratioH;
            const videoAspect = width / Math.max(height, 1);
            let deltas;
            if (targetAspect >= videoAspect) {
                deltas = [0, 1];
            } else {
                const half = (1 - targetAspect / videoAspect) / 2;
                deltas = [0, half, 1 - half, 1];
            }
            for (let i = 0; i < deltas.length; i++) {
                const delta = x - deltas[i] * width;
                if (Math.abs(delta) < snapMargin)
                    return x - delta;
            }
        } else if (video.grid !== 95 && video.grid !== 8090) {
            var n = (video.grid > 10000) ? width / (profile.width / (video.grid - 10000)) : width / video.grid;
            return snapGrid(x, n);
        } else {
            var deltas = null;
            if (video.grid === 8090)
                deltas = [0, 0.05, 0.1, 0.9, 0.95, 1];
            else if (video.grid === 95)
                deltas = [0, 0.035, 0.05, 0.95, 0.965, 1];
            if (deltas) {
                for (var i = 0; i < deltas.length; i++) {
                    var delta = x - deltas[i] * width;
                    if (Math.abs(delta) < snapMargin)
                        return x - delta;
                }
            }
        }
        return x;
    }

    function snapY(y) {
        if (!video.snapToGrid || video.grid === 0)
            return y;
        if (video.grid >= 20001 && video.grid <= 29999) {
            let ratioW, ratioH;
            switch (video.grid) {
            case 20001:
                ratioW = 1;
                ratioH = 1;
                break;
            case 20169:
                ratioW = 16;
                ratioH = 9;
                break;
            case 20043:
                ratioW = 4;
                ratioH = 3;
                break;
            default:
                ratioW = 9;
                ratioH = 16;
                break;
            }
            const targetAspect = ratioW / ratioH;
            const videoAspect = width / Math.max(height, 1);
            let deltas;
            if (targetAspect >= videoAspect) {
                const half = (1 - videoAspect / targetAspect) / 2;
                deltas = [0, half, 1 - half, 1];
            } else {
                deltas = [0, 1];
            }
            for (let i = 0; i < deltas.length; i++) {
                const delta = y - deltas[i] * height;
                if (Math.abs(delta) < snapMargin)
                    return y - delta;
            }
        } else if (video.grid !== 95 && video.grid !== 8090) {
            var n = (video.grid > 10000) ? height / (profile.height / (video.grid - 10000)) : height / video.grid;
            return snapGrid(y, n);
        } else {
            var deltas = null;
            if (video.grid === 8090)
                deltas = [0, 0.05, 0.1, 0.9, 0.95, 1];
            else if (video.grid === 95)
                deltas = [0, 0.035, 0.05, 0.95, 0.965, 1];
            if (deltas) {
                for (var i = 0; i < deltas.length; i++) {
                    var delta = y - deltas[i] * height;
                    if (Math.abs(delta) < snapMargin)
                        return y - delta;
                }
            }
        }
        return y;
    }

    onPointsChanged: {
        seedPointSlots();
        setHandles();
    }
    onWidthChanged: setHandles()
    onHeightChanged: setHandles()
    onReferenceRectChanged: setHandles()
    onAvoidCenterChanged: setHandles()
    onHandleSizeChanged: setHandles()

    Component.onCompleted: {
        seedPointSlots();
        setHandles();
    }

    // Wrap handles in a zero-size Item so Qt 6.12+ pointer hit-testing
    // does not prune handles moved outside videoItem's bounds.
    Item {
        Repeater {
            id: repeater

            model: root.points ? root.points.length : 0
            onItemAdded: root.setHandles()

            Rectangle {
                id: handle

                required property int index
                property bool isOffset: false

                color: root.handleColor
                border.color: root.borderColor
                border.width: root.borderSize
                width: root.handleSize
                height: root.handleSize
                radius: root.handleSize / 2
                opacity: enabled ? 0.8 : 0.2

                // Leader line and exact-point marker when offset away from RectangleControl's center handle.
                Rectangle {
                    visible: handle.isOffset
                    z: -2
                    x: root.handleOffset - root.avoidDirX(handle.index) * root.avoidOffset
                    y: root.handleOffset - root.avoidDirY(handle.index) * root.avoidOffset - height / 2
                    width: root.avoidOffset * Math.SQRT2
                    height: Math.max(Math.round(3 / root.zoom), 2)
                    color: root.borderColor
                    transformOrigin: Item.Left
                    rotation: root.avoidRotation(handle.index)
                }

                Rectangle {
                    visible: handle.isOffset
                    z: -1
                    x: root.handleOffset - root.avoidDirX(handle.index) * root.avoidOffset
                    y: root.handleOffset - root.avoidDirY(handle.index) * root.avoidOffset - height / 2
                    width: root.avoidOffset * Math.SQRT2
                    height: Math.max(Math.round(1.5 / root.zoom), 1)
                    color: root.handleColor
                    transformOrigin: Item.Left
                    rotation: root.avoidRotation(handle.index)
                }

                Rectangle {
                    visible: handle.isOffset
                    z: -1
                    width: Math.max(Math.round(6 / root.zoom), 4)
                    height: width
                    radius: width / 2
                    x: root.handleOffset - root.avoidDirX(handle.index) * root.avoidOffset - width / 2
                    y: root.handleOffset - root.avoidDirY(handle.index) * root.avoidOffset - height / 2
                    color: root.handleColor
                    border.color: root.borderColor
                    border.width: root.borderSize
                }

                MouseArea {
                    property point before

                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.SizeAllCursor
                    drag.target: parent
                    onPressed: before = Qt.point(handle.x, handle.y)
                    onPositionChanged: mouse => {
                        handle.isOffset = false;
                        if (!(mouse.modifiers & Qt.AltModifier)) {
                            handle.x = root.snapX(handle.x + root.handleOffset) - root.handleOffset;
                            handle.y = root.snapY(handle.y + root.handleOffset) - root.handleOffset;
                        }
                        let delta = Qt.point(handle.x - before.x, handle.y - before.y);
                        before = Qt.point(handle.x, handle.y);
                        if ((mouse.modifiers & Qt.ShiftModifier) && repeater.count > 1) {
                            for (let i = 0; i < repeater.count; ++i) {
                                if (i === handle.index)
                                    continue;
                                let other = repeater.itemAt(i);
                                if (other) {
                                    if (other.isOffset) {
                                        other.x -= root.avoidDirX(i) * root.avoidOffset;
                                        other.y -= root.avoidDirY(i) * root.avoidOffset;
                                        other.isOffset = false;
                                    }
                                    other.x += delta.x;
                                    other.y += delta.y;
                                }
                            }
                            root.commitAllHandles(root.getPosition());
                        } else {
                            root.commitHandle(handle.index, root.getPosition());
                        }
                    }
                    onReleased: root.setHandles()
                }

                Text {
                    text: (root.points && handle.index < root.points.length && root.points[handle.index].label) ? root.points[handle.index].label : String(handle.index + 1)
                    color: 'black'
                    font.pixelSize: root.handleSize * 0.75
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                }
            }
        }
    }

    Connections {
        function onChanged() {
            root.setHandles();
        }

        function onAnimateInChanged() {
            root.setHandles();
        }

        function onAnimateOutChanged() {
            root.setHandles();
        }

        target: filter
    }

    Connections {
        function onPositionChanged() {
            root.setHandles();
        }

        target: producer
    }

    Connections {
        function onRectChanged() {
            root.setHandles();
        }

        target: video
    }
}
