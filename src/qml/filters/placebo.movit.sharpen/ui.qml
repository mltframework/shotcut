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
    property string matrixSizeParam: 'param.matrix_size'
    property string circleRadiusParam: 'param.circle_radius'
    property string gaussianRadiusParam: 'param.gaussian_radius'
    property string correlationParam: 'param.correlation'
    property string noiseParam: 'param.noise'

    // The hook only clamps matrix size (0–25). These caps match the Movit
    // Sharpen UI: radii stay in a usable range, correlation stays below 1
    // (which makes the Wiener filter singular), and noise stays above zero.
    property int matrixSizeDefault: 5
    property double radiusMaximum: 10
    property double circleRadiusDefault: 2
    property double gaussianRadiusDefault: 0
    property double correlationMaximum: 0.99
    property double correlationDefault: 0.95
    property double noiseMinimum: 0.01
    property double noiseMaximum: 1
    property double noiseDefault: 0.01

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        matrixSizeSlider.value = filter.getDouble(matrixSizeParam, position);
        matrixSizeKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(matrixSizeParam) > 0;
        circleRadiusSlider.value = filter.getDouble(circleRadiusParam, position);
        circleRadiusKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(circleRadiusParam) > 0;
        gaussianRadiusSlider.value = filter.getDouble(gaussianRadiusParam, position);
        gaussianRadiusKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(gaussianRadiusParam) > 0;
        correlationSlider.value = filter.getDouble(correlationParam, position);
        correlationKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(correlationParam) > 0;
        noiseSlider.value = filter.getDouble(noiseParam, position);
        noiseKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(noiseParam) > 0;
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        matrixSizeSlider.enabled = enabled;
        circleRadiusSlider.enabled = enabled;
        gaussianRadiusSlider.enabled = enabled;
        correlationSlider.enabled = enabled;
        noiseSlider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(matrixSizeParam, Math.round(matrixSizeSlider.value), matrixSizeKeyframesButton, null);
        updateFilter(circleRadiusParam, circleRadiusSlider.value, circleRadiusKeyframesButton, null);
        updateFilter(gaussianRadiusParam, gaussianRadiusSlider.value, gaussianRadiusKeyframesButton, null);
        updateFilter(correlationParam, correlationSlider.value, correlationKeyframesButton, null);
        updateFilter(noiseParam, noiseSlider.value, noiseKeyframesButton, null);
    }

    keyframableParameters: [matrixSizeParam, circleRadiusParam, gaussianRadiusParam, correlationParam, noiseParam]
    startValues: [0, 0, 0, correlationDefault, noiseMinimum]
    middleValues: [matrixSizeDefault, circleRadiusDefault, gaussianRadiusDefault, correlationDefault, noiseDefault]
    endValues: [0, 0, 0, correlationDefault, noiseMinimum]
    width: 420
    height: 250

    Component.onCompleted: {
        if (filter.isNew) {
            filter.set(matrixSizeParam, matrixSizeDefault);
            filter.set(circleRadiusParam, circleRadiusDefault);
            filter.set(gaussianRadiusParam, gaussianRadiusDefault);
            filter.set(correlationParam, correlationDefault);
            filter.set(noiseParam, noiseDefault);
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
            parameters: [matrixSizeParam, circleRadiusParam, gaussianRadiusParam, correlationParam, noiseParam]
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                setControls();
                initializeSimpleKeyframes();
            }
        }

        Label {
            text: qsTr('Matrix size')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Radius of the deconvolution kernel. The filter is (2N+1) by (2N+1).')
            }
        }

        Shotcut.SliderSpinner {
            id: matrixSizeSlider
            minimumValue: 0
            maximumValue: 25
            decimals: 0
            stepSize: 1
            onValueChanged: updateFilter(matrixSizeParam, Math.round(value), matrixSizeKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: matrixSizeSlider.value = matrixSizeDefault
        }

        Shotcut.KeyframesButton {
            id: matrixSizeKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, matrixSizeParam, Math.round(matrixSizeSlider.value));
            }
        }

        Label {
            text: qsTr('Circle radius')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Radius, in profile pixels, of the circular part of the assumed blur.')
            }
        }

        Shotcut.SliderSpinner {
            id: circleRadiusSlider
            minimumValue: 0
            maximumValue: radiusMaximum
            decimals: 2
            stepSize: 0.1
            suffix: ' px'
            onValueChanged: updateFilter(circleRadiusParam, value, circleRadiusKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: circleRadiusSlider.value = circleRadiusDefault
        }

        Shotcut.KeyframesButton {
            id: circleRadiusKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, circleRadiusParam, circleRadiusSlider.value);
            }
        }

        Label {
            text: qsTr('Gaussian radius')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Sigma, in profile pixels, of the Gaussian part of the assumed blur. Zero leaves only the circular disk.')
            }
        }

        Shotcut.SliderSpinner {
            id: gaussianRadiusSlider
            minimumValue: 0
            maximumValue: radiusMaximum
            decimals: 2
            stepSize: 0.1
            suffix: ' px'
            onValueChanged: updateFilter(gaussianRadiusParam, value, gaussianRadiusKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: gaussianRadiusSlider.value = gaussianRadiusDefault
        }

        Shotcut.KeyframesButton {
            id: gaussianRadiusKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, gaussianRadiusParam, gaussianRadiusSlider.value);
            }
        }

        Label {
            text: qsTr('Correlation')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Autocorrelation of the modelled input. Lower values invert the blur more aggressively.')
            }
        }

        Shotcut.SliderSpinner {
            id: correlationSlider
            minimumValue: 0
            maximumValue: correlationMaximum
            decimals: 2
            onValueChanged: updateFilter(correlationParam, value, correlationKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: correlationSlider.value = correlationDefault
        }

        Shotcut.KeyframesButton {
            id: correlationKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, correlationParam, correlationSlider.value);
            }
        }

        Label {
            text: qsTr('Noise')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Uncorrelated noise added at the center of the output autocorrelation.')
            }
        }

        Shotcut.SliderSpinner {
            id: noiseSlider
            minimumValue: noiseMinimum
            maximumValue: noiseMaximum
            decimals: 2
            onValueChanged: updateFilter(noiseParam, value, noiseKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: noiseSlider.value = noiseDefault
        }

        Shotcut.KeyframesButton {
            id: noiseKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, noiseParam, noiseSlider.value);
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
