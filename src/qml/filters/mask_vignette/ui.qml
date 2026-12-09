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
    property string radiusParam: 'filter.param.radius'
    property string innerRadiusParam: 'filter.param.inner_radius'
    property double radiusDefault: 0.5
    property double innerRadiusDefault: 0.5

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        radiusSlider.value = filter.getDouble(radiusParam, position) * 100;
        radiusKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0 && filter.keyframeCount(radiusParam) > 0;
        innerSlider.value = filter.getDouble(innerRadiusParam, position) * 100;
        innerKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0 && filter.keyframeCount(innerRadiusParam) > 0;
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        radiusSlider.enabled = enabled;
        innerSlider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(radiusParam, radiusSlider.value / 100, radiusKeyframesButton, null);
        updateFilter(innerRadiusParam, innerSlider.value / 100, innerKeyframesButton, null);
    }

    keyframableParameters: [radiusParam, innerRadiusParam]
    startValues: [0, 0]
    middleValues: [radiusDefault, innerRadiusDefault]
    endValues: [0, 0]
    width: 350
    height: 200

    Component.onCompleted: {
        if (filter.isNew) {
            filter.set('filter', 'placebo.movit.vignette');
            filter.set('filter.param.channels', 8);
            filter.set(radiusParam, radiusDefault);
            filter.set(innerRadiusParam, innerRadiusDefault);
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
            parameters: [radiusParam, innerRadiusParam]
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                setControls();
                initializeSimpleKeyframes();
            }
        }

        Label {
            id: radiusLabel
            text: qsTr('Outer radius')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Width of the soft mask falloff outside the inner radius.')
            }
        }

        Shotcut.SliderSpinner {
            id: radiusSlider
            minimumValue: 0
            maximumValue: 100
            suffix: ' %'
            onValueChanged: {
                if (blockUpdate)
                    return;
                filter.startUndoParameterCommand(radiusLabel.text);
                updateFilter(radiusParam, value / 100, radiusKeyframesButton, getPosition());
                filter.endUndoCommand();
            }
        }

        Shotcut.UndoButton {
            onClicked: radiusSlider.value = radiusDefault * 100
        }

        Shotcut.KeyframesButton {
            id: radiusKeyframesButton
            onToggled: {
                filter.startUndoParameterCommand(radiusLabel.text);
                enableControls(true);
                toggleKeyframes(checked, radiusParam, radiusSlider.value / 100);
                filter.endUndoCommand();
            }
        }

        Label {
            id: innerLabel
            text: qsTr('Inner radius')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Radius of the fully opaque center circle of the mask.')
            }
        }

        Shotcut.SliderSpinner {
            id: innerSlider
            minimumValue: 0
            maximumValue: 100
            suffix: ' %'
            onValueChanged: {
                if (blockUpdate)
                    return;
                filter.startUndoParameterCommand(innerLabel.text);
                updateFilter(innerRadiusParam, value / 100, innerKeyframesButton, getPosition());
                filter.endUndoCommand();
            }
        }

        Shotcut.UndoButton {
            onClicked: innerSlider.value = innerRadiusDefault * 100
        }

        Shotcut.KeyframesButton {
            id: innerKeyframesButton
            onToggled: {
                filter.startUndoParameterCommand(innerLabel.text);
                enableControls(true);
                toggleKeyframes(checked, innerRadiusParam, innerSlider.value / 100);
                filter.endUndoCommand();
            }
        }

        Shotcut.TipBox {
            Layout.columnSpan: parent.columns
            Layout.fillWidth: true
            Layout.margins: 10
            text: qsTr('Tip: Mask other video filters by adding filters after this one followed by <b>Mask: Apply</b>')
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
