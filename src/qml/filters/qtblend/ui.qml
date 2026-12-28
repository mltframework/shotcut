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
    id: root

    property var presetParameters: ['rect', 'rotation', 'rotate_anchor', 'background_color', 'shutter_angle', 'samples', 'shotcut:rectPixels']
    property rect filterRect: Qt.rect(0, 0, profile.width, profile.height)
    property bool changeGuard: false

    keyframableParameters: ['rotation', 'background_color', 'shutter_angle']
    startValues: [0, Qt.color('#00000000'), 0]
    middleValues: [0, Qt.color('#00000000'), 0]
    endValues: [0, Qt.color('#00000000'), 0]

    width: 360
    height: gridLayout.implicitHeight + 16

    function fitAspectRatio(rect) {
        return Shotcut.RectGeometry.fitAspectRatio(rect, producer.displayAspectRatio, profile.sar);
    }

    function defaultRect() {
        var r = fitAspectRatio(Qt.rect(0, 0, profile.width, profile.height));
        return Qt.rect(Math.round(r.x), Math.round(r.y), r.width, r.height);
    }

    function defaultAnchor() {
        return Qt.rect(0.5, 0.5, 0, 0);
    }

    function readAnchor(position) {
        var raw = filter.get('rotate_anchor');
        if (raw === undefined || raw === null || String(raw) === '')
            return defaultAnchor();
        var r = filter.getRect('rotate_anchor', position);
        return Qt.rect(isNaN(r.x) ? 0.5 : r.x, isNaN(r.y) ? 0.5 : r.y, 0, 0);
    }

    function readBackgroundColor(position) {
        var raw = filter.get('background_color');
        if (raw === undefined || raw === null || String(raw) === '')
            return Qt.color('#00000000');
        return filter.getColor('background_color', position);
    }

    function isAdvancedKeyframed(name) {
        return filter.animateIn <= 0 && filter.animateOut <= 0 && filter.keyframeCount(name) > 0;
    }

    function writeRect(rect, position) {
        var raw = filter.get('rect');
        var text = (raw === undefined || raw === null) ? '' : String(raw);
        if (filter.get('shotcut:rectPixels') != 1) {
            filter.blockSignals = true;
            if (position !== null && text.indexOf('%') >= 0)
                filter.removeRectPercents('rect');
            filter.set('shotcut:rectPixels', 1);
            filter.blockSignals = false;
        }
        if (position === null)
            filter.set('rect', rect);
        else
            filter.set('rect', rect, position);
    }

    function applySimpleKeyframedRect(property, startSlot, middleSlot, endSlot, rect, position, writer) {
        if (position !== null) {
            filter.blockSignals = true;
            if (position <= 0 && filter.animateIn > 0)
                filter.set(startSlot, rect);
            else if (position >= filter.duration - 1 && filter.animateOut > 0)
                filter.set(endSlot, rect);
            else
                filter.set(middleSlot, rect);
            filter.blockSignals = false;
        }
        if (filter.animateIn > 0 || filter.animateOut > 0) {
            filter.resetProperty(property);
            if (filter.animateIn > 0) {
                writer(filter.getRect(startSlot), 0);
                writer(filter.getRect(middleSlot), filter.animateIn - 1);
            }
            if (filter.animateOut > 0) {
                writer(filter.getRect(middleSlot), filter.duration - filter.animateOut);
                writer(filter.getRect(endSlot), filter.duration - 1);
            }
        } else if (filter.keyframeCount(property) <= 0) {
            filter.resetProperty(property);
            writer(filter.getRect(middleSlot), null);
        } else if (position !== null) {
            writer(rect, position);
        }
    }

    function writeAnchor(value, pos) {
        if (pos === null)
            filter.set('rotate_anchor', value);
        else
            filter.set('rotate_anchor', value, pos);
    }

    function toggleRectKeyframes(property, checked, rect, writer) {
        if (checked) {
            blockUpdate = true;
            filter.blockSignals = true;
            filter.clearSimpleAnimation(property);
            filter.blockSignals = false;
            blockUpdate = false;
            writer(rect, getPosition());
        } else {
            filter.blockSignals = true;
            filter.resetProperty(property);
            filter.blockSignals = false;
            writer(rect, null);
        }
        return isAdvancedKeyframed(property);
    }

    function setRectFilter(position) {
        applySimpleKeyframedRect('rect', '_shotcut:startValue', '_shotcut:middleValue', '_shotcut:endValue', filterRect, position, writeRect);
    }

    function resizeRect(width, height) {
        var centerX = filterRect.x + filterRect.width / 2;
        var middleY = filterRect.y + filterRect.height / 2;
        filterRect = Qt.rect(centerX - width / 2, middleY - height / 2, width, height);
        blockUpdate = true;
        rectangleX.value = filterRect.x;
        rectangleY.value = filterRect.y;
        rectangleW.value = filterRect.width;
        rectangleH.value = filterRect.height;
        blockUpdate = false;
        setRectFilter(getPosition());
    }

    function setAnchorFilter(x, y, position) {
        applySimpleKeyframedRect('rotate_anchor', '_shotcut:pointStart:rotate_anchor', '_shotcut:pointMiddle:rotate_anchor', '_shotcut:pointEnd:rotate_anchor', Qt.rect(x, y, 0, 0), position, writeAnchor);
    }

    function seedSimpleRectAndAnchor() {
        var end = Math.max(filter.duration - 1, 0);
        var middle = Math.min(filter.animateIn, end);
        var wasBlocked = filter.blockSignals;
        filter.blockSignals = true;
        filter.set('_shotcut:startValue', fitAspectRatio(filter.getRect('rect', 0)));
        filter.set('_shotcut:middleValue', fitAspectRatio(filter.getRect('rect', middle)));
        filter.set('_shotcut:endValue', fitAspectRatio(filter.getRect('rect', end)));
        filter.set('_shotcut:pointStart:rotate_anchor', readAnchor(0));
        filter.set('_shotcut:pointMiddle:rotate_anchor', readAnchor(middle));
        filter.set('_shotcut:pointEnd:rotate_anchor', readAnchor(end));
        filter.blockSignals = wasBlocked;
    }

    function consumeVuiRotation() {
        var raw = filter.get('_shotcut:vuiRotation');
        if (raw === undefined || raw === null || raw === '')
            return;
        var value = Number(raw);
        var pos = Number(filter.get('_shotcut:vuiRotationPos'));
        filter.blockSignals = true;
        filter.set('_shotcut:vuiRotation', '');
        filter.set('_shotcut:vuiRotationPos', '');
        filter.blockSignals = false;
        if (isNaN(value))
            return;
        var position = (isNaN(pos) || pos < 0) ? null : pos;
        blockUpdate = true;
        rotationSlider.value = value;
        blockUpdate = false;
        updateFilter('rotation', value, rotationKeyframes, position);
    }

    function rewriteSimpleKeyframes() {
        setRectFilter(null);
        setAnchorFilter(anchorPoint.valueX, anchorPoint.valueY, null);
        updateFilter('rotation', filter.getDouble('rotation', getPosition()), rotationKeyframes, null);
        updateFilter('background_color', readBackgroundColor(getPosition()), backgroundColorKeyframes, null);
        updateFilter('shutter_angle', filter.getDouble('shutter_angle', getPosition()), shutterAngleKeyframes, null);
    }

    function setControls() {
        var position = getPosition();
        var enabled = isSimpleKeyframesActive();
        blockUpdate = true;
        var rect = fitAspectRatio(filter.getRect('rect', position));
        filterRect = rect;
        rectangleX.value = rect.x;
        rectangleY.value = rect.y;
        rectangleW.value = rect.width;
        rectangleH.value = rect.height;
        rectangleX.enabled = enabled;
        rectangleY.enabled = enabled;
        rectangleW.enabled = enabled;
        rectangleH.enabled = enabled;
        rectangleKeyframesButton.checked = isAdvancedKeyframed('rect');

        backgroundColor.value = readBackgroundColor(position);
        backgroundColor.enabled = enabled;
        backgroundColorKeyframes.checked = isAdvancedKeyframed('background_color');

        rotationSlider.value = filter.getDouble('rotation', position);
        rotationSlider.enabled = enabled;
        rotationKeyframes.checked = isAdvancedKeyframed('rotation');

        var anchor = readAnchor(position);
        anchorPoint.valueX = anchor.x;
        anchorPoint.valueY = anchor.y;
        anchorPoint.enabled = enabled;
        anchorKeyframes.checked = isAdvancedKeyframed('rotate_anchor');

        shutterAngleSlider.value = filter.getDouble('shutter_angle', position);
        shutterAngleSlider.enabled = enabled;
        shutterAngleKeyframes.checked = isAdvancedKeyframed('shutter_angle');

        samplesSlider.value = Math.round(filter.getDouble('samples'));
        blockUpdate = false;
    }

    function saveMotionPresets() {
        var params = presetParameters.filter(function (p) {
            return p !== 'shotcut:rectPixels';
        });
        var animInParams = params.concat('shotcut:animIn');
        var animOutParams = params.concat('shotcut:animOut');

        var slideIn = [
            [qsTr('Slide In From Left'), '0=-100%/0%:100%x100%; :1.0=0%/0%:100%x100%'],
            [qsTr('Slide In From Right'), '0=100%/0%:100%x100%; :1.0=0%/0%:100%x100%'],
            [qsTr('Slide In From Top'), '0=0%/-100%:100%x100%; :1.0=0%/0%:100%x100%'],
            [qsTr('Slide In From Bottom'), '0=0%/100%:100%x100%; :1.0=0%/0%:100%x100%']
        ];
        filter.animateIn = Math.round(profile.fps);
        for (var i = 0; i < slideIn.length; ++i) {
            filter.set('rect', slideIn[i][1]);
            filter.savePreset(animInParams, slideIn[i][0]);
        }

        var slideOut = [
            [qsTr('Slide Out Left'), ':-1.0=0%/0%:100%x100%; -1=-100%/0%:100%x100%'],
            [qsTr('Slide Out Right'), ':-1.0=0%/0%:100%x100%; -1=100%/0%:100%x100%'],
            [qsTr('Slide Out Top'), ':-1.0=0%/0%:100%x100%; -1=0%/-100%:100%x100%'],
            [qsTr('Slide Out Bottom'), ':-1.0=0%/0%:100%x100%; -1=0%/100%:100%x100%']
        ];
        filter.animateIn = 0;
        filter.animateOut = Math.round(profile.fps);
        for (var j = 0; j < slideOut.length; ++j) {
            filter.set('rect', slideOut[j][1]);
            filter.savePreset(animOutParams, slideOut[j][0]);
        }

        var slowMoves = [
            [qsTr('Slow Zoom In'), '0=0%/0%:100%x100%; -1=-5%/-5%:110%x110%'],
            [qsTr('Slow Zoom Out'), '0=-5%/-5%:110%x110%; -1=0%/0%:100%x100%'],
            [qsTr('Slow Move Left'), '0=-5%/-5%:110%x110%; -1=-10%/-5%:110%x110%'],
            [qsTr('Slow Move Right'), '0=-5%/-5%:110%x110%; -1=0%/-5%:110%x110%'],
            [qsTr('Slow Move Up'), '0=-5%/-5%:110%x110%; -1=-5%/-10%:110%x110%'],
            [qsTr('Slow Move Down'), '0=-5%/-5%:110%x110%; -1=-5%/0%:110%x110%'],
            [qsTr('Slow Zoom In, Move Up Left'), '0=0%/0%:100%x100%; -1=-10%/-10%:110%x110%'],
            [qsTr('Slow Zoom In, Move Down Right'), '0=0%/0%:100%x100%; -1=0%/0%:110%x110%'],
            [qsTr('Slow Zoom Out, Move Up Right'), '0=-10%/0%:110%x110%; -1=0%/0%:100%x100%'],
            [qsTr('Slow Zoom Out, Move Down Left'), '0=0%/-10%:110%x110%; -1=0%/0%:100%x100%'],
            [qsTr('Slow Zoom In, Hold Bottom'), '0=0%/0%:100%x100%; -1=-5%/-10%:110%x110%'],
            [qsTr('Slow Zoom In, Hold Top'), '0=0%/0%:100%x100%; -1=-5%/0%:110%x110%'],
            [qsTr('Slow Zoom In, Hold Left'), '0=0%/0%:100%x100%; -1=0%/-5%:110%x110%'],
            [qsTr('Slow Zoom In, Hold Right'), '0=0%/0%:100%x100%; -1=-10%/-5%:110%x110%'],
            [qsTr('Slow Zoom Out, Hold Bottom'), '0=-5%/-10%:110%x110%; -1=0%/0%:100%x100%'],
            [qsTr('Slow Zoom Out, Hold Top'), '0=-5%/0%:110%x110%; -1=0%/0%:100%x100%'],
            [qsTr('Slow Zoom Out, Hold Left'), '0=0%/-5%:110%x110%; -1=0%/0%:100%x100%'],
            [qsTr('Slow Zoom Out, Hold Right'), '0=-10%/-5%:110%x110%; -1=0%/0%:100%x100%']
        ];
        filter.animateOut = 0;
        filter.animateIn = filter.duration;
        for (var k = 0; k < slowMoves.length; ++k) {
            filter.set('rect', slowMoves[k][1]);
            filter.savePreset(animInParams, slowMoves[k][0]);
        }

        filter.animateIn = 0;
        filter.resetProperty('rect');
    }

    Component.onCompleted: {
        if (filter.isNew) {
            filter.blockSignals = true;
            filter.set('rotation', 0);
            filter.set('rotate_anchor', defaultAnchor());
            filter.set('background_color', '#00000000');
            filter.set('shutter_angle', 0);
            filter.set('samples', 10);
            saveMotionPresets();
            filter.set('rect', defaultRect());
            filter.get('rect');
            filter.set('shotcut:rectPixels', 1);
            filter.savePreset(presetParameters);
            filter.blockSignals = false;
        }
        setControls();
        seedSimpleRectAndAnchor();
        initializeSimpleKeyframes();
    }

    component ParamLabel: Label {
        property string tip: ''
        textFormat: Text.PlainText
        horizontalAlignment: Text.AlignRight
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
        elide: Text.ElideRight
        ToolTip.delay: 400
        ToolTip.visible: tip.length > 0 && hover.hovered
        ToolTip.text: tip

        HoverHandler {
            id: hover
        }
    }

    GridLayout {
        id: gridLayout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        columns: 4
        columnSpacing: 8
        rowSpacing: 6

        Label {
            text: qsTr('Preset')
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignRight
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
        }

        Shotcut.Preset {
            id: preset
            Layout.columnSpan: 3
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
            parameters: root.presetParameters
            onBeforePresetLoaded: {
                filter.resetProperty('shotcut:animIn');
                filter.resetProperty('shotcut:animOut');
                for (var i = 0; i < root.presetParameters.length; ++i)
                    filter.resetProperty(root.presetParameters[i]);
            }
            onPresetSelected: {
                filter.removeRectPercents('rect');
                filter.set('shotcut:rectPixels', 1);
                filter.animateIn = Math.round(filter.getDouble('shotcut:animIn'));
                filter.animateOut = Math.round(filter.getDouble('shotcut:animOut'));
                root.seedSimpleRectAndAnchor();
                root.setControls();
                initializeSimpleKeyframes();
            }
        }

        Label {
            text: qsTr('Position')
            textFormat: Text.PlainText
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
        }

        RowLayout {
            Layout.fillWidth: true

            Shotcut.DoubleSpinBox {
                id: rectangleX
                Layout.fillWidth: true
                Layout.minimumWidth: 80
                horizontalAlignment: Qt.AlignRight
                decimals: 0
                stepSize: 1
                from: -1e+09
                to: 1e+09
                onValueModified: {
                    root.filterRect.x = value;
                    root.setRectFilter(root.getPosition());
                }
            }

            Label {
                text: ','
                textFormat: Text.PlainText
            }

            Shotcut.DoubleSpinBox {
                id: rectangleY
                Layout.fillWidth: true
                Layout.minimumWidth: 80
                horizontalAlignment: Qt.AlignRight
                decimals: 0
                stepSize: 1
                from: -1e+09
                to: 1e+09
                onValueModified: {
                    root.filterRect.y = value;
                    root.setRectFilter(root.getPosition());
                }
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                var defaults = root.defaultRect();
                root.filterRect.x = rectangleX.value = defaults.x;
                root.filterRect.y = rectangleY.value = defaults.y;
                root.setRectFilter(root.getPosition());
            }
        }

        Shotcut.KeyframesButton {
            id: rectangleKeyframesButton
            Layout.rowSpan: 2
            Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
            onToggled: checked = root.toggleRectKeyframes('rect', checked, root.filterRect, root.writeRect)
        }

        Label {
            text: qsTr('Size')
            textFormat: Text.PlainText
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
        }

        RowLayout {
            Layout.fillWidth: true

            Shotcut.DoubleSpinBox {
                id: rectangleW
                Layout.fillWidth: true
                Layout.minimumWidth: 80
                horizontalAlignment: Qt.AlignRight
                decimals: 0
                stepSize: 1
                from: 0
                to: 1e+09
                onValueModified: {
                    var dar = producer.displayAspectRatio;
                    var h = (dar > 0 && profile.sar > 0) ? value * profile.sar / dar : root.filterRect.height;
                    root.resizeRect(value, h);
                }
            }

            Label {
                text: 'x'
                textFormat: Text.PlainText
            }

            Shotcut.DoubleSpinBox {
                id: rectangleH
                Layout.fillWidth: true
                Layout.minimumWidth: 80
                horizontalAlignment: Qt.AlignRight
                decimals: 0
                stepSize: 1
                from: 0
                to: 1e+09
                onValueModified: {
                    var dar = producer.displayAspectRatio;
                    var w = (dar > 0 && profile.sar > 0) ? value / profile.sar * dar : root.filterRect.width;
                    root.resizeRect(w, value);
                }
            }
        }

        Shotcut.UndoButton {
            onClicked: {
                var defaults = root.defaultRect();
                root.filterRect.width = rectangleW.value = defaults.width;
                root.filterRect.height = rectangleH.value = defaults.height;
                root.setRectFilter(root.getPosition());
            }
        }

        ParamLabel {
            text: qsTr('Background color')
            tip: qsTr('Background color for the transform output. Defaults to fully transparent.')
        }

        Shotcut.ColorPicker {
            id: backgroundColor
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
            alpha: true
            onValueChanged: root.updateFilter('background_color', Qt.color(value), backgroundColorKeyframes, root.getPosition())
        }

        Shotcut.UndoButton {
            onClicked: {
                root.updateFilter('background_color', Qt.color('#00000000'), backgroundColorKeyframes, root.getPosition());
                root.setControls();
            }
        }

        Shotcut.KeyframesButton {
            id: backgroundColorKeyframes
            onToggled: root.toggleKeyframes(checked, 'background_color', Qt.color(backgroundColor.value))
        }

        Label {
            text: qsTr('Rotation')
            textFormat: Text.PlainText
            font.bold: true
            Layout.columnSpan: 4
            Layout.topMargin: 6
        }

        ParamLabel {
            text: qsTr('Angle')
            tip: qsTr('Angle for rotation.')
        }

        Shotcut.SliderSpinner {
            id: rotationSlider
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
            Layout.minimumWidth: 180
            minimumValue: 0
            maximumValue: 360
            decimals: 3
            suffix: qsTr(' °', 'degrees')
            onValueChanged: root.updateFilter('rotation', value, rotationKeyframes, root.getPosition())
        }

        Shotcut.UndoButton {
            onClicked: {
                root.updateFilter('rotation', 0, rotationKeyframes, root.getPosition());
                root.setControls();
            }
        }

        Shotcut.KeyframesButton {
            id: rotationKeyframes
            onToggled: root.toggleKeyframes(checked, 'rotation', rotationSlider.value)
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            spacing: 4

            ParamLabel {
                text: qsTr('Anchor point')
                tip: qsTr('Keyframable anchor point for rotation. X and Y coordinates define the rotation center. Values are normalized (0-1 for inside rectangle, negative or >1 for outside). Default is center (0.5, 0.5).')
            }

            Rectangle {
                width: 18
                height: 18
                radius: 9
                color: 'white'
                border.color: 'black'
                border.width: 1

                Label {
                    anchors.centerIn: parent
                    text: '1'
                    color: 'black'
                    font.pixelSize: 11
                    textFormat: Text.PlainText
                }
            }
        }

        Shotcut.Number2D {
            id: anchorPoint
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
            decimals: 3
            stepSize: 0.01
            from: -99999
            to: 99999
            labelFirst: qsTr('X')
            labelSecond: qsTr('Y')
            onValuesModified: root.setAnchorFilter(valueX, valueY, root.getPosition())
        }

        Shotcut.UndoButton {
            onClicked: {
                var pt = root.defaultAnchor();
                root.setAnchorFilter(pt.x, pt.y, root.getPosition());
                root.setControls();
            }
        }

        Shotcut.KeyframesButton {
            id: anchorKeyframes
            onToggled: checked = root.toggleRectKeyframes('rotate_anchor', checked, Qt.rect(anchorPoint.valueX, anchorPoint.valueY, 0, 0), root.writeAnchor)
        }

        Label {
            text: qsTr('Motion blur')
            textFormat: Text.PlainText
            font.bold: true
            Layout.columnSpan: 4
            Layout.topMargin: 6
        }

        ParamLabel {
            text: qsTr('Shutter angle')
            tip: qsTr('Simulated camera shutter angle in degrees, adding motion blur along the frame-to-frame change of Position, Size, and Rotation. 360 blurs across the complete measured motion, 180 is the conventional film and video default. 0, the default, disables motion blur. Requires Samples greater than 1.')
        }

        Shotcut.SliderSpinner {
            id: shutterAngleSlider
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
            Layout.minimumWidth: 180
            minimumValue: 0
            maximumValue: 360
            decimals: 3
            suffix: qsTr(' °', 'degrees')
            onValueChanged: root.updateFilter('shutter_angle', value, shutterAngleKeyframes, root.getPosition())
        }

        Shotcut.UndoButton {
            onClicked: {
                root.updateFilter('shutter_angle', 0, shutterAngleKeyframes, root.getPosition());
                root.setControls();
            }
        }

        Shotcut.KeyframesButton {
            id: shutterAngleKeyframes
            onToggled: root.toggleKeyframes(checked, 'shutter_angle', shutterAngleSlider.value)
        }

        ParamLabel {
            text: qsTr('Samples')
            tip: qsTr('Number of time-interpolated samples accumulated to build the motion blur. Higher values are smoother but proportionally slower to render; lower values may show visible steps in the blur. 0 or 1 disables motion blur, as does a Shutter angle of 0.')
        }

        Shotcut.SliderSpinner {
            id: samplesSlider
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
            Layout.minimumWidth: 180
            minimumValue: 0
            maximumValue: 64
            decimals: 0
            onValueChanged: {
                if (!root.blockUpdate)
                    filter.set('samples', Math.round(value));
            }
        }

        Shotcut.UndoButton {
            Layout.columnSpan: 2
            onClicked: {
                filter.set('samples', 10);
                root.setControls();
            }
        }
    }

    Connections {
        target: filter

        function onChanged() {
            if (root.changeGuard)
                return;
            root.changeGuard = true;
            root.consumeVuiRotation();
            root.setControls();
            root.changeGuard = false;
        }

        function onAnimateInChanged() {
            root.rewriteSimpleKeyframes();
            root.setControls();
        }

        function onAnimateOutChanged() {
            root.rewriteSimpleKeyframes();
            root.setControls();
        }
    }

    Connections {
        target: producer

        function onPositionChanged() {
            root.setControls();
        }
    }
}
