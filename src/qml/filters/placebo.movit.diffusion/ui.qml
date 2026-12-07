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
    property string radiusParam: 'param.radius'
    property string mixParam: 'param.mix_amount'

    // The hook does not clamp radius. 20 matches the Movit Diffusion slider,
    // which stores a logistic sigma and displays it scaled by 100 (max 2000).
    property double radiusMaximum: 20
    property double radiusDefault: 3
    property double mixDefault: 0.3

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        radiusSlider.value = filter.getDouble(radiusParam, position);
        radiusKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(radiusParam) > 0;
        mixSlider.value = filter.getDouble(mixParam, position) * mixSlider.maximumValue;
        mixKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(mixParam) > 0;
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        radiusSlider.enabled = enabled;
        mixSlider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(radiusParam, radiusSlider.value, radiusKeyframesButton, null);
        updateFilter(mixParam, mixSlider.value / mixSlider.maximumValue, mixKeyframesButton, null);
    }

    keyframableParameters: [radiusParam, mixParam]
    startValues: [0, 0]
    middleValues: [radiusDefault, mixDefault]
    endValues: [0, 0]
    width: 400
    height: 150

    Component.onCompleted: {
        if (filter.isNew) {
            filter.set(radiusParam, radiusDefault);
            filter.set(mixParam, mixDefault);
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
            parameters: [radiusParam, mixParam]
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                setControls();
                initializeSimpleKeyframes();
            }
        }

        Label {
            text: qsTr('Radius')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Blur radius in source pixels. This is the sigma of the logistic kernel.')
            }
        }

        Shotcut.SliderSpinner {
            id: radiusSlider
            minimumValue: 0
            maximumValue: radiusMaximum
            decimals: 2
            stepSize: 0.1
            suffix: ' px'
            onValueChanged: updateFilter(radiusParam, value, radiusKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: radiusSlider.value = radiusDefault
        }

        Shotcut.KeyframesButton {
            id: radiusKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, radiusParam, radiusSlider.value);
            }
        }

        Label {
            text: qsTr('Blurriness')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('How much of the blurred picture is overlaid. Bright areas pick up more of the blur.')
            }
        }

        Shotcut.SliderSpinner {
            id: mixSlider
            minimumValue: 0
            maximumValue: 100
            decimals: 1
            suffix: ' %'
            onValueChanged: updateFilter(mixParam, value / maximumValue, mixKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: mixSlider.value = mixDefault * mixSlider.maximumValue
        }

        Shotcut.KeyframesButton {
            id: mixKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, mixParam, mixSlider.value / mixSlider.maximumValue);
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
