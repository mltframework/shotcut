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
        for (var j = 0; j < typeModel.count; ++j) {
            if (typeModel.get(j).value === currentShape) {
                typeCombo.currentIndex = j;
                break;
            }
        }
        rotationSlider.value = filter.getDouble(paramRotation, position);
        rotationKeyframesButton.checked = filter.keyframeCount(paramRotation) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
        softnessSlider.value = filter.getDouble(paramSoftness, position) * 100;
        softnessKeyframesButton.checked = filter.keyframeCount(paramSoftness) > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
        invertCheckBox.checked = filter.getDouble(paramInvert) === 1;
        blockUpdate = false;
        rotationSlider.enabled = softnessSlider.enabled = isSimpleKeyframesActive();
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
    }

    keyframableParameters: [paramRotation, paramSoftness]
    startValues: [0, 1.0]
    middleValues: [0, 1.0]
    endValues: [0, 1.0]
    width: 350
    height: 310
    Component.onCompleted: {
        filter.blockSignals = true;
        let defaultRect = Qt.rect(0, 0, profile.width, profile.height);
        filter.set(startValueRect, defaultRect);
        filter.set(middleValueRect, defaultRect);
        filter.set(endValueRect, defaultRect);
        if (filter.isNew) {
            filter.set('filter', 'placebo.matte');
            filter.set(paramOperation, 'overwrite');
            filter.set(paramShape, 'linear_gradient');
            filter.set(rectProperty, '0%/0%:100%x100%');
            filter.set(paramRotation, 0);
            filter.set(paramSoftness, 1.0);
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
            parameters: [paramOperation, paramShape, rectProperty, paramRotation, paramSoftness, paramInvert]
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
            text: qsTr('Type')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.ComboBox {
            id: typeCombo

            implicitWidth: 180
            textRole: 'text'
            onActivated: filter.set(paramShape, typeModel.get(currentIndex).value)

            model: ListModel {
                id: typeModel

                ListElement {
                    text: qsTr('Linear')
                    value: 'linear_gradient'
                }

                ListElement {
                    text: qsTr('Radial')
                    value: 'radial_gradient'
                }
            }
        }

        Shotcut.UndoButton {
            Layout.columnSpan: 2
            onClicked: {
                filter.set(paramShape, 'linear_gradient');
                typeCombo.currentIndex = 0;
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
                rectX.value = 0;
                rectY.value = 0;
                filterRect.x = 0;
                filterRect.y = 0;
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
                rectW.value = profile.width;
                rectH.value = profile.height;
                filterRect.width = profile.width;
                filterRect.height = profile.height;
                updateFilterRect(getPosition());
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
            onClicked: softnessSlider.value = 100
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
