/*
 * Copyright (c) 2016-2026 Meltytech, LLC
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
import QtQuick.Dialogs
import Shotcut.Controls as Shotcut
import org.shotcut.qml

Rectangle {
    id: clipRoot

    property string clipName: ''
    property string clipResource: ''
    property string mltService: ''
    property int inPoint: 0
    property int outPoint: 0
    property int clipDuration: outPoint - inPoint + 1
    property bool isBlank: false
    property bool isAudio: producer.isAudio
    property bool isAdjustment: producer.isAdjustment
    property int animateIn: 0
    property int animateOut: 0
    property int animateInType: KeyframesModel.LinearInterpolation
    property int animateOutType: KeyframesModel.LinearInterpolation
    property int trackIndex: 0
    property int index: 0
    property int originalTrackIndex: trackIndex
    property int originalClipIndex: index
    property int originalX: x
    property bool selected: false
    property string hash: ''
    property double speed: 1
    property bool inThumbnailVisible: true
    property bool outThumbnailVisible: true
    property int defaultCursorShape: Qt.ArrowCursor
    readonly property bool hasAudio: parseInt(producer.audioIndex) > -1 || producer.audioIndex === 'all'

    signal trimmingIn(var clip, real delta, var mouse)
    signal trimmedIn(var clip)
    signal trimmingOut(var clip, real delta, var mouse)
    signal trimmedOut(var clip)
    signal rightClicked
    signal animateInRightClicked
    signal animateOutRightClicked

    function getColor() {
        return isAudio ? 'darkseagreen' : isAdjustment ? root.adjustmentClipColor : root.shotcutBlue;
    }

    function generateWaveform() {
        // This is needed to make the model have the correct count.
        // Model as a property expression is not working in all cases.
        waveformRepeater.model = Math.ceil(waveform.innerWidth / waveform.maxWidth);
        for (let i = 0; i < waveformRepeater.count; i++) {
            var item = waveformRepeater.itemAt(i);
            if (item.producer !== producer)
                item.producer = producer;
            item.update();
        }
    }

    function imagePath(time) {
        return 'image://thumbnail/' + hash + '/' + mltService + '/' + clipResource + '#' + time;
    }

    width: clipDuration * timeScale
    border.color: selected ? application.playheadColor : 'black'
    border.width: 1
    clip: true
    opacity: isBlank ? 0.5 : 1
    states: [
        State {
            name: 'normal'
            when: !clipRoot.selected

            PropertyChanges {
                target: clipRoot
                z: 0
            }
        },
        State {
            name: 'selectedBlank'
            when: clipRoot.selected && clipRoot.isBlank

            PropertyChanges {
                target: gradientStop2
                color: Qt.lighter(selectedTrackColor)
            }

            PropertyChanges {
                target: gradientStop
                color: Qt.darker(selectedTrackColor)
            }
        },
        State {
            name: 'selected'
            when: clipRoot.selected

            PropertyChanges {
                target: clipRoot
                z: 1
            }

            PropertyChanges {
                target: gradientStop
                color: Qt.darker(getColor())
            }
        }
    ]

    Image {
        id: outThumbnail

        visible: !isAdjustment && settings.timelineShowThumbnails && outThumbnailVisible && metadata !== null && parent.height > 20 && x > inThumbnail.width
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: parent.border.width
        anchors.rightMargin: parent.border.width + 1
        anchors.bottom: parent.bottom
        anchors.bottomMargin: parent.height / 2
        width: height * 16 / 9
        fillMode: Image.PreserveAspectFit
        source: visible ? imagePath(outPoint) : ''
    }

    Image {
        id: inThumbnail

        visible: !isAdjustment && settings.timelineShowThumbnails && inThumbnailVisible && metadata !== null && parent.height > 20
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.topMargin: parent.border.width
        anchors.bottom: parent.bottom
        anchors.bottomMargin: parent.height / 2
        width: height * 16 / 9
        fillMode: Image.PreserveAspectFit
        source: visible ? imagePath(inPoint) : ''
    }

    Row {
        id: waveform

        property int maxWidth: Math.max(application.maxTextureSize / 2, 2048)
        property int innerWidth: clipRoot.width - clipRoot.border.width * 2

        visible: settings.timelineShowWaveforms && hasAudio
        height: (isAudio || parent.height <= 20) ? parent.height : parent.height / 2
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: parent.border.width
        opacity: 0.7

        Repeater {
            id: waveformRepeater

            model: Math.ceil(waveform.innerWidth / waveform.maxWidth)

            Shotcut.TimelineWaveform {
                property int channels: 2

                width: Math.min(waveform.innerWidth, waveform.maxWidth)
                height: waveform.height
                fillColor: getColor()
                inPoint: Math.round((clipRoot.inPoint + index * waveform.maxWidth / timeScale) * speed) * channels
                outPoint: inPoint + Math.round(width / timeScale * speed) * channels
                active: ((clipRoot.x + x + width) > tracksFlickable.contentX) && ((clipRoot.x + x) < tracksFlickable.contentX + tracksFlickable.width) && ((trackRoot.y + y + height) > tracksFlickable.contentY) && ((trackRoot.y + y) < tracksFlickable.contentY + tracksFlickable.height) // top edge
            }
        }
    }

    Rectangle {
        // audio peak line
        width: parent.width - parent.border.width * 2
        visible: waveform.visible
        height: 1
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.leftMargin: parent.border.width
        anchors.bottomMargin: waveform.height * 0.9
        color: Qt.darker(parent.color)
        opacity: 0.7
    }

    Rectangle {
        // text background
        color: 'lightgray'
        visible: !isBlank
        opacity: 0.7
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.topMargin: parent.border.width
        anchors.leftMargin: parent.border.width + ((isAudio || isAdjustment || !settings.timelineShowThumbnails) ? 0 : inThumbnail.width)
        width: label.width + 2
        height: label.height
    }

    Text {
        id: label

        text: clipName
        visible: !isBlank
        font.pointSize: 8
        color: 'black'

        anchors {
            top: parent.top
            left: parent.left
            topMargin: parent.border.width + 1
            leftMargin: parent.border.width + ((isAudio || isAdjustment || !settings.timelineShowThumbnails) ? 0 : inThumbnail.width) + 1
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        propagateComposedEvents: true
        cursorShape: (trimInMouseArea.drag.active || trimOutMouseArea.drag.active) ? Qt.SizeHorCursor : (animateInMouseArea.drag.active || animateOutMouseArea.drag.active) ? Qt.PointingHandCursor : clipRoot.defaultCursorShape
        onClicked: clipRoot.rightClicked()
    }

    Shotcut.TimelineTriangle {
        id: animateInTriangle

        visible: !isBlank
        width: parent.animateIn * timeScale
        height: parent.height - parent.border.width * 2
        interpolation: clipRoot.animateInType
        reverse: false
        fillColor: Qt.rgba(0, 0, 0, 0.5)
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: parent.border.width

        MouseArea {
            anchors.fill: parent
            visible: !clipRoot.isBlank && clipRoot.animateIn > 0
            acceptedButtons: Qt.RightButton
            onClicked: clipRoot.animateInRightClicked()
        }
    }

    Shotcut.MessageDialog {
        id: confirmRemoveAdvancedDialog

        title: qsTr("Confirm Removing Advanced Keyframes")
        text: qsTr('This will remove all advanced keyframes to enable simple keyframes.<p>Do you still want to do this?')
        buttons: MessageDialog.Yes | MessageDialog.No
        onAccepted: {
            parameters.removeAdvancedKeyframes();
        }
    }

    Rectangle {
        id: animateInControl

        visible: metadata !== null && metadata.keyframes.allowAnimateIn
        enabled: !isBlank
        anchors.left: animateInTriangle.right
        anchors.top: animateInTriangle.top
        anchors.leftMargin: Math.min(clipRoot.width - animateInTriangle.width - width, 0)
        anchors.topMargin: -3
        width: 14
        height: 14
        radius: 7
        z: 1
        color: 'black'
        border.width: 2
        border.color: 'white'
        opacity: enabled ? 0.7 : 0
        Drag.active: animateInMouseArea.drag.active

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            onClicked: {
                if (clipRoot.animateIn > 0)
                    clipRoot.animateInRightClicked();
                else
                    clipRoot.rightClicked();
            }
        }

        MouseArea {
            id: animateInMouseArea

            property int startX
            property int startFadeIn
            property bool dragBlocked: false

            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            drag.target: parent
            drag.axis: Drag.XAxis
            drag.minimumX: 0
            drag.maximumX: clipRoot.width
            onPressed: {
                if (parameters.advancedKeyframesInUse()) {
                    dragBlocked = true;
                    cursorShape = Qt.ForbiddenCursor;
                } else {
                    dragBlocked = false;
                    root.stopScrolling = true;
                    startX = parent.x;
                    startFadeIn = animateIn;
                    parent.anchors.left = undefined;
                }
            }
            onReleased: {
                cursorShape = Qt.PointingHandCursor;
                if (dragBlocked) {
                    confirmRemoveAdvancedDialog.open();
                } else {
                    root.stopScrolling = false;
                    parent.anchors.left = animateInTriangle.right;
                    bubbleHelp.hide();
                }
            }
            onPositionChanged: mouse => {
                if (!dragBlocked && mouse.buttons === Qt.LeftButton) {
                    var delta = Math.round((parent.x - startX) / timeScale);
                    var duration = Math.min(Math.max(0, startFadeIn + delta), clipDuration);
                    filter.animateIn = duration;
                    // Show fade duration as time in a "bubble" help.
                    var s = application.timeFromFrames(Math.max(duration, 0));
                    bubbleHelp.show(s.substring(6));
                }
            }
            onDoubleClicked: filter.animateIn = (filter.animateIn > 0) ? 0 : Math.round(profile.fps)
            onExited: animateInControl.scale = 1

            ToolTip {
                text: clipRoot.animateIn > 0 ? qsTr('Animate In: %1').arg(parameters.interpolationName(clipRoot.animateInType)) : qsTr('Drag to set first simple keyframe')
                visible: parent.containsMouse && !parent.pressed
                delay: 500
                timeout: 5000
            }
        }

        SequentialAnimation on scale {
            loops: Animation.Infinite
            running: animateInMouseArea.containsMouse

            NumberAnimation {
                from: 1
                to: 1.5
                duration: 250
                easing.type: Easing.InOutQuad
            }

            NumberAnimation {
                from: 1.5
                to: 1
                duration: 250
                easing.type: Easing.InOutQuad
            }
        }
    }

    Shotcut.TimelineTriangle {
        id: animateOutTriangle

        visible: !isBlank
        width: parent.animateOut * timeScale
        height: parent.height - parent.border.width * 2
        interpolation: clipRoot.animateOutType
        reverse: true
        fillColor: Qt.rgba(0, 0, 0, 0.5)
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: parent.border.width

        MouseArea {
            anchors.fill: parent
            visible: !clipRoot.isBlank && clipRoot.animateOut > 0
            acceptedButtons: Qt.RightButton
            onClicked: clipRoot.animateOutRightClicked()
        }
    }

    Rectangle {
        id: animateOutControl

        visible: metadata !== null && metadata.keyframes.allowAnimateOut
        enabled: !isBlank
        anchors.right: animateOutTriangle.left
        anchors.top: animateOutTriangle.top
        anchors.rightMargin: Math.min(clipRoot.width - animateOutTriangle.width - width, 0)
        anchors.topMargin: -3
        width: 14
        height: 14
        radius: 7
        color: 'black'
        border.width: 2
        border.color: 'white'
        opacity: enabled ? 0.7 : 0
        Drag.active: animateOutMouseArea.drag.active

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            onClicked: {
                if (clipRoot.animateOut > 0)
                    clipRoot.animateOutRightClicked();
                else
                    clipRoot.rightClicked();
            }
        }

        MouseArea {
            id: animateOutMouseArea

            property int startX
            property int startFadeOut
            property bool dragBlocked: false

            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            drag.target: parent
            drag.axis: Drag.XAxis
            drag.minimumX: -width - 1
            drag.maximumX: clipRoot.width
            onPressed: {
                if (parameters.advancedKeyframesInUse()) {
                    dragBlocked = true;
                    cursorShape = Qt.ForbiddenCursor;
                } else {
                    dragBlocked = false;
                    root.stopScrolling = true;
                    startX = parent.x;
                    startFadeOut = animateOut;
                    parent.anchors.right = undefined;
                }
            }
            onReleased: {
                cursorShape = Qt.PointingHandCursor;
                if (dragBlocked) {
                    confirmRemoveAdvancedDialog.open();
                } else {
                    root.stopScrolling = false;
                    parent.anchors.right = animateOutTriangle.left;
                    bubbleHelp.hide();
                }
            }
            onPositionChanged: mouse => {
                if (!dragBlocked && mouse.buttons === Qt.LeftButton) {
                    var delta = Math.round((startX - parent.x) / timeScale);
                    var duration = Math.min(Math.max(0, startFadeOut + delta), clipDuration);
                    filter.animateOut = duration;
                    // Show fade duration as time in a "bubble" help.
                    var s = application.timeFromFrames(Math.max(duration, 0));
                    bubbleHelp.show(s.substring(6));
                }
            }
            onDoubleClicked: filter.animateOut = (filter.animateOut > 0) ? 0 : Math.round(profile.fps)
            onExited: animateOutControl.scale = 1

            ToolTip {
                text: clipRoot.animateOut > 0 ? qsTr('Animate Out: %1').arg(parameters.interpolationName(clipRoot.animateOutType)) : qsTr('Drag to set second simple keyframe')
                visible: parent.containsMouse && !parent.pressed
                delay: 500
                timeout: 5000
            }
        }

        SequentialAnimation on scale {
            loops: Animation.Infinite
            running: animateOutMouseArea.containsMouse

            NumberAnimation {
                from: 1
                to: 1.5
                duration: 250
                easing.type: Easing.InOutQuad
            }

            NumberAnimation {
                from: 1.5
                to: 1
                duration: 250
                easing.type: Easing.InOutQuad
            }
        }
    }

    Rectangle {
        id: trimIn

        visible: metadata !== null && metadata.keyframes.allowTrim
        enabled: !isBlank
        anchors.left: parent.left
        anchors.leftMargin: 0
        height: parent.height
        width: 5
        color: isAudio ? 'green' : 'lawngreen'
        opacity: enabled ? 0.5 : 0
        Drag.active: trimInMouseArea.drag.active
        Drag.proposedAction: Qt.MoveAction

        MouseArea {
            id: trimInMouseArea

            property double startX

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.SizeHorCursor
            drag.target: parent
            drag.axis: Drag.XAxis
            onPressed: {
                root.stopScrolling = true;
                startX = mapToItem(null, x, y).x;
                originalX = 0; // reusing originalX to accumulate delta for bubble help
                parent.anchors.left = undefined;
            }
            onReleased: {
                root.stopScrolling = false;
                parent.anchors.left = clipRoot.left;
                clipRoot.trimmedIn(clipRoot);
            }
            onPositionChanged: mouse => {
                if (mouse.buttons === Qt.LeftButton) {
                    var newX = mapToItem(null, x, y).x;
                    var delta = Math.round((newX - startX) / timeScale);
                    if (Math.abs(delta) > 0) {
                        originalX += delta;
                        clipRoot.trimmingIn(clipRoot, delta, mouse);
                        startX = newX;
                    }
                }
            }
        }
    }

    Rectangle {
        id: trimOut

        visible: metadata !== null && metadata.keyframes.allowTrim
        enabled: !isBlank
        anchors.right: parent.right
        anchors.rightMargin: 0
        height: parent.height
        width: 5
        color: 'red'
        opacity: enabled ? 0.5 : 0
        Drag.active: trimOutMouseArea.drag.active
        Drag.proposedAction: Qt.MoveAction

        MouseArea {
            id: trimOutMouseArea

            property int duration

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.SizeHorCursor
            drag.target: parent
            drag.axis: Drag.XAxis
            onPressed: {
                root.stopScrolling = true;
                duration = clipDuration;
                originalX = 0; // reusing originalX to accumulate delta for bubble help
                parent.anchors.right = undefined;
            }
            onReleased: {
                root.stopScrolling = false;
                parent.anchors.right = clipRoot.right;
                clipRoot.trimmedOut(clipRoot);
            }
            onPositionChanged: mouse => {
                if (mouse.buttons === Qt.LeftButton) {
                    var newDuration = Math.round((parent.x + parent.width) / timeScale);
                    var delta = duration - newDuration;
                    if (Math.abs(delta) > 0) {
                        originalX += delta;
                        clipRoot.trimmingOut(clipRoot, delta, mouse);
                        duration = newDuration;
                    }
                }
            }
        }
    }

    gradient: Gradient {
        GradientStop {
            id: gradientStop

            position: 0
            color: Qt.lighter(getColor())
        }

        GradientStop {
            id: gradientStop2

            position: 1
            color: getColor()
        }
    }

    Connections {
        function onAudioLevelsChanged() {
            generateWaveform();
        }

        target: producer
    }
}
