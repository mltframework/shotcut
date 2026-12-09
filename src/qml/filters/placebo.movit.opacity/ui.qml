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
import QtQuick.Controls
import QtQuick.Layouts
import Shotcut.Controls as Shotcut

Shotcut.KeyframableFilter {
    property string opacityParam: 'param.opacity'
    // 200% matches the Opacity filter. The hook itself has no maximum.
    property double levelMaximum: 2
    property double levelDefault: 1
    property double levelScale: 100

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        slider.value = filter.getDouble(opacityParam, position) * levelScale;
        keyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(opacityParam) > 0;
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        slider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(opacityParam, slider.value / levelScale, keyframesButton, null);
    }

    keyframableParameters: [opacityParam]
    startValues: [0]
    middleValues: [levelDefault]
    endValues: [0]
    width: 350
    height: 100

    Component.onCompleted: {
        if (filter.isNew) {
            filter.set(opacityParam, levelDefault);
            filter.savePreset(preset.parameters);
        }
        setControls();
    }

    GridLayout {
        anchors.fill: parent
        anchors.margins: 8
        columns: 4

        Label {
            text: qsTr('Preset')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.Preset {
            id: preset
            Layout.columnSpan: 3
            parameters: [opacityParam]
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                setControls();
                initializeSimpleKeyframes();
            }
        }

        Label {
            text: qsTr('Level')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Scales the picture opacity. Alpha follows this level.')
            }
        }

        Shotcut.SliderSpinner {
            id: slider
            minimumValue: 0
            maximumValue: levelMaximum * levelScale
            suffix: ' %'
            onValueChanged: updateFilter(opacityParam, value / levelScale, keyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: slider.value = levelDefault * levelScale
        }

        Shotcut.KeyframesButton {
            id: keyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, opacityParam, slider.value / levelScale);
            }
        }

        Item {
            Layout.fillHeight: true
        }
    }

    Connections {
        function onChanged() {
            setControls();
        }
        function onInChanged() {
            updateSimpleKeyframes();
        }
        function onOutChanged() {
            updateSimpleKeyframes();
        }
        function onAnimateInChanged() {
            updateSimpleKeyframes();
        }
        function onAnimateOutChanged() {
            updateSimpleKeyframes();
        }
        function onPropertyChanged(name) {
            setControls();
        }
        target: filter
    }

    Connections {
        function onPositionChanged() {
            setControls();
        }
        target: producer
    }
}
