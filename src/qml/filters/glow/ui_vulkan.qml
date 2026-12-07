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
    property string blurMixParam: 'param.blur_mix'
    property string cutoffParam: 'param.highlight_cutoff'

    property double radiusDefault: 20
    property double blurMixDefault: 1
    property double cutoffDefault: 0.2

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        radiusSlider.value = filter.getDouble(radiusParam, position);
        radiusKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(radiusParam) > 0;
        blurMixSlider.value = filter.getDouble(blurMixParam, position) * blurMixSlider.maximumValue;
        blurMixKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(blurMixParam) > 0;
        cutoffSlider.value = filter.getDouble(cutoffParam, position) * cutoffSlider.maximumValue;
        cutoffKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(cutoffParam) > 0;
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        radiusSlider.enabled = enabled;
        blurMixSlider.enabled = enabled;
        cutoffSlider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(radiusParam, radiusSlider.value, radiusKeyframesButton, null);
        updateFilter(blurMixParam, blurMixSlider.value / blurMixSlider.maximumValue, blurMixKeyframesButton, null);
        updateFilter(cutoffParam, cutoffSlider.value / cutoffSlider.maximumValue, cutoffKeyframesButton, null);
    }

    keyframableParameters: [radiusParam, blurMixParam, cutoffParam]
    startValues: [0, 0, cutoffDefault]
    middleValues: [radiusDefault, blurMixDefault, cutoffDefault]
    endValues: [0, 0, cutoffDefault]
    width: 400
    height: 175

    Component.onCompleted: {
        if (filter.isNew) {
            filter.set(radiusParam, radiusDefault);
            filter.set(blurMixParam, blurMixDefault);
            filter.set(cutoffParam, cutoffDefault);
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
            parameters: [radiusParam, blurMixParam, cutoffParam]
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
                text: qsTr('Blur radius in profile pixels. This is the sigma of the logistic kernel.')
            }
        }

        Shotcut.SliderSpinner {
            id: radiusSlider
            minimumValue: 0
            maximumValue: 100
            decimals: 1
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
            text: qsTr('Highlight blurriness')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Strength of the blurred highlights added onto the original image.')
            }
        }

        Shotcut.SliderSpinner {
            id: blurMixSlider
            minimumValue: 0
            maximumValue: 100
            decimals: 1
            suffix: ' %'
            onValueChanged: updateFilter(blurMixParam, value / maximumValue, blurMixKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: blurMixSlider.value = blurMixDefault * blurMixSlider.maximumValue
        }

        Shotcut.KeyframesButton {
            id: blurMixKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, blurMixParam, blurMixSlider.value / blurMixSlider.maximumValue);
            }
        }

        Label {
            text: qsTr('Highlight cutoff')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Threshold subtracted from linear pixel values before blurring; values at or below this cutoff do not contribute to the glow.')
            }
        }

        Shotcut.SliderSpinner {
            id: cutoffSlider
            minimumValue: 0
            maximumValue: 100
            decimals: 1
            suffix: ' %'
            onValueChanged: updateFilter(cutoffParam, value / maximumValue, cutoffKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: cutoffSlider.value = cutoffDefault * cutoffSlider.maximumValue
        }

        Shotcut.KeyframesButton {
            id: cutoffKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, cutoffParam, cutoffSlider.value / cutoffSlider.maximumValue);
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
