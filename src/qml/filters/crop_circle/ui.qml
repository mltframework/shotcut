/*
 * Copyright (c) 2020-2026 Meltytech, LLC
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
    property string startValueRect: '_shotcut:startValue'
    property string middleValueRect: '_shotcut:middleValue'
    property string endValueRect: '_shotcut:endValue'
    property string rectProperty: 'rect'
    property rect filterRect
    property bool rectTimeEnabled: true
    property int radiusKeyframeWrites: 0

    function isGpu() {
        return filter.get('mlt_service') === 'placebo.matte';
    }

    function insideProperty() {
        return isGpu() ? 'invert' : 'inside';
    }

    function supportsInside() {
        return isGpu() || filter.isAtLeastVersion(4);
    }

    function isEllipse() {
        if (isGpu())
            return filter.get('shape') === 'ellipse';
        return filter.getDouble('radius') < 0;
    }

    function setControls() {
        var position = getPosition();
        blockUpdate = true;
        // resetProperty() emits changed while radius is missing. Do not pull that 0 into the slider.
        if (filter.get('radius') !== '') {
            var radius = filter.getDouble('radius', position);
            if (radius >= 0)
                slider.value = radius * slider.maximumValue;
        }
        colorSwatch.value = filter.getColor('color', position);
        insideCheckbox.checked = filter.get(insideProperty()) === '1';
        ellipseCheckbox.checked = isEllipse();
        radiusKeyframesButton.checked = filter.animateIn <= 0 && filter.animateOut <= 0 && filter.keyframeCount('radius') > 0;
        colorKeyframesButton.checked = filter.keyframeCount('color') > 0 && filter.animateIn <= 0 && filter.animateOut <= 0;
        blockUpdate = false;
        var timeEnabled = position <= 0 || (position >= (filter.animateIn - 1) && position <= (filter.duration - filter.animateOut)) || position >= (filter.duration - 1);
        slider.enabled = timeEnabled && !ellipseCheckbox.checked;
        radiusKeyframesButton.enabled = !ellipseCheckbox.checked;
        radiusUndo.enabled = !ellipseCheckbox.checked;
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
        rectTimeEnabled = position <= 0 || (position >= (filter.animateIn - 1) && position <= (filter.duration - filter.animateOut)) || position >= (filter.duration - 1);
        rectX.enabled = rectTimeEnabled;
        rectY.enabled = rectTimeEnabled;
        rectW.enabled = rectTimeEnabled && ellipseCheckbox.checked;
        rectH.enabled = rectTimeEnabled && ellipseCheckbox.checked;
        sizeUndo.enabled = ellipseCheckbox.checked;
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

    function refreshRectCaches() {
        // Sample with a position. getRect() without one parses an animation string as a single rect.
        var wasBlocked = filter.blockSignals;
        filter.blockSignals = true;
        var middle = filter.getRect(rectProperty, filter.animateIn > 0 ? filter.animateIn + 1 : 0);
        filter.set(middleValueRect, middle);
        if (filter.animateIn > 0)
            filter.set(startValueRect, filter.getRect(rectProperty, 0));
        else
            filter.set(startValueRect, middle);
        if (filter.animateOut > 0)
            filter.set(endValueRect, filter.getRect(rectProperty, filter.duration - 1));
        else
            filter.set(endValueRect, middle);
        filter.blockSignals = wasBlocked;
    }

    function reloadRadiusSamples() {
        // updateFilter() emits changed after the first radius keyframe. Reading
        // here would copy that one value over the middle and end samples.
        if (radiusKeyframeWrites > 0)
            return;
        var index = keyframableParameters.indexOf('radius');
        if (index < 0 || filter.get('radius') === '')
            return;
        var radius = filter.getDouble('radius', filter.animateIn);
        if (radius >= 0)
            middleValues[index] = radius;
        if (filter.animateIn > 0) {
            radius = filter.getDouble('radius', 0);
            if (radius >= 0)
                startValues[index] = radius;
        }
        if (filter.animateOut > 0) {
            radius = filter.getDouble('radius', filter.duration - 1);
            if (radius >= 0)
                endValues[index] = radius;
        }
    }

    function updateRadiusKeyframes(value, button, position) {
        radiusKeyframeWrites += 1;
        updateFilter('radius', value, button, position);
        radiusKeyframeWrites -= 1;
        if (radiusKeyframeWrites === 0)
            reloadRadiusSamples();
    }

    function circleRadiusToRestore() {
        // A positive value is already a circle. Zero and negative are ellipse or empty.
        // An animation string parses as 0, so callers that still have keyframes must not use this.
        var current = filter.getDouble('radius');
        if (current > 0)
            return current;
        if (filter.get('_shotcut:circleRadius') !== '') {
            var saved = filter.getDouble('_shotcut:circleRadius');
            if (saved > 0)
                return saved;
        }
        return 0.5;
    }

    function useEllipse() {
        blockUpdate = true;
        var current = filter.getDouble('radius');
        if (!isGpu()) {
            if (current >= 0)
                filter.set('_shotcut:circleRadius', current);
            filter.resetProperty('radius');
            filter.set('radius', -1);
        } else {
            if (current > 0)
                filter.set('_shotcut:circleRadius', current);
            filter.set('shape', 'ellipse');
        }
        if (!(filterRect.width > 0) || !(filterRect.height > 0)) {
            var cx = filterRect.x + filterRect.width / 2;
            var cy = filterRect.y + filterRect.height / 2;
            var w = Math.round(profile.width / 2);
            var h = Math.round(profile.height / 2);
            filterRect = Qt.rect(cx - w / 2, cy - h / 2, w, h);
            updateFilterRect(getPosition());
        }
        blockUpdate = false;
        setControls();
        setRectControls();
    }

    function useCircle() {
        blockUpdate = true;
        var cx = filterRect.x + filterRect.width / 2;
        var cy = filterRect.y + filterRect.height / 2;
        filterRect = Qt.rect(cx, cy, 0, 0);
        updateFilterRect(getPosition());
        if (isGpu())
            filter.set('shape', 'circle');
        // Vulkan keeps a keyframed or already-positive radius. Radius 0 is the invisible ellipse case.
        var keepGpuRadius = isGpu() && (filter.keyframeCount('radius') > 0 || filter.getDouble('radius') > 0);
        if (!keepGpuRadius) {
            var saved = circleRadiusToRestore();
            filter.resetProperty('radius');
            filter.set('radius', saved);
        }
        blockUpdate = false;
        setControls();
        setRectControls();
    }

    function collapseCircleRect() {
        if (isEllipse() || filter.keyframeCount(rectProperty) > 0)
            return;
        var rect = filter.getRect(rectProperty);
        if (rect.width === 0 && rect.height === 0)
            return;
        filter.setRectNoUndo(rectProperty, Qt.rect(rect.x + rect.width / 2, rect.y + rect.height / 2, 0, 0));
        refreshRectCaches();
    }

    function updateParameters() {
        updateFilterRect(null);
        if (!isEllipse() || isGpu())
            updateRadiusKeyframes(slider.value / slider.maximumValue, radiusKeyframesButton, null);
        updateFilter('color', colorSwatch.value, colorKeyframesButton, null);
    }

    keyframableParameters: ['radius', 'color']
    startValues: [0.5, Qt.rgba(0, 0, 0, 1)]
    middleValues: [0.5, Qt.rgba(0, 0, 0, 1)]
    endValues: [0.5, Qt.rgba(0, 0, 0, 1)]
    function circleDrawRadius() {
        // Stored radius is a fraction of half the frame diagonal. This makes the
        // diameter 50% of the frame width, the width of a 25%/25%:50%x50% box.
        var hypot = Math.sqrt(profile.width * profile.width + profile.height * profile.height);
        if (!(hypot > 0))
            return 0.35;
        return Math.min(1, 0.5 * profile.width / hypot);
    }

    width: 400
    height: 270
    Component.onCompleted: {
        if (!isGpu())
            filter.set('circle', 1);
        filter.blockSignals = true;
        filter.set(startValueRect, Qt.rect(profile.width / 2, profile.height / 2, 0, 0));
        filter.set(middleValueRect, Qt.rect(profile.width / 2, profile.height / 2, 0, 0));
        filter.set(endValueRect, Qt.rect(profile.width / 2, profile.height / 2, 0, 0));
        if (filter.isNew) {
            if (isGpu()) {
                filter.set('shape', 'circle');
                filter.set('operation', 'fill');
            }
            filter.set('rect', '50%/50%:0%x0%');
            filter.set('color', Qt.rgba(0, 0, 0, 1));
            filter.set('radius', 0.5);
            if (supportsInside())
                filter.set(insideProperty(), 0);
            filter.savePreset(preset.parameters);
            // Older qtcrop has no inside property, so a white draw preset would paint outside the circle.
            if (supportsInside()) {
                filter.set('color', Qt.rgba(1, 1, 1, 1));
                filter.set('radius', circleDrawRadius());
                filter.set(insideProperty(), 1);
                filter.savePreset(preset.parameters, qsTr('Draw Circle'));
                filter.set('color', Qt.rgba(0, 0, 0, 1));
                filter.set('radius', 0.5);
                filter.set(insideProperty(), 0);
            }
            filter.set('rect', filter.getRect('rect'));
        } else {
            filter.set(middleValueRect, filter.getRect(rectProperty, filter.animateIn + 1));
            if (filter.animateIn > 0)
                filter.set(startValueRect, filter.getRect(rectProperty, 0));
            if (filter.animateOut > 0)
                filter.set(endValueRect, filter.getRect(rectProperty, filter.duration - 1));
            collapseCircleRect();
        }
        filter.blockSignals = false;
        setControls();
        setRectControls();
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

            parameters: {
                var names = ['rect', 'radius', 'color'];
                if (isGpu()) {
                    names.push('invert');
                    names.push('shape');
                } else if (filter.isAtLeastVersion(4)) {
                    names.push('inside');
                }
                return names;
            }
            Layout.columnSpan: 3
            onBeforePresetLoaded: resetSimpleKeyframes()
            onPresetSelected: {
                setControls();
                setRectControls();
                initializeSimpleKeyframes();
                collapseCircleRect();
                refreshRectCaches();
                setRectControls();
            }
        }

        Item {
            width: 1
        }

        CheckBox {
            id: ellipseCheckbox

            Layout.columnSpan: 3
            text: qsTr('Ellipse')
            onCheckedChanged: {
                if (blockUpdate)
                    return;
                if (checked)
                    useEllipse();
                else
                    useCircle();
            }

            Shotcut.HoverTip {
                text: qsTr('Draw an ellipse inside the rectangle')
            }
        }

        Label {
            text: qsTr('Radius')
            Layout.alignment: Qt.AlignRight
        }

        Shotcut.SliderSpinner {
            id: slider

            minimumValue: 0
            maximumValue: 100
            decimals: 1
            suffix: ' %'
            onValueChanged: {
                if (!blockUpdate)
                    updateRadiusKeyframes(value / maximumValue, radiusKeyframesButton, getPosition());
            }
        }

        Shotcut.UndoButton {
            id: radiusUndo

            onClicked: slider.value = 50
        }

        Shotcut.KeyframesButton {
            id: radiusKeyframesButton

            onToggled: {
                toggleKeyframes(checked, 'radius', slider.value / slider.maximumValue);
                setControls();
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
                if (ellipseCheckbox.checked) {
                    rectX.value = rectY.value = 0;
                    filterRect.x = filterRect.y = 0;
                } else {
                    rectX.value = profile.width / 2;
                    rectY.value = profile.height / 2;
                    filterRect.x = profile.width / 2;
                    filterRect.y = profile.height / 2;
                    filterRect.width = 0;
                    filterRect.height = 0;
                }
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
            id: sizeUndo

            onClicked: {
                rectW.value = profile.width;
                rectH.value = profile.height;
                filterRect.width = profile.width;
                filterRect.height = profile.height;
                updateFilterRect(getPosition());
            }
        }

        Label {
            text: qsTr('Color')
            Layout.alignment: Qt.AlignRight
        }

        RowLayout {
            Shotcut.ColorPicker {
                id: colorSwatch

                property bool isReady: false

                alpha: true
                Component.onCompleted: isReady = true
                onValueChanged: {
                    if (isReady) {
                        updateFilter('color', Qt.color(value), colorKeyframesButton, getPosition());
                    }
                }
                onPickStarted: filter.set('disable', 1)
                onPickCancelled: filter.set('disable', 0)
            }

            Shotcut.Button {
                text: qsTr('Transparent')
                onClicked: colorSwatch.value = Qt.rgba(0, 0, 0, 0)
            }

            CheckBox {
                id: insideCheckbox

                text: qsTr('Inside')
                visible: supportsInside()
                onCheckedChanged: {
                    if (!blockUpdate)
                        filter.set(insideProperty(), checked);
                }

                Shotcut.HoverTip {
                    text: qsTr('Put the color inside the shape and keep the image outside it')
                }
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                colorSwatch.value = Qt.rgba(0, 0, 0, 1);
                insideCheckbox.checked = false;
            }
        }

        Shotcut.KeyframesButton {
            id: colorKeyframesButton
            onToggled: toggleKeyframes(checked, 'color', Qt.color(colorSwatch.value))
        }

        Item {
            Layout.fillHeight: true
        }
    }

    Connections {
        function onChanged() {
            reloadRadiusSamples();
            setControls();
            setRectControls();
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
            setControls();
            setRectControls();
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
