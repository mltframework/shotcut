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
    property string debandParam: 'deband'
    property bool debandDefault: true
    property string iterationsParam: 'deband_iterations'
    property int iterationsDefault: 1
    property string ditheringParam: 'dithering'
    property string ditheringDefault: 'blue'
    property var allParams: [debandParam, iterationsParam, ditheringParam]

    function ditheringIndex(value) {
        for (let i = 0; i < ditheringModel.count; i++) {
            if (ditheringModel.get(i).value === value)
                return i;
        }
        return 0;
    }

    function setControls() {
        blockUpdate = true;
        const debandText = filter.get(debandParam);
        if (debandText === undefined || debandText === null || debandText === '')
            debandCheckBox.checked = debandDefault;
        else
            debandCheckBox.checked = debandText !== '0' && debandText !== 'false';
        const iterVal = Math.round(filter.getDouble(iterationsParam));
        iterationsSlider.value = iterVal >= iterationsSlider.minimumValue && iterVal <= iterationsSlider.maximumValue ? iterVal : iterationsDefault;
        ditheringCombo.currentIndex = ditheringIndex(filter.get(ditheringParam));
        blockUpdate = false;
    }

    width: 350
    height: 160

    Component.onCompleted: {
        if (filter.isNew) {
            filter.blockSignals = true;
            filter.set(debandParam, debandDefault ? 1 : 0);
            filter.set(iterationsParam, iterationsDefault);
            filter.set(ditheringParam, ditheringDefault);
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

        Item {
            implicitWidth: 1
        }

        CheckBox {
            id: debandCheckBox

            text: qsTr('Deband')
            onClicked: {
                if (!blockUpdate)
                    filter.set(debandParam, checked ? 1 : 0);
            }

            Shotcut.HoverTip {
                text: qsTr('Enable debanding to reduce color banding artifacts.')
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                debandCheckBox.checked = debandDefault;
                filter.set(debandParam, debandDefault ? 1 : 0);
            }
        }

        Label {
            text: qsTr('Iterations')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Number of debanding iterations. Higher values are slower but more effective.')
            }
        }

        Shotcut.SliderSpinner {
            id: iterationsSlider

            enabled: debandCheckBox.checked
            minimumValue: 1
            maximumValue: 4
            stepSize: 1
            decimals: 0
            onValueChanged: {
                if (!blockUpdate)
                    filter.set(iterationsParam, Math.round(value));
            }
        }

        Shotcut.UndoButton {
            enabled: debandCheckBox.checked
            onClicked: iterationsSlider.value = iterationsDefault
        }

        Label {
            text: qsTr('Dithering')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Dithering method used to reduce quantization banding.')
            }
        }

        Shotcut.ComboBox {
            id: ditheringCombo

            implicitWidth: 200
            textRole: 'text'
            model: ListModel {
                id: ditheringModel

                ListElement {
                    text: qsTr('Blue noise')
                    value: 'blue'
                }

                ListElement {
                    text: qsTr('Ordered LUT')
                    value: 'ordered_lut'
                }

                ListElement {
                    text: qsTr('White noise')
                    value: 'white'
                }

                ListElement {
                    text: qsTr('None')
                    value: 'none'
                }
            }
            onActivated: index => {
                if (!blockUpdate)
                    filter.set(ditheringParam, ditheringModel.get(index).value);
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                ditheringCombo.currentIndex = ditheringIndex(ditheringDefault);
                filter.set(ditheringParam, ditheringDefault);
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
