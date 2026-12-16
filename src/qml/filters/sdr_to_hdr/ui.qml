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

Item {
    id: root

    property bool blockUpdate: true
    property string curveParam: 'tonemapping'
    property string curveDefault: 'spline'
    property string peakParam: 'target_peak'
    property double peakDefault: 1000
    property string contrastParam: 'contrast'
    property double contrastDefault: 0.5
    property string gamutParam: 'gamut_expansion'
    property bool gamutDefault: false
    property var allParams: [curveParam, peakParam, contrastParam, gamutParam]
    property var curveValues: ['spline', 'bt.2446a', 'linear', 'linearlight']

    function setControls() {
        blockUpdate = true;
        let curve = filter.get(curveParam);
        if (curve === 'bt2446a')
            curve = 'bt.2446a';
        else if (curve === 'linear_light')
            curve = 'linearlight';
        const curveIndex = curveValues.indexOf(curve);
        curveCombo.currentIndex = curveIndex >= 0 ? curveIndex : 0;
        const peakVal = filter.getDouble(peakParam);
        peakSlider.value = peakVal >= peakSlider.minimumValue && peakVal <= peakSlider.maximumValue ? peakVal : peakDefault;
        const contrastText = filter.get(contrastParam);
        const contrastVal = (contrastText === undefined || contrastText === null || contrastText === '') ? contrastDefault : filter.getDouble(contrastParam);
        contrastSlider.value = contrastVal >= contrastSlider.minimumValue && contrastVal <= contrastSlider.maximumValue ? contrastVal : contrastDefault;
        const gamutText = filter.get(gamutParam);
        if (gamutText === undefined || gamutText === null || gamutText === '')
            gamutCheckBox.checked = gamutDefault;
        else
            gamutCheckBox.checked = gamutText !== '0' && gamutText !== 'false';
        blockUpdate = false;
    }

    width: 350
    height: 180

    Component.onCompleted: {
        if (filter.isNew) {
            filter.blockSignals = true;
            filter.set(curveParam, curveDefault);
            filter.set(peakParam, peakDefault);
            filter.set(contrastParam, contrastDefault);
            filter.set(gamutParam, gamutDefault ? 1 : 0);
            filter.savePreset(allParams);
            filter.blockSignals = false;
        }
        setControls();
    }

    GridLayout {
        columns: 3
        anchors.fill: parent
        anchors.margins: 8

        Label {
            text: qsTr('Preset')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.Preset {
            id: preset

            Layout.columnSpan: 2
            parameters: allParams
            onPresetSelected: setControls()
        }

        Label {
            text: qsTr('Curve')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Inverse tone mapping curve used to expand SDR luminance into HDR.')
            }
        }

        Shotcut.ComboBox {
            id: curveCombo

            implicitWidth: 180
            model: [qsTr('Spline'), 'BT.2446A', qsTr('Linear (PQ)'), qsTr('Linear Light')]
            onActivated: {
                if (!blockUpdate)
                    filter.set(curveParam, curveValues[currentIndex]);
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                curveCombo.currentIndex = 0;
                filter.set(curveParam, curveDefault);
            }
        }

        Label {
            text: qsTr('Target peak')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Target HDR peak luminance in nits.')
            }
        }

        Shotcut.SliderSpinner {
            id: peakSlider

            minimumValue: 203
            maximumValue: 10000
            stepSize: 10
            decimals: 0
            suffix: qsTr(' nits')
            onValueChanged: {
                if (!blockUpdate)
                    filter.set(peakParam, value);
            }
        }

        Shotcut.UndoButton {
            onClicked: peakSlider.value = peakDefault
        }

        Label {
            text: qsTr('Contrast')
            enabled: curveCombo.currentIndex === 0
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Spline contrast. Higher values preserve midtones and lift highlights; lower values lift midtones more uniformly.')
            }
        }

        Shotcut.SliderSpinner {
            id: contrastSlider

            enabled: curveCombo.currentIndex === 0
            minimumValue: 0.0
            maximumValue: 1.5
            stepSize: 0.05
            decimals: 2
            onValueChanged: {
                if (!blockUpdate)
                    filter.set(contrastParam, value);
            }
        }

        Shotcut.UndoButton {
            enabled: curveCombo.currentIndex === 0
            onClicked: contrastSlider.value = contrastDefault
        }

        Item {
            implicitWidth: 1
        }

        CheckBox {
            id: gamutCheckBox

            text: qsTr('Expand color gamut')
            onClicked: {
                if (!blockUpdate)
                    filter.set(gamutParam, checked ? 1 : 0);
            }

            Shotcut.HoverTip {
                text: qsTr('Expand SDR (BT.709/sRGB) chroma into the wider BT.2020 color gamut.')
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                gamutCheckBox.checked = gamutDefault;
                filter.set(gamutParam, gamutDefault ? 1 : 0);
            }
        }

        Item {
            Layout.columnSpan: 3
            Layout.fillHeight: true
        }
    }

    Connections {
        function onChanged() {
            setControls();
        }

        function onPropertyChanged() {
            setControls();
        }

        target: filter
    }
}
