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
    property string sizeXParam: 'av.sizeX'
    property string sizeYParam: 'av.sizeY'
    property string planesParam: 'av.planes'
    property int radiusDefault: 3
    property int radiusMinimum: 1
    property int planesDefault: 15

    function planesValue() {
        const text = filter.get(planesParam);
        if (text === undefined || text === null || text === '')
            return planesDefault;
        const value = parseInt(text);
        return isNaN(value) ? planesDefault : value;
    }

    function setPlanesControls() {
        const value = planesValue();
        yToggle.checked = value & (1 << 0);
        uToggle.checked = value & (1 << 1);
        vToggle.checked = value & (1 << 2);
        aToggle.checked = value & (1 << 3);
    }

    function updatePlanes(bit) {
        let value = planesValue();
        value ^= 1 << bit;
        filter.set(planesParam, value);
    }

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        sizeXSlider.value = filter.getDouble(sizeXParam, position);
        sizeXKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(sizeXParam) > 0;
        sizeYSlider.value = filter.getDouble(sizeYParam, position);
        sizeYKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(sizeYParam) > 0;
        setPlanesControls();
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        sizeXSlider.enabled = enabled;
        sizeYSlider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(sizeXParam, Math.round(sizeXSlider.value), sizeXKeyframesButton, null);
        updateFilter(sizeYParam, Math.round(sizeYSlider.value), sizeYKeyframesButton, null);
    }

    keyframableParameters: [sizeXParam, sizeYParam]
    startValues: [radiusMinimum, radiusMinimum]
    middleValues: [radiusDefault, radiusDefault]
    endValues: [radiusMinimum, radiusMinimum]
    width: 420
    height: 180

    Component.onCompleted: {
        if (filter.isNew) {
            filter.set(sizeXParam, radiusDefault);
            filter.set(sizeYParam, radiusDefault);
            filter.set(planesParam, planesDefault);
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
            parameters: [sizeXParam, sizeYParam, planesParam]
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                setControls();
                initializeSimpleKeyframes();
            }
        }

        Label {
            text: qsTr('Horizontal')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Horizontal radius, in pixels.')
            }
        }

        Shotcut.SliderSpinner {
            id: sizeXSlider
            minimumValue: radiusMinimum
            maximumValue: 32
            decimals: 0
            stepSize: 1
            suffix: ' px'
            onValueChanged: updateFilter(sizeXParam, Math.round(value), sizeXKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: sizeXSlider.value = radiusDefault
        }

        Shotcut.KeyframesButton {
            id: sizeXKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, sizeXParam, Math.round(sizeXSlider.value));
            }
        }

        Label {
            text: qsTr('Vertical')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Vertical radius, in pixels.')
            }
        }

        Shotcut.SliderSpinner {
            id: sizeYSlider
            minimumValue: radiusMinimum
            maximumValue: 32
            decimals: 0
            stepSize: 1
            suffix: ' px'
            onValueChanged: updateFilter(sizeYParam, Math.round(value), sizeYKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: sizeYSlider.value = radiusDefault
        }

        Shotcut.KeyframesButton {
            id: sizeYKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, sizeYParam, Math.round(sizeYSlider.value));
            }
        }

        Label {
            text: qsTr('Planes')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Which image planes to blur.')
            }
        }

        RowLayout {
            Layout.columnSpan: 2
            spacing: 10

            Shotcut.ToggleButton {
                id: yToggle
                text: qsTr('Y', 'Luma plane')
                implicitWidth: 22
                onClicked: updatePlanes(0)

                Shotcut.HoverTip {
                    text: qsTr('Luma')
                }
            }

            Shotcut.ToggleButton {
                id: uToggle
                text: qsTr('U', 'First chroma plane')
                implicitWidth: 22
                onClicked: updatePlanes(1)

                Shotcut.HoverTip {
                    text: qsTr('Chroma U')
                }
            }

            Shotcut.ToggleButton {
                id: vToggle
                text: qsTr('V', 'Second chroma plane')
                implicitWidth: 22
                onClicked: updatePlanes(2)

                Shotcut.HoverTip {
                    text: qsTr('Chroma V')
                }
            }

            Shotcut.ToggleButton {
                id: aToggle
                text: qsTr('A', 'Alpha plane')
                implicitWidth: 22
                onClicked: updatePlanes(3)

                Shotcut.HoverTip {
                    text: qsTr('Alpha')
                }
            }

            Item {
                Layout.fillWidth: true
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                filter.set(planesParam, planesDefault);
                setPlanesControls();
            }
        }

        Item {
            Layout.fillWidth: true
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
