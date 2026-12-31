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
import "fov.js" as Fov

Shotcut.VuiBase {
    id: root

    property var keyframableParameters: ['av.yaw', 'av.pitch', 'av.roll', 'av.h_fov', 'av.v_fov']
    property var fovDefaults: Fov.defaults('flat', profile)
    property var startValues: [0, 0, 0, fovDefaults.h, fovDefaults.v]
    property var middleValues: [0, 0, 0, fovDefaults.h, fovDefaults.v]
    property var endValues: [0, 0, 0, fovDefaults.h, fovDefaults.v]

    function getPosition() {
        return Math.max(producer.position - (filter.in - producer.in), 0);
    }

    function isSimpleKeyframesActive() {
        const position = getPosition();
        return position <= 0 || (position >= (filter.animateIn - 1) && position <= (filter.duration - filter.animateOut)) || position >= (filter.duration - 1);
    }

    function initializeSimpleKeyframes() {
        for (let i = 0; i < keyframableParameters.length; i++) {
            const name = keyframableParameters[i];
            middleValues[i] = filter.getDouble(name, filter.animateIn);
            if (filter.animateIn > 0)
                startValues[i] = filter.getDouble(name, 0);
            if (filter.animateOut > 0)
                endValues[i] = filter.getDouble(name, filter.duration - 1);
        }
    }

    function updateProperty(name, value) {
        const index = keyframableParameters.indexOf(name);
        if (index < 0)
            return;
        const position = getPosition();
        if (position !== null) {
            if (position <= 0 && filter.animateIn > 0)
                startValues[index] = value;
            else if (position >= filter.duration - 1 && filter.animateOut > 0)
                endValues[index] = value;
            else
                middleValues[index] = value;
        }
        if (filter.animateIn > 0 || filter.animateOut > 0) {
            filter.resetProperty(name);
            if (filter.animateIn > 0) {
                filter.set(name, startValues[index], 0);
                filter.set(name, middleValues[index], filter.animateIn - 1);
            }
            if (filter.animateOut > 0) {
                filter.set(name, middleValues[index], filter.duration - filter.animateOut);
                filter.set(name, endValues[index], filter.duration - 1);
            }
        } else if (filter.keyframeCount(name) <= 0) {
            filter.resetProperty(name);
            filter.set(name, middleValues[index]);
        } else if (position !== null) {
            filter.set(name, value, position);
        }
    }

    Component.onCompleted: {
        initializeSimpleKeyframes();
        mouseArea.enabled = filter.get('disable') !== '1';
    }

    Connections {
        function onChanged() {
            mouseArea.enabled = filter.get('disable') !== '1';
        }
        target: filter
    }

    MouseArea {
        id: mouseArea

        property double startYaw
        property double startPitch
        property double startRoll
        property int startX
        property int startY

        anchors.fill: parent
        onPressed: mouse => {
            if (!isSimpleKeyframesActive())
                return;
            initializeSimpleKeyframes();
            startX = mouse.x;
            startY = mouse.y;
            startYaw = filter.getDouble('av.yaw', getPosition());
            startPitch = filter.getDouble('av.pitch', getPosition());
            startRoll = filter.getDouble('av.roll', getPosition());
        }
        onPositionChanged: mouse => {
            if (!isSimpleKeyframesActive())
                return;
            if (mouse.modifiers & Qt.ControlModifier) {
                updateProperty('av.roll', Fov.clamp(startRoll + 0.5 * (startY - mouse.y), -180, 180));
            } else {
                updateProperty('av.yaw', Fov.clamp(startYaw + 0.2 * (startX - mouse.x), -180, 180));
                updateProperty('av.pitch', Fov.clamp(startPitch + 0.1 * (mouse.y - startY), -180, 180));
            }
        }
        onWheel: wheel => {
            if (!isSimpleKeyframesActive())
                return;
            initializeSimpleKeyframes();
            const output = Fov.normalizeProjection(filter.get('av.output'), 'flat');
            const currentHFov = filter.getDouble('av.h_fov', getPosition());
            const delta = 0.03 * wheel.angleDelta.y;
            const hFov = Fov.round(Fov.clamp(currentHFov + delta, Fov.MIN_FOV, Fov.max(output)));
            if (hFov === currentHFov)
                return;
            if (Fov.isLinked(filter.get('shotcut:linkFov'))) {
                filter.blockSignals = true;
                updateProperty('av.v_fov', Fov.linkedPeer(true, hFov, output, profile));
                filter.blockSignals = false;
            }
            updateProperty('av.h_fov', hFov);
        }
    }
}
