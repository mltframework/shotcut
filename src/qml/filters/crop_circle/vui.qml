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
    property string rectProperty: 'rect'
    property real zoom: (video.zoom > 0) ? video.zoom : 1
    property rect filterRect: Qt.rect(-1, -1, -1, -1)
    property bool blockUpdate: false
    property bool ellipse: false
    property real circleRadius: 0.5
    property string startValue: '_shotcut:startValue'
    property string middleValue: '_shotcut:middleValue'
    property string endValue: '_shotcut:endValue'

    function getPosition() {
        return Math.max(producer.position - (filter.in - producer.in), 0);
    }

    function ellipseMode() {
        if (filter.get('mlt_service') === 'placebo.matte')
            return filter.get('shape') === 'ellipse';
        return filter.getDouble('radius') < 0;
    }

    function setRectangleControl() {
        if (blockUpdate)
            return;
        var position = getPosition();
        ellipse = ellipseMode();
        rectangle.showSizeHandles = ellipse;
        var newValue = filter.getRect(rectProperty, position);
        if (filterRect !== newValue) {
            filterRect = newValue;
            rectangle.setHandles(filterRect);
        }
        var radius = filter.getDouble('radius', position);
        circleRadius = radius >= 0 ? radius : circleRadius;
        rectangle.enabled = position <= 0 || (position >= (filter.animateIn - 1) && position <= (filter.duration - filter.animateOut)) || position >= (filter.duration - 1);
    }

    function updateFilter(position) {
        var rect = rectangle.rectangle;
        filterRect.x = Math.round(rect.x / rectangle.widthScale);
        filterRect.y = Math.round(rect.y / rectangle.heightScale);
        if (ellipseMode()) {
            filterRect.width = Math.round(rect.width / rectangle.widthScale);
            filterRect.height = Math.round(rect.height / rectangle.heightScale);
        } else {
            filterRect.width = 0;
            filterRect.height = 0;
        }
        commitRect(position);
    }

    function commitRect(position) {
        blockUpdate = true;
        if (position !== null) {
            filter.blockSignals = true;
            if (position <= 0 && filter.animateIn > 0)
                filter.set(startValue, filterRect);
            else if (position >= filter.duration - 1 && filter.animateOut > 0)
                filter.set(endValue, filterRect);
            else
                filter.set(middleValue, filterRect);
            filter.blockSignals = false;
        }
        if (filter.animateIn > 0 || filter.animateOut > 0) {
            filter.resetProperty(rectProperty);
            if (filter.animateIn > 0) {
                filter.set(rectProperty, filter.getRect(startValue), 0);
                filter.set(rectProperty, filter.getRect(middleValue), filter.animateIn - 1);
            }
            if (filter.animateOut > 0) {
                filter.set(rectProperty, filter.getRect(middleValue), filter.duration - filter.animateOut);
                filter.set(rectProperty, filter.getRect(endValue), filter.duration - 1);
            }
        } else if (filter.keyframeCount(rectProperty) <= 0) {
            filter.resetProperty(rectProperty);
            filter.set(rectProperty, filter.getRect(middleValue));
        } else if (position !== null) {
            filter.set(rectProperty, filterRect, position);
        }
        blockUpdate = false;
    }

    function setRadius(value) {
        var position = getPosition();
        circleRadius = value;
        if (filter.animateIn > 0 || filter.animateOut > 0) {
            var start = filter.getDouble('radius', 0);
            var middle = filter.getDouble('radius', filter.animateIn);
            var end = filter.getDouble('radius', filter.duration - 1);
            if (position <= 0 && filter.animateIn > 0)
                start = value;
            else if (position >= filter.duration - 1 && filter.animateOut > 0)
                end = value;
            else
                middle = value;
            filter.resetProperty('radius');
            if (filter.animateIn > 0) {
                filter.set('radius', start, 0);
                filter.set('radius', middle, filter.animateIn - 1);
            }
            if (filter.animateOut > 0) {
                filter.set('radius', middle, filter.duration - filter.animateOut);
                filter.set('radius', end, filter.duration - 1);
            }
        } else if (filter.keyframeCount('radius') > 0) {
            filter.set('radius', value, position);
        } else {
            filter.set('radius', value);
        }
    }

    Component.onCompleted: {
        application.showStatusMessage(qsTr('Drag to move. Wheel changes the size'));
        setRectangleControl();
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

            Shotcut.RectangleControl {
                id: rectangle

                widthScale: video.rect.width / profile.width
                heightScale: video.rect.height / profile.height
                handleSize: Math.max(Math.round(8 / zoom), 4)
                borderSize: Math.max(Math.round(1.33 / zoom), 1)
                showSizeHandles: ellipse
                onWidthScaleChanged: setHandles(filterRect)
                onHeightScaleChanged: setHandles(filterRect)
                onRectChanged: updateFilter(getPosition())
            }
        }
    }

    Connections {
        function onChanged() {
            setRectangleControl();
            videoItem.enabled = filter.get('disable') !== '1';
        }

        target: filter
    }

    Connections {
        function onPositionChanged() {
            setRectangleControl();
        }

        target: producer
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        scrollGestureEnabled: true
        onWheel: wheel => {
            if (blockUpdate || !rectangle.enabled)
                return;
            if (ellipseMode()) {
                var next = Shotcut.RectZoom.rectAfterWheel(filterRect, profile.width, wheel.angleDelta.y);
                if (!next)
                    return;
                filterRect = next;
                rectangle.setHandles(filterRect);
                commitRect(getPosition());
                return;
            }
            var radius = filter.getDouble('radius', getPosition());
            if (radius < 0)
                radius = circleRadius;
            var nextRadius = Math.min(1, Math.max(0, radius + wheel.angleDelta.y / 120 * 0.05));
            if (Math.abs(nextRadius - radius) < 0.0001)
                return;
            setRadius(nextRadius);
        }
    }
}
