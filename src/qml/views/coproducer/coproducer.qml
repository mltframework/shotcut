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

    property string chatModeLabel: qsTr("AI Chat")

    color: activePalette.window
    width: 420
    height: 560

    function modeComboWidth() {
        let widest = "";
        for (let i = 0; i < modeCombo.model.length; ++i) {
            const entry = String(modeCombo.model[i]);
            if (entry.length > widest.length)
                widest = entry;
        }
        if (!widest)
            widest = chatModeLabel;
        modeComboText.text = widest;
        return modeComboText.implicitWidth + 52;
    }

    SystemPalette {
        id: activePalette
    }

    Text {
        id: modeComboText
        visible: false
        font: modeCombo.font
        text: root.chatModeLabel
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: coproducer.mode === 2 ? qsTr("Scripts") : coproducer.statusText
                elide: Text.ElideRight
                color: activePalette.text
                opacity: 0.85
            }

            ComboBox {
                id: modeCombo
                enabled: !shotcut.undo.running
                model: [root.chatModeLabel, qsTr("Search User Guide"), qsTr("Scripts")]
                currentIndex: coproducer.mode
                // Only a user-initiated change persists the mode setting.
                onActivated: index => coproducer.selectMode(index)
                Layout.minimumWidth: root.modeComboWidth()
                Layout.preferredWidth: root.modeComboWidth()

                // User interaction can break the currentIndex binding, so
                // re-sync programmatic changes (e.g. from the Help menu).
                Connections {
                    function onModeChanged() {
                        modeCombo.currentIndex = coproducer.mode;
                    }
                    target: coproducer
                }
            }

            ToolButton {
                visible: coproducer.mode !== 2
                icon.name: "edit-clear"
                icon.source: "qrc:///icons/oxygen/32x32/actions/edit-clear.png"
                enabled: !coproducer.busy
                Accessible.name: qsTr("Clear conversation")
                ToolTip.text: qsTr("Clear conversation and start over")
                ToolTip.visible: hovered
                ToolTip.delay: 400
                onClicked: coproducer.newChat()
            }

            ToolButton {
                visible: coproducer.mode !== 2
                icon.name: "run-build"
                icon.source: "qrc:///icons/oxygen/32x32/actions/run-build.png"
                Accessible.name: qsTr("Coproducer settings")
                ToolTip.text: Accessible.name
                ToolTip.visible: hovered
                ToolTip.delay: 400
                onClicked: coproducer.openSettings()
            }
        }

        ColumnLayout {
            visible: coproducer.mode === 2
            Layout.fillWidth: true
            Layout.fillHeight: true

            RowLayout {
                Layout.fillWidth: true
                ComboBox {
                    id: scriptCombo
                    enabled: !shotcut.undo.running
                    model: coproducer.scripts
                    currentIndex: coproducer.scriptIndex
                    displayText: currentIndex < 0 ? qsTr("Select a script to run") : currentText
                    Layout.fillWidth: true
                    onActivated: index => coproducer.selectScript(index)
                    Connections {
                        function onScriptsChanged() {
                            scriptCombo.currentIndex = coproducer.scriptIndex;
                        }
                        target: coproducer
                    }
                }
                ToolButton {
                    visible: coproducer.scriptWarning.length > 0
                    icon.name: "dialog-warning"
                    icon.source: "qrc:///icons/oxygen/32x32/status/task-attempt.png"
                    Accessible.name: qsTr("Script compatibility warning")
                    ToolTip.text: coproducer.scriptWarning
                    ToolTip.visible: hovered
                    ToolTip.delay: 200
                }
                Button {
                    text: qsTr("Reload")
                    enabled: !shotcut.undo.running
                    onClicked: coproducer.reloadScripts()
                }
                Button {
                    text: qsTr("Open Folder")
                    onClicked: coproducer.openScriptsFolder()
                }
            }
            Label {
                visible: coproducer.scripts.length === 0
                text: qsTr("Add QML files to the scripts folder, then click Reload.")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: coproducer.scriptIndex < 0 && coproducer.scripts.length > 0
                text: qsTr("Select a script to run")
                horizontalAlignment: Text.AlignHCenter
                Layout.fillWidth: true
            }
            Loader {
                id: scriptLoader
                Layout.fillWidth: true
                Layout.fillHeight: true
                active: coproducer.mode === 2
                source: coproducer.scriptSource
            }
            ScrollView {
                visible: coproducer.scriptError.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 100
                TextArea {
                    text: coproducer.scriptError
                    readOnly: true
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                }
            }
        }

        ScrollView {
            visible: coproducer.mode !== 2
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            ListView {
                id: transcriptView
                property bool autoScrollToBottom: false
                property bool finishScrollPending: false
                property int selectionIndex: -1

                function selectBubble(index) {
                    if (selectionIndex === index)
                        return;
                    const previous = itemAtIndex(selectionIndex);
                    if (previous)
                        previous.clearSelection();
                    selectionIndex = index;
                }

                model: coproducer.transcript
                spacing: 8
                clip: true
                onCountChanged: if (count && autoScrollToBottom)
                    positionViewAtEnd()
                onContentHeightChanged: if (count && autoScrollToBottom)
                    positionViewAtEnd()
                onModelChanged: {
                    const selected = itemAtIndex(selectionIndex);
                    if (selected)
                        selected.clearSelection();
                    selectionIndex = -1;
                    if (count && autoScrollToBottom)
                        positionViewAtEnd();
                }

                Connections {
                    target: coproducer
                    function onBusyChanged() {
                        if (coproducer.busy) {
                            transcriptView.autoScrollToBottom = true;
                            transcriptView.finishScrollPending = false;
                        } else {
                            transcriptView.autoScrollToBottom = false;
                            transcriptView.finishScrollPending = true;
                            Qt.callLater(function () {
                                if (transcriptView.finishScrollPending && transcriptView.count > 0) {
                                    transcriptView.positionViewAtEnd();
                                    transcriptView.finishScrollPending = false;
                                }
                            });
                        }
                    }
                }

                delegate: Item {
                    property var item: modelData

                    function clearSelection() {
                        bubbleText.deselect();
                    }

                    width: ListView.view.width
                    height: bubble.implicitHeight + 12

                    Rectangle {
                        id: bubble

                        width: Math.min(parent.width * 0.82, bubbleText.implicitWidth + 24)
                        x: item.role === "user" ? parent.width - width - 12 : 12
                        y: 6
                        radius: 12
                        color: item.role === "user" ? activePalette.highlight : activePalette.alternateBase
                        border.color: activePalette.mid

                        implicitHeight: bubbleText.implicitHeight + 18

                        TextEdit {
                            id: bubbleText
                            anchors.fill: parent
                            anchors.margins: 10
                            text: item.text
                            textFormat: TextEdit.MarkdownText
                            wrapMode: TextEdit.Wrap
                            readOnly: true
                            selectByMouse: true
                            persistentSelection: true
                            font.pointSize: Math.max(8, Qt.application.font.pointSize - 2)
                            color: item.role === "user" ? activePalette.highlightedText : activePalette.text
                            selectionColor: item.role === "user" ? activePalette.highlightedText : activePalette.highlight
                            selectedTextColor: item.role === "user" ? activePalette.highlight : activePalette.highlightedText
                            palette.link: item.role === "user" ? activePalette.highlightedText : "#4da3ff"
                            onLinkActivated: link => Qt.openUrlExternally(link)
                            onSelectedTextChanged: {
                                if (selectedText.length > 0)
                                    transcriptView.selectBubble(index);
                            }
                        }

                        MouseArea {
                            id: linkMouseArea
                            anchors.fill: bubbleText
                            acceptedButtons: Qt.RightButton
                            hoverEnabled: true
                            property string hoveredLink: ""
                            cursorShape: bubbleText.linkAt(mouseX, mouseY) ? Qt.PointingHandCursor : Qt.IBeamCursor
                            onClicked: contextMenu.popup()
                            onPositionChanged: mouse => {
                                const link = bubbleText.linkAt(mouse.x, mouse.y);
                                hoveredLink = link || "";
                                cursorShape = link ? Qt.PointingHandCursor : Qt.IBeamCursor;
                            }
                            onExited: {
                                hoveredLink = "";
                                cursorShape = Qt.IBeamCursor;
                            }
                        }

                        Shotcut.EditMenu {
                            id: contextMenu
                            control: bubbleText
                            readOnly: true
                        }

                        ToolTip {
                            visible: linkMouseArea.containsMouse && linkMouseArea.hoveredLink.length > 0
                            text: linkMouseArea.hoveredLink
                            delay: 0
                            timeout: 3000
                        }
                    }
                }
            }
        }

        RowLayout {
            visible: coproducer.mode !== 2
            Layout.fillWidth: true
            spacing: 8

            TextArea {
                id: promptBox
                Layout.fillWidth: true
                enabled: !coproducer.busy
                text: coproducer.promptText
                placeholderText: coproducer.mode === 1 ? qsTr("Enter English keywords to search the English User Guide...") : qsTr("Ask about Shotcut features and workflows. AI answers may be inaccurate.")
                placeholderTextColor: Qt.alpha(palette.text, 0.4)
                wrapMode: TextEdit.Wrap
                implicitHeight: 80

                Keys.onPressed: function (event) {
                    if (event.key === Qt.Key_Return && !(event.modifiers & Qt.ShiftModifier)) {
                        event.accepted = true;
                        coproducer.promptText = promptBox.text;
                        coproducer.submitPrompt();
                    }
                }

                onTextChanged: coproducer.promptText = text
            }

            Button {
                icon.name: coproducer.busy ? "window-close" : "go-up"
                icon.source: coproducer.busy ? "qrc:///icons/oxygen/32x32/actions/window-close.png" : "qrc:///icons/oxygen/32x32/actions/go-up.png"
                text: ""
                flat: true
                implicitWidth: 32
                implicitHeight: 32
                onClicked: coproducer.submitPrompt()
            }
        }
    }
}
