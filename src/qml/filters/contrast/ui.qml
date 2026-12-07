/*
 * Copyright (c) 2016-2026 Meltytech, LLC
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
import org.shotcut.qml as Shotcut

Item {
    property string _prefix: filter.get('mlt_service') === 'placebo.movit.lift_gamma_gain' ? 'param.' : ''
    property string gammaRParam: _prefix + 'gamma_r'
    property string gammaGParam: _prefix + 'gamma_g'
    property string gammaBParam: _prefix + 'gamma_b'
    property string gainRParam: _prefix + 'gain_r'
    property string gainGParam: _prefix + 'gain_g'
    property string gainBParam: _prefix + 'gain_b'
    property var defaultParameters: [gammaRParam, gammaGParam, gammaBParam, gainRParam, gainGParam, gainBParam]
    property double gammaFactor: 2
    property double gainFactor: 2
    property bool _blockUpdate: true
    property double startValue: 0.5
    property double middleValue: 0.5
    property double endValue: 0.5

    function getPosition() {
        return Math.max(producer.position - (filter.in - producer.in), 0);
    }

    function setControls() {
        var position = getPosition();
        _blockUpdate = true;
        contrastSlider.value = filter.getDouble(gainRParam, position) / gainFactor * 100;
        keyframesButton.checked = filter.keyframeCount(gainRParam) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
        _blockUpdate = false;
        contrastSlider.enabled = position <= 0 || (position >= (filter.animateIn - 1) && position <= (filter.duration - filter.animateOut)) || position >= (filter.duration - 1);
    }

    function updateFilter(position) {
        if (_blockUpdate)
            return;
        var value = contrastSlider.getValue() / 100;
        if (position !== null) {
            if (position <= 0 && filter.animateIn > 0)
                startValue = value;
            else if (position >= filter.duration - 1 && filter.animateOut > 0)
                endValue = value;
            else
                middleValue = value;
        }
        if (filter.animateIn > 0 || filter.animateOut > 0) {
            filter.resetProperty(gammaRParam);
            filter.resetProperty(gammaGParam);
            filter.resetProperty(gammaBParam);
            filter.resetProperty(gainRParam);
            filter.resetProperty(gainGParam);
            filter.resetProperty(gainBParam);
            keyframesButton.checked = false;
            if (filter.animateIn > 0) {
                filter.set(gammaRParam, (1 - startValue) * gammaFactor, 0);
                filter.set(gammaGParam, (1 - startValue) * gammaFactor, 0);
                filter.set(gammaBParam, (1 - startValue) * gammaFactor, 0);
                filter.set(gainRParam, startValue * gainFactor, 0);
                filter.set(gainGParam, startValue * gainFactor, 0);
                filter.set(gainBParam, startValue * gainFactor, 0);
                filter.set(gammaRParam, (1 - middleValue) * gammaFactor, filter.animateIn - 1);
                filter.set(gammaGParam, (1 - middleValue) * gammaFactor, filter.animateIn - 1);
                filter.set(gammaBParam, (1 - middleValue) * gammaFactor, filter.animateIn - 1);
                filter.set(gainRParam, middleValue * gainFactor, filter.animateIn - 1);
                filter.set(gainGParam, middleValue * gainFactor, filter.animateIn - 1);
                filter.set(gainBParam, middleValue * gainFactor, filter.animateIn - 1);
            }
            if (filter.animateOut > 0) {
                filter.set(gammaRParam, (1 - middleValue) * gammaFactor, filter.duration - filter.animateOut);
                filter.set(gammaGParam, (1 - middleValue) * gammaFactor, filter.duration - filter.animateOut);
                filter.set(gammaBParam, (1 - middleValue) * gammaFactor, filter.duration - filter.animateOut);
                filter.set(gainRParam, middleValue * gainFactor, filter.duration - filter.animateOut);
                filter.set(gainGParam, middleValue * gainFactor, filter.duration - filter.animateOut);
                filter.set(gainBParam, middleValue * gainFactor, filter.duration - filter.animateOut);
                filter.set(gammaRParam, (1 - endValue) * gammaFactor, filter.duration - 1);
                filter.set(gammaGParam, (1 - endValue) * gammaFactor, filter.duration - 1);
                filter.set(gammaBParam, (1 - endValue) * gammaFactor, filter.duration - 1);
                filter.set(gainRParam, endValue * gainFactor, filter.duration - 1);
                filter.set(gainGParam, endValue * gainFactor, filter.duration - 1);
                filter.set(gainBParam, endValue * gainFactor, filter.duration - 1);
            }
        } else if (!keyframesButton.checked) {
            filter.resetProperty(gammaRParam);
            filter.resetProperty(gammaGParam);
            filter.resetProperty(gammaBParam);
            filter.resetProperty(gainRParam);
            filter.resetProperty(gainGParam);
            filter.resetProperty(gainBParam);
            filter.set(gammaRParam, (1 - middleValue) * gammaFactor);
            filter.set(gammaGParam, (1 - middleValue) * gammaFactor);
            filter.set(gammaBParam, (1 - middleValue) * gammaFactor);
            filter.set(gainRParam, middleValue * gainFactor);
            filter.set(gainGParam, middleValue * gainFactor);
            filter.set(gainBParam, middleValue * gainFactor);
        } else if (position !== null) {
            filter.set(gammaRParam, (1 - value) * gammaFactor, position);
            filter.set(gammaGParam, (1 - value) * gammaFactor, position);
            filter.set(gammaBParam, (1 - value) * gammaFactor, position);
            filter.set(gainRParam, value * gainFactor, position);
            filter.set(gainGParam, value * gainFactor, position);
            filter.set(gainBParam, value * gainFactor, position);
        }
    }

    width: 200
    height: 50
    Component.onCompleted: {
        if (filter.isNew) {
            // Set default parameter values
            filter.set(gammaRParam, 1);
            filter.set(gammaGParam, 1);
            filter.set(gammaBParam, 1);
            filter.set(gainRParam, 1);
            filter.set(gainGParam, 1);
            filter.set(gainBParam, 1);
            filter.savePreset(defaultParameters);
        } else {
            middleValue = filter.getDouble(gainRParam, filter.animateIn) / gainFactor;
            if (filter.animateIn > 0)
                startValue = filter.getDouble(gainRParam, 0) / gainFactor;
            if (filter.animateOut > 0)
                endValue = filter.getDouble(gainRParam, filter.duration - 1) / gainFactor;
        }
        setControls();
    }

    GridLayout {
        columns: 4
        anchors.fill: parent
        anchors.margins: 8

        Label {
            text: qsTr('Preset')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.Preset {
            Layout.columnSpan: 3
            parameters: defaultParameters
            onBeforePresetLoaded: {
                filter.resetProperty(gammaRParam);
                filter.resetProperty(gammaGParam);
                filter.resetProperty(gammaBParam);
                filter.resetProperty(gainRParam);
                filter.resetProperty(gainGParam);
                filter.resetProperty(gainBParam);
            }
            onPresetSelected: {
                setControls();
                updateFilter(getPosition());
            }
        }

        Label {
            id: levelLabel
            text: qsTr('Level')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.SliderSpinner {
            id: contrastSlider

            function getValue() {
                var service = filter.get('mlt_service');
                return (service === 'movit.lift_gamma_gain' || service === 'placebo.movit.lift_gamma_gain') ? Math.min(value, 99.6) : value;
            }

            minimumValue: 0
            maximumValue: 100
            decimals: 1
            suffix: ' %'
            onValueChanged: {
                if (_blockUpdate)
                    return;
                filter.startUndoParameterCommand(levelLabel.text);
                updateFilter(getPosition());
                filter.endUndoCommand();
            }
        }

        Shotcut.UndoButton {
            onClicked: contrastSlider.value = 50
        }

        Shotcut.KeyframesButton {
            id: keyframesButton

            onToggled: {
                if (_blockUpdate)
                    return;
                filter.startUndoParameterCommand(levelLabel.text);
                var value = contrastSlider.getValue() / 100;
                _blockUpdate = true;
                filter.blockSignals = true;
                filter.resetProperty(gammaRParam);
                filter.resetProperty(gammaGParam);
                filter.resetProperty(gammaBParam);
                filter.resetProperty(gainRParam);
                filter.resetProperty(gainGParam);
                filter.resetProperty(gainBParam);
                filter.blockSignals = false;
                if (checked) {
                    filter.animateIn = filter.animateOut = 0;
                    _blockUpdate = false;
                    var position = getPosition();
                    filter.set(gammaRParam, (1 - value) * gammaFactor, position);
                    filter.set(gammaGParam, (1 - value) * gammaFactor, position);
                    filter.set(gammaBParam, (1 - value) * gammaFactor, position);
                    filter.set(gainRParam, value * gainFactor, position);
                    filter.set(gainGParam, value * gainFactor, position);
                    filter.set(gainBParam, value * gainFactor, position);
                } else {
                    _blockUpdate = false;
                    filter.set(gammaRParam, (1 - value) * gammaFactor);
                    filter.set(gammaGParam, (1 - value) * gammaFactor);
                    filter.set(gammaBParam, (1 - value) * gammaFactor);
                    filter.set(gainRParam, value * gainFactor);
                    filter.set(gainGParam, value * gainFactor);
                    filter.set(gainBParam, value * gainFactor);
                }
                filter.endUndoCommand();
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
            updateFilter(null);
        }

        function onOutChanged() {
            updateFilter(null);
        }

        function onAnimateInChanged() {
            updateFilter(null);
        }

        function onAnimateOutChanged() {
            updateFilter(null);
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

    Connections {
        function onKeyframeAdded(parameter, position) {
            middleValue = filter.getDouble(parameter, position) / gainFactor;
            filter.set(gainRParam, middleValue * gainFactor, position);
            filter.set(gainGParam, middleValue * gainFactor, position);
            filter.set(gainBParam, middleValue * gainFactor, position);
            var gamma = (1 - middleValue) * gammaFactor;
            filter.set(gammaRParam, gamma, position);
            filter.set(gammaGParam, gamma, position);
            filter.set(gammaBParam, gamma, position);
        }

        target: parameters
    }
}
