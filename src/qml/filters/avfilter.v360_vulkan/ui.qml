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
import "fov.js" as Fov

Shotcut.KeyframableFilter {
    id: root

    property string inputParam: 'av.input'
    property string outputParam: 'av.output'
    property string yawParam: 'av.yaw'
    property string pitchParam: 'av.pitch'
    property string rollParam: 'av.roll'
    property string rorderParam: 'av.rorder'
    property string hFovParam: 'av.h_fov'
    property string vFovParam: 'av.v_fov'
    property string linkFovParam: 'shotcut:linkFov'

    property string inputDefault: 'equirect'
    property string outputDefault: 'flat'
    property double yawDefault: 0.0
    property double pitchDefault: 0.0
    property double rollDefault: 0.0
    property string rorderDefault: 'rpy'
    property string currentOutput: outputDefault
    property var fovDefaults: Fov.defaults(outputDefault, profile)
    property double hFovDefault: fovDefaults.h
    property double vFovDefault: fovDefaults.v
    property bool linkFovDefault: true

    function projectionIndex(model, value, fallbackValue) {
        const normalized = Fov.normalizeProjection(value, fallbackValue);
        for (let i = 0; i < model.count; i++) {
            if (model.get(i).value === normalized)
                return i;
        }
        for (let i = 0; i < model.count; i++) {
            if (model.get(i).value === fallbackValue)
                return i;
        }
        return 0;
    }

    function setControls() {
        const position = getPosition();
        blockUpdate = true;
        currentOutput = Fov.normalizeProjection(filter.get(outputParam), outputDefault);
        inputCombo.currentIndex = projectionIndex(inputModel, filter.get(inputParam), inputDefault);
        outputCombo.currentIndex = projectionIndex(outputModel, currentOutput, outputDefault);
        yawSlider.value = filter.getDouble(yawParam, position);
        yawKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(yawParam) > 0;
        pitchSlider.value = filter.getDouble(pitchParam, position);
        pitchKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(pitchParam) > 0;
        rollSlider.value = filter.getDouble(rollParam, position);
        rollKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(rollParam) > 0;
        hFovSlider.value = filter.getDouble(hFovParam, position);
        hFovKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(hFovParam) > 0;
        vFovSlider.value = filter.getDouble(vFovParam, position);
        vFovKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0
            && filter.keyframeCount(vFovParam) > 0;
        linkFovCheckBox.checked = Fov.isLinked(filter.get(linkFovParam));
        blockUpdate = false;
        enableControls(isSimpleKeyframesActive());
    }

    function enableControls(enabled) {
        yawSlider.enabled = enabled;
        pitchSlider.enabled = enabled;
        rollSlider.enabled = enabled;
        hFovSlider.enabled = enabled;
        vFovSlider.enabled = enabled;
    }

    function updateSimpleKeyframes() {
        updateFilter(yawParam, yawSlider.value, yawKeyframesButton, null);
        updateFilter(pitchParam, pitchSlider.value, pitchKeyframesButton, null);
        updateFilter(rollParam, rollSlider.value, rollKeyframesButton, null);
        updateFilter(hFovParam, hFovSlider.value, hFovKeyframesButton, null);
        updateFilter(vFovParam, vFovSlider.value, vFovKeyframesButton, null);
    }

    function syncPeerFov(fromHorizontal, value, peerParam, peerSlider, peerButton, position) {
        const peerValue = Fov.linkedPeer(fromHorizontal, value, currentOutput, profile);
        blockUpdate = true;
        peerSlider.value = peerValue;
        blockUpdate = false;
        updateFilter(peerParam, peerValue, peerButton, position);
    }

    function updateFov(param, value, button, peerParam, peerSlider, peerButton) {
        if (blockUpdate)
            return;
        const position = getPosition();
        if (linkFovCheckBox.checked) {
            filter.blockSignals = true;
            syncPeerFov(param === hFovParam, value, peerParam, peerSlider, peerButton, position);
            filter.blockSignals = false;
        }
        updateFilter(param, value, button, position);
    }

    function setOutputProjection(output) {
        if (output === currentOutput)
            return;
        const oldH = hFovSlider.value;
        const oldV = vFovSlider.value;
        blockUpdate = true;
        currentOutput = output;
        blockUpdate = false;
        if (isSimpleKeyframesActive()) {
            const position = getPosition();
            const maxAngle = Fov.max(output);
            const clampedH = Fov.clamp(oldH, Fov.MIN_FOV, maxAngle);
            const nextV = linkFovCheckBox.checked
                ? Fov.linkedPeer(true, clampedH, output, profile)
                : Fov.clamp(oldV, Fov.MIN_FOV, maxAngle);
            filter.blockSignals = true;
            if (clampedH !== oldH)
                updateFilter(hFovParam, clampedH, hFovKeyframesButton, position);
            if (nextV !== oldV)
                updateFilter(vFovParam, nextV, vFovKeyframesButton, position);
            filter.blockSignals = false;
        }
        filter.set(outputParam, output);
    }

    function resetFov(isHorizontal) {
        if (!isSimpleKeyframesActive())
            return;
        const d = Fov.defaults(currentOutput, profile);
        if (!linkFovCheckBox.checked) {
            if (isHorizontal)
                hFovSlider.value = d.h;
            else
                vFovSlider.value = d.v;
            return;
        }
        const position = getPosition();
        const hChanged = hFovSlider.value !== d.h;
        const vChanged = vFovSlider.value !== d.v;
        if (!hChanged && !vChanged)
            return;
        blockUpdate = true;
        hFovSlider.value = d.h;
        vFovSlider.value = d.v;
        blockUpdate = false;
        filter.blockSignals = hChanged && vChanged;
        if (vChanged)
            updateFilter(vFovParam, d.v, vFovKeyframesButton, position);
        filter.blockSignals = false;
        if (hChanged)
            updateFilter(hFovParam, d.h, hFovKeyframesButton, position);
    }

    function toggleFovKeyframes(checked, param, value, peerParam, peerSlider, peerButton) {
        enableControls(true);
        toggleKeyframes(checked, param, value);
        if (linkFovCheckBox.checked && peerButton.checked !== checked) {
            peerButton.checked = checked;
            toggleKeyframes(checked, peerParam, peerSlider.value);
        }
    }

    keyframableParameters: [yawParam, pitchParam, rollParam, hFovParam, vFovParam]
    startValues: [yawDefault, pitchDefault, rollDefault, hFovDefault, vFovDefault]
    middleValues: [yawDefault, pitchDefault, rollDefault, hFovDefault, vFovDefault]
    endValues: [yawDefault, pitchDefault, rollDefault, hFovDefault, vFovDefault]
    width: 420
    height: 370

    Component.onCompleted: {
        if (filter.isNew) {
            filter.blockSignals = true;
            filter.set(inputParam, inputDefault);
            filter.set(outputParam, outputDefault);
            filter.set(yawParam, yawDefault);
            filter.set(pitchParam, pitchDefault);
            filter.set(rollParam, rollDefault);
            filter.set(rorderParam, rorderDefault);
            filter.set(hFovParam, hFovDefault);
            filter.set(vFovParam, vFovDefault);
            filter.set(linkFovParam, linkFovDefault ? 1 : 0);
            filter.savePreset(preset.parameters);
            filter.blockSignals = false;
        } else if (!filter.get(rorderParam)) {
            filter.set(rorderParam, rorderDefault);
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
            parameters: [inputParam, outputParam, yawParam, pitchParam, rollParam, rorderParam, hFovParam, vFovParam, linkFovParam]
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                setControls();
                initializeSimpleKeyframes();
            }
        }

        Label {
            text: qsTr('Input')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Input projection format.')
            }
        }

        Shotcut.ComboBox {
            id: inputCombo
            implicitWidth: 200
            textRole: 'text'
            model: ListModel {
                id: inputModel

                ListElement {
                    text: qsTr('Equirectangular')
                    value: 'equirect'
                }

                ListElement {
                    text: qsTr('Flat')
                    value: 'flat'
                }

                ListElement {
                    text: qsTr('Dual Fisheye')
                    value: 'dfisheye'
                }

                ListElement {
                    text: qsTr('Stereographic')
                    value: 'sg'
                }

                ListElement {
                    text: qsTr('Fisheye')
                    value: 'fisheye'
                }
            }
            onActivated: index => {
                if (!blockUpdate)
                    filter.set(inputParam, inputModel.get(index).value);
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                inputCombo.currentIndex = projectionIndex(inputModel, inputDefault, inputDefault);
                filter.set(inputParam, inputDefault);
            }
        }

        Item {
            Layout.fillWidth: true
        }

        Label {
            text: qsTr('Output')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Output projection format.')
            }
        }

        Shotcut.ComboBox {
            id: outputCombo
            implicitWidth: 200
            textRole: 'text'
            model: ListModel {
                id: outputModel

                ListElement {
                    text: qsTr('Equirectangular')
                    value: 'equirect'
                }

                ListElement {
                    text: qsTr('Equi-Angular Cubemap')
                    value: 'eac'
                }

                ListElement {
                    text: qsTr('Flat')
                    value: 'flat'
                }

                ListElement {
                    text: qsTr('Dual Fisheye')
                    value: 'dfisheye'
                }

                ListElement {
                    text: qsTr('Stereographic')
                    value: 'sg'
                }

                ListElement {
                    text: qsTr('Fisheye')
                    value: 'fisheye'
                }
            }
            onActivated: index => {
                if (!blockUpdate)
                    setOutputProjection(outputModel.get(index).value);
            }
        }

        Shotcut.UndoButton {
            onClicked: setOutputProjection(outputDefault)
        }

        Item {
            Layout.fillWidth: true
        }

        Label {
            text: qsTr('Yaw')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.SliderSpinner {
            id: yawSlider
            minimumValue: -180
            maximumValue: 180
            spinnerWidth: 110
            decimals: 2
            stepSize: 1
            suffix: qsTr(' deg', 'degrees')
            onValueChanged: updateFilter(yawParam, value, yawKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: yawSlider.value = yawDefault
        }

        Shotcut.KeyframesButton {
            id: yawKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, yawParam, yawSlider.value);
            }
        }

        Label {
            text: qsTr('Pitch', 'rotation around the side-to-side axis (roll, pitch, yaw)')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.SliderSpinner {
            id: pitchSlider
            minimumValue: -180
            maximumValue: 180
            spinnerWidth: 110
            decimals: 2
            stepSize: 1
            suffix: qsTr(' deg', 'degrees')
            onValueChanged: updateFilter(pitchParam, value, pitchKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: pitchSlider.value = pitchDefault
        }

        Shotcut.KeyframesButton {
            id: pitchKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, pitchParam, pitchSlider.value);
            }
        }

        Label {
            text: qsTr('Roll')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.SliderSpinner {
            id: rollSlider
            minimumValue: -180
            maximumValue: 180
            spinnerWidth: 110
            decimals: 2
            stepSize: 1
            suffix: qsTr(' deg', 'degrees')
            onValueChanged: updateFilter(rollParam, value, rollKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: rollSlider.value = rollDefault
        }

        Shotcut.KeyframesButton {
            id: rollKeyframesButton
            onToggled: {
                enableControls(true);
                toggleKeyframes(checked, rollParam, rollSlider.value);
            }
        }

        Label {
            text: qsTr('Horizontal FOV', 'field of view')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Output horizontal field of view in degrees.')
            }
        }

        Shotcut.SliderSpinner {
            id: hFovSlider
            minimumValue: Fov.MIN_FOV
            maximumValue: Fov.max(currentOutput)
            spinnerWidth: 110
            decimals: 2
            stepSize: 1
            suffix: qsTr(' deg', 'degrees')
            onValueChanged: updateFov(hFovParam, value, hFovKeyframesButton, vFovParam, vFovSlider, vFovKeyframesButton)
        }

        Shotcut.UndoButton {
            onClicked: resetFov(true)
        }

        Shotcut.KeyframesButton {
            id: hFovKeyframesButton
            onToggled: toggleFovKeyframes(checked, hFovParam, hFovSlider.value, vFovParam, vFovSlider, vFovKeyframesButton)
        }

        Label {
            text: qsTr('Vertical FOV', 'field of view')
            Layout.alignment: Qt.AlignRight

            Shotcut.HoverTip {
                text: qsTr('Output vertical field of view in degrees.')
            }
        }

        Shotcut.SliderSpinner {
            id: vFovSlider
            minimumValue: Fov.MIN_FOV
            maximumValue: Fov.max(currentOutput)
            spinnerWidth: 110
            decimals: 2
            stepSize: 1
            suffix: qsTr(' deg', 'degrees')
            onValueChanged: updateFov(vFovParam, value, vFovKeyframesButton, hFovParam, hFovSlider, hFovKeyframesButton)
        }

        Shotcut.UndoButton {
            onClicked: resetFov(false)
        }

        Shotcut.KeyframesButton {
            id: vFovKeyframesButton
            onToggled: toggleFovKeyframes(checked, vFovParam, vFovSlider.value, hFovParam, hFovSlider, hFovKeyframesButton)
        }

        Item {
            width: 1
        }

        CheckBox {
            id: linkFovCheckBox
            Layout.columnSpan: 3
            text: qsTr('Link horizontal and vertical FOV')
            checked: linkFovDefault
            onClicked: {
                if (checked && isSimpleKeyframesActive()) {
                    filter.blockSignals = true;
                    syncPeerFov(true, hFovSlider.value, vFovParam, vFovSlider, vFovKeyframesButton, getPosition());
                    filter.blockSignals = false;
                }
                filter.set(linkFovParam, checked ? 1 : 0);
            }
        }

        Item {
            width: 1
        }

        Shotcut.Button {
            Layout.columnSpan: 3
            text: qsTr('Copy Parameters')
            onClicked: filter.copyParameters()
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
