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

Rectangle {
    id: root

    required property QtObject dialogModel

    readonly property int minDialogWidth: 492
    readonly property int contentMargin: 12

    color: dialogPalette.window
    width: Math.max(minDialogWidth, Math.ceil(contentLayout.implicitWidth) + contentMargin * 2)
    height: Math.ceil(contentLayout.implicitHeight) + contentMargin * 2

    SystemPalette {
        id: dialogPalette

        colorGroup: SystemPalette.Active
    }

    component OptionCheckBox: Item {
        id: optionRoot

        property alias checkBoxObjectName: box.objectName
        property alias text: box.text
        property bool checkedValue: false
        property alias checkEnabled: box.enabled
        property string tipText: ""
        signal userToggled(bool checked)

        implicitWidth: box.implicitWidth
        implicitHeight: box.implicitHeight

        CheckBox {
            id: box

            onToggled: optionRoot.userToggled(checked)

            Binding on checked {
                value: optionRoot.checkedValue
                restoreMode: Binding.RestoreNone
            }
        }

        HoverHandler {
            id: optionHover
        }

        ToolTip.visible: optionRoot.tipText.length > 0 && optionHover.hovered
        ToolTip.delay: 1000
        ToolTip.timeout: 5000
        ToolTip.text: optionRoot.tipText
    }

    ColumnLayout {
        id: contentLayout

        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            margins: root.contentMargin
        }
        spacing: 8
        Keys.onReturnPressed: dialogModel.accept()
        Keys.onEnterPressed: dialogModel.accept()

        Label {
            id: messageLabel

            objectName: "messageLabel"
            Layout.fillWidth: true
            Layout.preferredWidth: root.minDialogWidth - root.contentMargin * 2
            text: dialogModel.message
            wrapMode: Text.WordWrap
            color: dialogPalette.windowText
        }

        RowLayout {
            Layout.fillWidth: true

            Label {
                text: qsTr("good")
                color: dialogPalette.windowText
            }

            Item {
                Layout.fillWidth: true
            }

            Label {
                text: qsTr("better")
                color: dialogPalette.windowText
            }

            Item {
                Layout.fillWidth: true
            }

            Label {
                text: qsTr("best")
                color: dialogPalette.windowText
            }
        }

        Slider {
            id: formatSlider

            objectName: "formatSlider"
            Layout.fillWidth: true
            from: 0
            to: 2
            stepSize: 1
            snapMode: Slider.SnapAlways
            onMoved: dialogModel.formatIndex = Math.round(value)

            Binding on value {
                value: dialogModel.formatIndex
                restoreMode: Binding.RestoreNone
            }
        }

        RowLayout {
            Layout.fillWidth: true

            Label {
                text: qsTr("medium")
                color: dialogPalette.windowText
            }

            Item {
                Layout.fillWidth: true
            }

            Label {
                text: qsTr("BIG")
                color: dialogPalette.windowText
            }

            Item {
                Layout.fillWidth: true
            }

            Label {
                text: qsTr("HUGE")
                font.bold: true
                color: "#ff0000"
            }
        }

        Label {
            id: formatLabel

            objectName: "formatLabel"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: dialogModel.formatLabel
            color: dialogPalette.windowText
        }

        CheckBox {
            id: dontShowCheckBox

            objectName: "dontShowCheckBox"
            visible: dialogModel.showCheckBox
            text: qsTr("Do not show this anymore.", "Convert to equirectangular format dialog")
            onToggled: dialogModel.checkBoxChecked = checked

            Binding on checked {
                value: dialogModel.checkBoxChecked
                restoreMode: Binding.RestoreNone
            }
        }

        ColumnLayout {
            id: advancedSection

            objectName: "advancedSection"
            visible: dialogModel.advancedVisible
            Layout.fillWidth: true
            spacing: 4

            Rectangle {
                Layout.fillWidth: true
                Layout.topMargin: 4
                Layout.bottomMargin: 4
                height: 1
                color: dialogPalette.mid
            }

            OptionCheckBox {
                checkBoxObjectName: "stabilizeCheckBox"
                text: qsTr("Stabilize (anti-shake)")
                checkedValue: dialogModel.stabilize
                tipText: qsTr("Reduce camera shake using the embedded GoPro gyroscope and orientation metadata.")
                onUserToggled: checked => dialogModel.stabilize = checked
            }

            OptionCheckBox {
                checkBoxObjectName: "horizonLevelCheckBox"
                text: qsTr("Horizon level")
                checkEnabled: dialogModel.stabilize
                checkedValue: dialogModel.horizonLevelRaw
                tipText: qsTr("Keep the horizon level using gravity sensor metadata. Requires Stabilize.")
                onUserToggled: checked => dialogModel.horizonLevelRaw = checked
            }

            OptionCheckBox {
                checkBoxObjectName: "directionLockCheckBox"
                text: qsTr("Direction lock")
                checkEnabled: dialogModel.stabilize
                checkedValue: dialogModel.directionLockRaw
                tipText: qsTr("Lock the viewing direction to the world instead of following camera turns. Requires Stabilize.")
                onUserToggled: checked => dialogModel.directionLockRaw = checked
            }

            OptionCheckBox {
                checkBoxObjectName: "keepAdvancedCheckBox"
                text: qsTr("Keep Advanced open")
                checkedValue: dialogModel.keepAdvancedOpen
                tipText: qsTr("Enable this to keep the Advanced section open for the next time this dialog appears.")
                onUserToggled: checked => dialogModel.keepAdvancedOpen = checked
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8

            Shotcut.Button {
                id: advancedButton

                objectName: "advancedButton"
                text: qsTr("Advanced")
                checkable: true
                onClicked: dialogModel.advancedVisible = !dialogModel.advancedVisible

                Binding on checked {
                    value: dialogModel.advancedVisible
                    restoreMode: Binding.RestoreNone
                }
            }

            Item {
                Layout.fillWidth: true
            }

            Shotcut.Button {
                id: okButton

                objectName: "okButton"
                text: qsTr("OK")
                highlighted: true
                onClicked: dialogModel.accept()
            }

            Shotcut.Button {
                id: cancelButton

                objectName: "cancelButton"
                text: qsTr("Cancel")
                onClicked: dialogModel.reject()
            }
        }
    }
}
