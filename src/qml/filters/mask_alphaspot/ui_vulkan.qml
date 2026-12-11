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
    property string rectProperty: 'filter.rect'
    property string paramOperation: 'filter.operation'
    property string paramShape: 'filter.shape'
    property string paramRotation: 'filter.rotation'
    property string paramSoftness: 'filter.softness'
    property string paramRadius: 'filter.radius'
    property string paramInvert: 'filter.invert'
    property string startValueRect: '_shotcut:startValue'
    property string middleValueRect: '_shotcut:middleValue'
    property string endValueRect: '_shotcut:endValue'
    property rect filterRect

    function setControls() {
        var position = getPosition();
        blockUpdate = true;
        var currentOp = filter.get(paramOperation);
        for (var i = 0; i < operationModel.count; ++i) {
            if (operationModel.get(i).value === currentOp) {
                operationCombo.currentIndex = i;
                break;
            }
        }
        var currentShape = filter.get(paramShape);
        for (var j = 0; j < shapeModel.count; ++j) {
            if (shapeModel.get(j).value === currentShape) {
                shapeCombo.currentIndex = j;
                break;
            }
        }
        rotationSlider.value = filter.getDouble(paramRotation, position);
        rotationKeyframesButton.checked = filter.keyframeCount(paramRotation) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
        softnessSlider.value = filter.getDouble(paramSoftness, position) * 100;
        softnessKeyframesButton.checked = filter.keyframeCount(paramSoftness) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
        radiusSlider.value = filter.getDouble(paramRadius, position) * 100;
        radiusKeyframesButton.checked = filter.keyframeCount(paramRadius) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
        invertCheckBox.checked = filter.getDouble(paramInvert) === 1;
        blockUpdate = false;
        rotationSlider.enabled = softnessSlider.enabled = radiusSlider.enabled = isSimpleKeyframesActive();
    }

    function setRectControls() {
        var position = getPosition();
        var newValue = filter.getRect(rectProperty, position);
        if (filterRect !== newValue) {
            filterRect = newValue;
            rectX.value = filterRect.x.toFixed();
            rectY.value = filterRect.y.toFixed();
            rectW.value = filterRect.width.toFixed();
            rectH.value = filterRect.height.toFixed();
        }
        var enabled = isSimpleKeyframesActive();
        rectX.enabled = rectY.enabled = rectW.enabled = rectH.enabled = enabled;
        positionKeyframesButton.checked = filter.keyframeCount(rectProperty) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
    }

    function updateFilterRect(position) {
        var rect;
        if (position !== null) {
            filter.blockSignals = true;
            if (position <= 0 && filter.animateIn > 0)
                filter.set(startValueRect, filterRect);
            else if (position >= filter.duration - 1 && filter.animateOut > 0)
                filter.set(endValueRect, filterRect);
            else
                filter.set(middleValueRect, filterRect);
            filter.blockSignals = false;
        }
        if (filter.animateIn > 0 || filter.animateOut > 0) {
            filter.resetProperty(rectProperty);
            positionKeyframesButton.checked = false;
            if (filter.animateIn > 0) {
                rect = filter.getRect(startValueRect);
                filter.set(rectProperty, rect, 0);
                rect = filter.getRect(middleValueRect);
                filter.set(rectProperty, rect, filter.animateIn - 1);
            }
            if (filter.animateOut > 0) {
                rect = filter.getRect(middleValueRect);
                filter.set(rectProperty, rect, filter.duration - filter.animateOut);
                rect = filter.getRect(endValueRect);
                filter.set(rectProperty, rect, filter.duration - 1);
            }
        } else if (!positionKeyframesButton.checked) {
            filter.resetProperty(rectProperty);
            rect = filter.getRect(middleValueRect);
            filter.set(rectProperty, rect);
        } else if (position !== null) {
            filter.set(rectProperty, filterRect, position);
        }
    }

    function updateParameters() {
        updateFilterRect(null);
        updateFilter(paramRotation, rotationSlider.value, rotationKeyframesButton, null);
        updateFilter(paramSoftness, softnessSlider.value / 100, softnessKeyframesButton, null);
        updateFilter(paramRadius, radiusSlider.value / 100, radiusKeyframesButton, null);
    }

    function applyTracking(motionTrackerRow, operation, frame) {
        motionTrackerModel.reset(filter, rectProperty, motionTrackerRow);
        const data = motionTrackerModel.trackingData(motionTrackerRow);
        let previous = null;
        let interval = motionTrackerModel.keyframeIntervalFrames(motionTrackerRow);
        let interpolation = Shotcut.KeyframesModel.SmoothNaturalInterpolation;
        filter.blockSignals = true;
        data.forEach(i => {
            let current = filter.getRect(rectProperty, frame);
            let x = 0;
            let y = 0;
            if (previous !== null) {
                x = i.x - previous.x;
                y = i.y - previous.y;
            }
            switch (operation) {
            case 'relativePos':
                current.x += x;
                current.y += y;
                break;
            case 'offsetPos':
                current.x -= x;
                current.y -= y;
                break;
            case 'absPos':
                current.x = i.x + i.width / 2 - current.width / 2;
                current.y = i.y + i.height / 2 - current.height / 2;
                interpolation = Shotcut.KeyframesModel.LinearInterpolation;
                break;
            case 'absSizePos':
                current.x = i.x;
                current.y = i.y;
                current.width = i.width;
                current.height = i.height;
                interpolation = Shotcut.KeyframesModel.LinearInterpolation;
                break;
            }
            previous = i;
            filter.set(rectProperty, current, frame, interpolation);
            frame += interval;
        });
        filter.blockSignals = false;
        parameters.reload();
    }

    keyframableParameters: [paramRotation, paramSoftness, paramRadius]
    startValues: [0, 0.2, 0]
    middleValues: [0, 0.2, 0]
    endValues: [0, 0.2, 0]
    width: 350
    height: 360
    Component.onCompleted: {
        filter.blockSignals = true;
        let defaultRect = Qt.rect(0.4 * profile.width, 0.4 * profile.height, 0.2 * profile.width, 0.2 * profile.height);
        filter.set(startValueRect, defaultRect);
        filter.set(middleValueRect, defaultRect);
        filter.set(endValueRect, defaultRect);
        if (filter.isNew) {
            filter.set('filter', 'placebo.matte');
            filter.set(paramOperation, 'overwrite');
            filter.set(paramShape, 'rectangle');
            filter.set(rectProperty, '40%/40%:20%x20%');
            filter.set(paramRotation, 0);
            filter.set(paramSoftness, 0.2);
            filter.set(paramRadius, 0);
            filter.set(paramInvert, 0);
            filter.savePreset(preset.parameters);
        } else {
            filter.set(middleValueRect, filter.getRect(rectProperty, filter.animateIn + 1));
            if (filter.animateIn > 0)
                filter.set(startValueRect, filter.getRect(rectProperty, 0));
            if (filter.animateOut > 0)
                filter.set(endValueRect, filter.getRect(rectProperty, filter.duration - 1));
            initializeSimpleKeyframes();
        }
        filter.blockSignals = false;
        setControls();
        setRectControls();
        if (filter.isNew)
            filter.set(rectProperty, filter.getRect(rectProperty));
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
            parameters: [paramOperation, paramShape, rectProperty, paramRotation, paramSoftness, paramRadius, paramInvert]
            onBeforePresetLoaded: {
                filterRect = Qt.rect(0, 0, 0, 0);
                filter.resetProperty(rectProperty);
                resetSimpleKeyframes();
            }
            onPresetSelected: {
                setControls();
                setRectControls();
                initializeSimpleKeyframes();
                filter.blockSignals = true;
                filter.set(middleValueRect, filter.getRect(rectProperty, filter.animateIn + 1));
                if (filter.animateIn > 0)
                    filter.set(startValueRect, filter.getRect(rectProperty, 0));
                if (filter.animateOut > 0)
                    filter.set(endValueRect, filter.getRect(rectProperty, filter.duration - 1));
                filter.blockSignals = false;
            }
        }

        Label {
            text: qsTr('Operation')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.ComboBox {
            id: operationCombo

            implicitWidth: 180
            textRole: 'text'
            onActivated: filter.set(paramOperation, operationModel.get(currentIndex).value)

            model: ListModel {
                id: operationModel

                ListElement {
                    text: qsTr('Overwrite')
                    value: 'overwrite'
                }

                ListElement {
                    text: qsTr('Maximum')
                    value: 'maximum'
                }

                ListElement {
                    text: qsTr('Minimum')
                    value: 'minimum'
                }

                ListElement {
                    text: qsTr('Add')
                    value: 'add'
                }

                ListElement {
                    text: qsTr('Subtract')
                    value: 'subtract'
                }
            }
        }

        Shotcut.UndoButton {
            Layout.columnSpan: 2
            onClicked: {
                filter.set(paramOperation, 'overwrite');
                operationCombo.currentIndex = 0;
            }
        }

        Label {
            text: qsTr('Shape')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.ComboBox {
            id: shapeCombo

            implicitWidth: 180
            textRole: 'text'
            onActivated: filter.set(paramShape, shapeModel.get(currentIndex).value)

            model: ListModel {
                id: shapeModel

                ListElement {
                    text: qsTr('Rectangle')
                    value: 'rectangle'
                }

                ListElement {
                    text: qsTr('Ellipse')
                    value: 'ellipse'
                }

                ListElement {
                    text: qsTr('Triangle')
                    value: 'triangle'
                }

                ListElement {
                    text: qsTr('Diamond')
                    value: 'diamond'
                }
            }
        }

        Shotcut.UndoButton {
            Layout.columnSpan: 2
            onClicked: {
                filter.set(paramShape, 'rectangle');
                shapeCombo.currentIndex = 0;
            }
        }

        Label {
            text: qsTr('Position')
            Layout.alignment: Qt.AlignRight
        }

        RowLayout {
            Shotcut.DoubleSpinBox {
                id: rectX

                Layout.minimumWidth: 100
                horizontalAlignment: Qt.AlignRight
                decimals: 0
                stepSize: 1
                from: -1e+09
                to: 1e+09
                onValueModified: {
                    if (filterRect.x !== value) {
                        filterRect.x = value;
                        updateFilterRect(getPosition());
                    }
                }
            }

            Label {
                text: ','
                Layout.minimumWidth: 20
                horizontalAlignment: Qt.AlignHCenter
            }

            Shotcut.DoubleSpinBox {
                id: rectY

                Layout.minimumWidth: 100
                horizontalAlignment: Qt.AlignRight
                decimals: 0
                stepSize: 1
                from: -1e+09
                to: 1e+09
                onValueModified: {
                    if (filterRect.y !== value) {
                        filterRect.y = value;
                        updateFilterRect(getPosition());
                    }
                }
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                rectX.value = 0.4 * profile.width;
                rectY.value = 0.4 * profile.height;
                filterRect.x = 0.4 * profile.width;
                filterRect.y = 0.4 * profile.height;
                updateFilterRect(getPosition());
            }
        }

        Shotcut.KeyframesButton {
            id: positionKeyframesButton

            Layout.rowSpan: 2
            onToggled: {
                if (checked) {
                    filter.blockSignals = true;
                    filter.clearSimpleAnimation(rectProperty);
                    filter.blockSignals = false;
                    filter.set(rectProperty, filterRect, getPosition());
                } else {
                    filter.blockSignals = true;
                    filter.resetProperty(rectProperty);
                    filter.blockSignals = false;
                    filter.set(rectProperty, filterRect);
                }
                checked = filter.keyframeCount(rectProperty) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
            }
        }

        Label {
            text: qsTr('Size')
            Layout.alignment: Qt.AlignRight
        }

        RowLayout {
            Shotcut.DoubleSpinBox {
                id: rectW

                Layout.minimumWidth: 100
                horizontalAlignment: Qt.AlignRight
                decimals: 0
                stepSize: 1
                from: -1e+09
                to: 1e+09
                onValueModified: {
                    if (filterRect.width !== value) {
                        filterRect.width = value;
                        updateFilterRect(getPosition());
                    }
                }
            }

            Label {
                text: 'x'
                Layout.minimumWidth: 20
                horizontalAlignment: Qt.AlignHCenter
            }

            Shotcut.DoubleSpinBox {
                id: rectH

                Layout.minimumWidth: 100
                horizontalAlignment: Qt.AlignRight
                decimals: 0
                stepSize: 1
                from: -1e+09
                to: 1e+09
                onValueModified: {
                    if (filterRect.height !== value) {
                        filterRect.height = value;
                        updateFilterRect(getPosition());
                    }
                }
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                rectW.value = 0.2 * profile.width;
                rectH.value = 0.2 * profile.height;
                filterRect.width = 0.2 * profile.width;
                filterRect.height = 0.2 * profile.height;
                updateFilterRect(getPosition());
            }
        }

        Label {
            text: qsTr('Corner radius')
            Layout.alignment: Qt.AlignRight
            visible: shapeCombo.currentIndex === 0
        }

        Shotcut.SliderSpinner {
            id: radiusSlider

            visible: shapeCombo.currentIndex === 0
            minimumValue: 0
            maximumValue: 100
            decimals: 1
            suffix: ' %'
            onValueChanged: updateFilter(paramRadius, value / 100, radiusKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            visible: shapeCombo.currentIndex === 0
            onClicked: radiusSlider.value = 0
        }

        Shotcut.KeyframesButton {
            id: radiusKeyframesButton

            visible: shapeCombo.currentIndex === 0
            onToggled: {
                toggleKeyframes(checked, paramRadius, radiusSlider.value / 100);
                setControls();
            }
        }

        Label {
            text: qsTr('Rotation')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.SliderSpinner {
            id: rotationSlider

            minimumValue: -180
            maximumValue: 180
            decimals: 1
            spinnerWidth: 110
            suffix: qsTr(' deg', 'degrees')
            onValueChanged: updateFilter(paramRotation, value, rotationKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: rotationSlider.value = 0
        }

        Shotcut.KeyframesButton {
            id: rotationKeyframesButton

            onToggled: {
                toggleKeyframes(checked, paramRotation, rotationSlider.value);
                setControls();
            }
        }

        Label {
            text: qsTr('Softness')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.SliderSpinner {
            id: softnessSlider

            minimumValue: 0
            maximumValue: 100
            decimals: 2
            suffix: ' %'
            onValueChanged: updateFilter(paramSoftness, value / 100, softnessKeyframesButton, getPosition())
        }

        Shotcut.UndoButton {
            onClicked: softnessSlider.value = 20
        }

        Shotcut.KeyframesButton {
            id: softnessKeyframesButton

            onToggled: {
                toggleKeyframes(checked, paramSoftness, softnessSlider.value / 100);
                setControls();
            }
        }

        Item {
            width: 1
        }

        RowLayout {
            Layout.columnSpan: 3

            CheckBox {
                id: invertCheckBox

                text: qsTr('Invert')
                onClicked: filter.set(paramInvert, checked ? 1 : 0)
            }

            Shotcut.UndoButton {
                onClicked: {
                    invertCheckBox.checked = false;
                    filter.set(paramInvert, 0);
                }
            }
        }

        Item {
            width: 1
        }

        Shotcut.Button {
            Layout.columnSpan: parent.columns - 1
            text: motionTrackerDialog.title
            onClicked: motionTrackerDialog.show()
        }

        Shotcut.TipBox {
            Layout.columnSpan: parent.columns
            Layout.fillWidth: true
            Layout.margins: 10
            text: qsTr('Tip: Mask other video filters by adding filters after this one followed by <b>Mask: Apply</b>')
        }

        Label {
            Layout.fillHeight: true
        }
    }

    Shotcut.MotionTrackerDialog {
        id: motionTrackerDialog
        onAccepted: (motionTrackerRow, operation, startFrame) => applyTracking(motionTrackerRow, operation, startFrame)
        onReset: if (filter.keyframeCount(rectProperty) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0) {
            filter.startUndoParameterCommand(title);
            motionTrackerModel.undo(filter, rectProperty);
            filterRect = filter.getRect(rectProperty, getPosition());
            rectX.value = filterRect.x;
            rectY.value = filterRect.y;
            rectW.value = filterRect.width;
            rectH.value = filterRect.height;
            updateFilterRect(getPosition());
            filter.endUndoCommand();
        }
    }

    Connections {
        function onChanged() {
            setRectControls();
            setControls();
        }

        function onInChanged() {
            updateParameters();
        }

        function onOutChanged() {
            updateParameters();
        }

        function onAnimateInChanged() {
            updateParameters();
        }

        function onAnimateOutChanged() {
            updateParameters();
        }

        function onPropertyChanged(name) {
            setRectControls();
            setControls();
        }

        target: filter
    }

    Connections {
        function onPositionChanged() {
            setControls();
            setRectControls();
        }

        target: producer
    }
}
