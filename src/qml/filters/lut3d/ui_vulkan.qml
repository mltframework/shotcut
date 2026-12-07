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
import org.shotcut.qml as Shotcut

Shotcut.KeyframableFilter {
    id: lut3dRoot

    property string resourceParam: 'resource'
    property string intensityParam: 'intensity'
    property real intensityDefault: 1.0

    function updateFileLabel() {
        const resource = filter.get(resourceParam);
        lutFile.url = resource;
        if (lutFile.exists()) {
            fileLabel.text = lutFile.fileName;
            fileLabel.color = activePalette.text;
            fileLabelTip.text = lutFile.filePath;
        } else {
            fileLabel.text = qsTr('No File Loaded');
            fileLabel.color = 'red';
            fileLabelTip.text = qsTr('No 3D LUT file loaded.\nClick "Open" to load a file.');
        }
    }

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        intensitySlider.value = filter.getDouble(intensityParam, position) * intensitySlider.maximumValue;
        intensityKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0 && filter.keyframeCount(intensityParam) > 0;
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        intensitySlider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(intensityParam, intensitySlider.value / intensitySlider.maximumValue, intensityKeyframesButton, null);
    }

    keyframableParameters: [intensityParam]
    startValues: [0.0]
    middleValues: [intensityDefault]
    endValues: [0.0]
    width: 350
    height: 120

    Component.onCompleted: {
        if (filter.isNew) {
            filter.set(intensityParam, intensityDefault);
            filter.savePreset(preset.parameters);
        }
        updateFileLabel();
        setControls();
    }

    SystemPalette {
        id: activePalette

        colorGroup: SystemPalette.Active
    }

    Shotcut.File {
        id: lutFile
    }

    Shotcut.FileDialog {
        id: fileDialog

        nameFilters: ['Iridas (*.cube)', 'All Files (*)']
        onAccepted: {
            lutFile.url = fileDialog.selectedFile;
            settings.openPath = lutFile.path;
            fileLabel.text = lutFile.fileName;
            fileLabel.color = activePalette.text;
            fileLabelTip.text = lutFile.filePath;
            filter.set(resourceParam, lutFile.url);
        }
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
            id: preset

            Layout.columnSpan: 3
            parameters: [resourceParam, intensityParam]
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                initializeSimpleKeyframes();
                updateFileLabel();
                setControls();
            }
        }

        Shotcut.Button {
            id: openButton

            text: qsTr('Open...')
            Layout.alignment: Qt.AlignRight
            onClicked: {
                fileDialog.title = qsTr('Open 3D LUT File');
                fileDialog.open();
            }
        }

        Label {
            id: fileLabel

            Layout.columnSpan: 3
            Layout.fillWidth: true
            elide: Text.ElideMiddle

            Shotcut.HoverTip {
                id: fileLabelTip
            }
        }

        Label {
            text: qsTr('Intensity')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.SliderSpinner {
            id: intensitySlider

            minimumValue: 0
            maximumValue: 100
            decimals: 1
            suffix: ' %'
            onValueChanged: updateFilter(intensityParam, value / maximumValue, intensityKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: intensitySlider.value = intensityDefault * intensitySlider.maximumValue
        }

        Shotcut.KeyframesButton {
            id: intensityKeyframesButton

            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, intensityParam, intensitySlider.value / intensitySlider.maximumValue);
            }
        }

        Item {
            Layout.fillHeight: true
            Layout.columnSpan: 4
        }
    }

    Connections {
        function onChanged() {
            updateFileLabel();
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
            if (!name || name === resourceParam)
                updateFileLabel();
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
