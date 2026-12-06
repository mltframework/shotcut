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
    property string sigmaParam: 'param.sigma'
    property string radiusParam: 'param.radius'
    property string amountParam: 'param.amount'
    property string thresholdParam: 'param.threshold'

    // The hook does not clamp sigma, radius, or amount. These caps keep ordinary
    // sharpening on the slider: the kernel only samples out to radius, and
    // amount is the fraction of (original - blurred) added back (1 = 100%).
    property double sigmaMinimum: 0.2
    property double sigmaMaximum: 3
    property double sigmaDefault: 1
    property double radiusMaximum: 10
    property double radiusDefault: 2
    property double amountScale: 100
    property double amountMaximum: 2
    property double amountDefault: 0.5
    property double thresholdDefault: 0

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        sigmaSlider.value = filter.getDouble(sigmaParam, position);
        sigmaKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(sigmaParam) > 0;
        radiusSlider.value = filter.getDouble(radiusParam, position);
        radiusKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(radiusParam) > 0;
        amountSlider.value = filter.getDouble(amountParam, position) * amountScale;
        amountKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(amountParam) > 0;
        thresholdSlider.value = filter.getDouble(thresholdParam, position) * thresholdSlider.maximumValue;
        thresholdKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(thresholdParam) > 0;
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        sigmaSlider.enabled = enabled;
        radiusSlider.enabled = enabled;
        amountSlider.enabled = enabled;
        thresholdSlider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(sigmaParam, sigmaSlider.value, sigmaKeyframesButton, null);
        updateFilter(radiusParam, Math.round(radiusSlider.value), radiusKeyframesButton, null);
        updateFilter(amountParam, amountSlider.value / amountScale, amountKeyframesButton, null);
        updateFilter(thresholdParam, thresholdSlider.value / thresholdSlider.maximumValue, thresholdKeyframesButton, null);
    }

    keyframableParameters: [sigmaParam, radiusParam, amountParam, thresholdParam]
    startValues: [sigmaMinimum, 0, 0, thresholdDefault]
    middleValues: [sigmaDefault, radiusDefault, amountDefault, thresholdDefault]
    endValues: [sigmaMinimum, 0, 0, thresholdDefault]
    width: 420
    height: 220

    Component.onCompleted: {
        if (filter.isNew) {
            filter.set(sigmaParam, sigmaDefault);
            filter.set(radiusParam, radiusDefault);
            filter.set(amountParam, amountDefault);
            filter.set(thresholdParam, thresholdDefault);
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
            parameters: [sigmaParam, radiusParam, amountParam, thresholdParam]
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                setControls();
                initializeSimpleKeyframes();
            }
        }

        Label {
            text: qsTr('Sigma')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Blur spread. Must be greater than zero.')
            }
        }

        Shotcut.SliderSpinner {
            id: sigmaSlider
            minimumValue: sigmaMinimum
            maximumValue: sigmaMaximum
            decimals: 2
            onValueChanged: updateFilter(sigmaParam, value, sigmaKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: sigmaSlider.value = sigmaDefault
        }

        Shotcut.KeyframesButton {
            id: sigmaKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, sigmaParam, sigmaSlider.value);
            }
        }

        Label {
            text: qsTr('Radius')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Kernel radius in pixels.')
            }
        }

        Shotcut.SliderSpinner {
            id: radiusSlider
            minimumValue: 0
            maximumValue: radiusMaximum
            decimals: 0
            stepSize: 1
            suffix: ' px'
            onValueChanged: updateFilter(radiusParam, Math.round(value), radiusKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: radiusSlider.value = radiusDefault
        }

        Shotcut.KeyframesButton {
            id: radiusKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, radiusParam, Math.round(radiusSlider.value));
            }
        }

        Label {
            text: qsTr('Amount')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('How much of the mask is added. 100% adds the full difference between the image and the blur.')
            }
        }

        Shotcut.SliderSpinner {
            id: amountSlider
            minimumValue: 0
            maximumValue: amountMaximum * amountScale
            decimals: 1
            suffix: ' %'
            onValueChanged: updateFilter(amountParam, value / amountScale, amountKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: amountSlider.value = amountDefault * amountScale
        }

        Shotcut.KeyframesButton {
            id: amountKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, amountParam, amountSlider.value / amountScale);
            }
        }

        Label {
            text: qsTr('Threshold')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Minimum contrast for sharpening.')
            }
        }

        Shotcut.SliderSpinner {
            id: thresholdSlider
            minimumValue: 0
            maximumValue: 100
            decimals: 1
            suffix: ' %'
            onValueChanged: updateFilter(thresholdParam, value / maximumValue, thresholdKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: thresholdSlider.value = thresholdDefault * thresholdSlider.maximumValue
        }

        Shotcut.KeyframesButton {
            id: thresholdKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, thresholdParam, thresholdSlider.value / thresholdSlider.maximumValue);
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
