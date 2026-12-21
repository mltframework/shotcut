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
import Shotcut.Controls as Shotcut

Shotcut.RectFilterVui {
    property real circleRadius: 0.5

    function ellipseMode() {
        if (filter.get('mlt_service') === 'placebo.matte')
            return filter.get('shape') === 'ellipse';
        return filter.getDouble('radius') < 0;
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

    rectProperty: 'rect'
    statusMessage: qsTr('Drag to move. Wheel changes the size')
    onRefreshed: position => {
        positionOnly = !ellipseMode();
        var radius = filter.getDouble('radius', position);
        if (radius >= 0)
            circleRadius = radius;
    }
    onWheelScrolled: deltaY => {
        var radius = filter.getDouble('radius', getPosition());
        if (radius < 0)
            radius = circleRadius;
        var nextRadius = Math.min(1, Math.max(0, radius + deltaY / 120 * 0.05));
        if (Math.abs(nextRadius - radius) < 0.0001)
            return;
        setRadius(nextRadius);
    }
}
