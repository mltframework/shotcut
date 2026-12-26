/*
 * Copyright (c) 2014-2026 Meltytech, LLC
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
import QtQuick.Controls
import QtQuick.Layouts
import Shotcut.Controls as Shotcut

Item {
    property alias duration: timeSpinner.value
    property bool _blockUpdate: false

    width: 100
    height: 50
    objectName: 'fadeIn'
    Component.onCompleted: {
        _blockUpdate = true;
        if (filter.isNew) {
            duration = Math.ceil(settings.audioInDuration * profile.fps);
            filter.animateIn = duration;
            filter.animateInType = settings.audioInCurve;
            filter.resetProperty('level');
            filter.set('level', -60, 0);
            filter.set('level', 0, Math.max(Math.min(duration, filter.duration), 2) - 1);
        } else if (filter.animateIn === 0) {
            // Convert legacy filter.
            var keyType = filter.getKeyFrameType('level', 0);
            duration = filter.duration;
            filter.set('in', producer.in);
            filter.set('out', producer.out);
            filter.animateIn = duration;
            if (keyType >= 0)
                filter.animateInType = keyType;
            filter.resetProperty('level');
            filter.set('level', -60, 0);
            filter.set('level', 0, Math.max(Math.min(duration, filter.duration), 2) - 1);
        } else {
            duration = filter.animateIn;
        }
        curveCombo.currentIndex = curveCombo.indexOfValue(filter.animateInType);
        _blockUpdate = false;
    }

    Connections {
        function onAnimateInChanged() {
            var prev = _blockUpdate;
            _blockUpdate = true;
            duration = filter.animateIn;
            _blockUpdate = prev;
        }

        function onAnimateInTypeChanged() {
            var prev = _blockUpdate;
            _blockUpdate = true;
            var idx = curveCombo.indexOfValue(filter.animateInType);
            curveCombo.currentIndex = idx;
            _blockUpdate = prev;
        }

        target: filter
    }

    GridLayout {
        anchors.fill: parent
        columns: 5

        Label {
            id: durationLabel

            text: qsTr('Duration')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.TimeSpinner {
            id: timeSpinner

            undoButtonVisible: false
            saveButtonVisible: false
            minimumValue: 1
            maximumValue: 5000
            onValueChanged: {
                if (_blockUpdate)
                    return;
                filter.startUndoParameterCommand(durationLabel.text);
                var keyType = filter.animateInType;
                filter.animateIn = duration;
                filter.resetProperty('level');
                filter.set('level', -60, 0, keyType);
                filter.set('level', 0, Math.max(Math.min(duration, filter.duration), 2) - 1);
                filter.endUndoCommand();
            }
        }

        Shotcut.UndoButton {
            onClicked: duration = Math.ceil(settings.audioInDuration * profile.fps)
        }

        Shotcut.SaveDefaultButton {
            onClicked: settings.audioInDuration = duration / profile.fps
        }

        Item {
            Layout.fillWidth: true
        }

        Label {
            id: curveLabel

            text: qsTr('Type')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.CurveComboBox {
            id: curveCombo

            implicitContentWidthPolicy: ComboBox.WidestText
            onActivated: {
                if (_blockUpdate)
                    return;
                filter.startUndoParameterCommand(curveLabel.text);
                filter.animateInType = curveCombo.currentValue;
                filter.endUndoCommand();
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                filter.startUndoParameterCommand(curveLabel.text);
                filter.animateInType = settings.audioInCurve;
                filter.endUndoCommand();
            }
        }

        Shotcut.SaveDefaultButton {
            enabled: curveCombo.currentIndex >= 0
            onClicked: settings.audioInCurve = curveCombo.currentValue
        }

        Item {
            Layout.fillWidth: true
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
