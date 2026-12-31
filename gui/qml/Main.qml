import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root
    width: 1180
    height: 760
    minimumWidth: 920
    minimumHeight: 620
    visible: true
    title: "AXIOS — Local AI Runtime"
    color: "#0B0F17"

    property int currentPage: 0
    property var navItems: ["Dashboard", "Models", "Chat", "Memory", "Scheduler", "Settings"]
    property string chatTranscript: "System: Load a GGUF model on the Models page, then send a prompt below.\n"
    property string lastStats: ""

    Connections {
        target: axiosBridge
        function onTokenReceived(piece) {
            chatTranscript += piece
        }
        function onGenerationFinished(statsLine, ok, errorText) {
            chatTranscript += "\n"
            if (!ok) {
                chatTranscript += "Error: " + errorText + "\n"
            } else {
                lastStats = statsLine
                chatTranscript += "[" + statsLine + "]\n"
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Left Navigation Rail
        Rectangle {
            Layout.preferredWidth: 210
            Layout.fillHeight: true
            color: "#111827"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 8

                Label {
                    text: "AXIOS"
                    color: "#22D3EE"
                    font.pixelSize: 22
                    font.bold: true
                }
                Label {
                    text: "Local AI Runtime"
                    color: "#94A3B8"
                    font.pixelSize: 12
                }
                Rectangle { height: 1; Layout.fillWidth: true; color: "#1E293B" }

                Repeater {
                    model: navItems
                    Button {
                        Layout.fillWidth: true
                        height: 40
                        text: modelData
                        onClicked: currentPage = index
                        background: Rectangle {
                            radius: 8
                            color: currentPage === index ? "#1E293B" : "transparent"
                            border.color: currentPage === index ? "#22D3EE" : "transparent"
                        }
                        contentItem: Label {
                            text: parent.text
                            color: currentPage === index ? "#22D3EE" : "#E2E8F0"
                            font.bold: currentPage === index
                            verticalAlignment: Text.AlignVCenter
                            leftPadding: 10
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: "#64748B"
                    font.pixelSize: 11
                    text: axiosBridge.statusMessage
                }
            }
        }

        // Main Content Area
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: currentPage

            // 0: Dashboard
            Item {
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 24
                    spacing: 16

                    Label { text: "System Dashboard"; color: "#F8FAFC"; font.pixelSize: 24; font.bold: true }
                    Label { text: axiosBridge.versionBanner; color: "#94A3B8"; font.pixelSize: 13 }

                    GridLayout {
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 16
                        Layout.fillWidth: true

                        Rectangle {
                            Layout.fillWidth: true; height: 135; radius: 12; color: "#161E2E"
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 16
                                Label { text: "CPU"; color: "#38BDF8"; font.bold: true }
                                Label { text: axiosBridge.cpuName; color: "#E2E8F0"; elide: Text.ElideRight; Layout.fillWidth: true }
                                ProgressBar { Layout.fillWidth: true; value: axiosBridge.cpuUsagePct / 100.0 }
                                Label { text: axiosBridge.cpuUsagePct.toFixed(1) + "% utilization"; color: "#94A3B8" }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true; height: 135; radius: 12; color: "#161E2E"
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 16
                                Label { text: "NVIDIA GPU & VRAM"; color: "#34D399"; font.bold: true }
                                Label { text: axiosBridge.gpuName; color: "#E2E8F0"; elide: Text.ElideRight; Layout.fillWidth: true }
                                ProgressBar {
                                    Layout.fillWidth: true
                                    value: axiosBridge.vramTotalMib > 0 ? (axiosBridge.vramUsedMib / axiosBridge.vramTotalMib) : 0
                                }
                                Label {
                                    text: axiosBridge.gpuAvailable
                                          ? (axiosBridge.vramUsedMib.toFixed(0) + " / " + axiosBridge.vramTotalMib.toFixed(0) +
                                             " MiB | Util " + axiosBridge.gpuUtilPct + "% | " + axiosBridge.gpuTempC + " C")
                                          : "GPU Unavailable"
                                    color: "#94A3B8"
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true; height: 135; radius: 12; color: "#161E2E"
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 16
                                Label { text: "System RAM"; color: "#FBBF24"; font.bold: true }
                                ProgressBar {
                                    Layout.fillWidth: true
                                    value: axiosBridge.ramTotalMib > 0 ? (axiosBridge.ramUsedMib / axiosBridge.ramTotalMib) : 0
                                }
                                Label {
                                    text: axiosBridge.ramUsedMib.toFixed(0) + " / " + axiosBridge.ramTotalMib.toFixed(0) +
                                          " MiB (Pressure: " + axiosBridge.ramPressure + ")"
                                    color: "#94A3B8"
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true; height: 135; radius: 12; color: "#161E2E"
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 16
                                Label { text: "Runtime & Active Model"; color: "#C084FC"; font.bold: true }
                                Label {
                                    text: "Model: " + (axiosBridge.activeModelId.length > 0 ? axiosBridge.activeModelId : "(none)")
                                    color: "#E2E8F0"
                                }
                                Label { text: "Status: " + axiosBridge.inferenceStatus; color: "#94A3B8" }
                                Label { text: lastStats.length > 0 ? lastStats : "No inference run yet"; color: "#64748B" }
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }

            // 1: Models
            Item {
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 24; spacing: 12
                    Label { text: "Model Management"; color: "#F8FAFC"; font.pixelSize: 24; font.bold: true }

                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        TextField { id: modelPathField; Layout.fillWidth: true; placeholderText: "Path to .gguf model..." }
                        TextField { id: modelAliasField; Layout.preferredWidth: 160; placeholderText: "Alias (optional)" }
                        Button {
                            text: "Register"
                            onClicked: {
                                axiosBridge.registerModel(modelPathField.text, modelAliasField.text)
                                modelPathField.text = ""
                                modelAliasField.text = ""
                            }
                        }
                        Button { text: "Unload Active"; enabled: !axiosBridge.busy; onClicked: axiosBridge.unloadModel() }
                    }

                    ListView {
                        Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 8
                        model: axiosBridge.modelsList
                        delegate: Rectangle {
                            width: ListView.view.width; height: 56; radius: 8; color: "#161E2E"
                            RowLayout {
                                anchors.fill: parent; anchors.margins: 12
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Label { text: modelData.id + (modelData.alias ? " (" + modelData.alias + ")" : ""); color: "#F8FAFC"; font.bold: true }
                                    Label { text: modelData.sizeMib + " MiB | " + modelData.status + " | " + modelData.path; color: "#94A3B8"; font.pixelSize: 11; elide: Text.ElideMiddle; Layout.fillWidth: true }
                                }
                                Button {
                                    text: "Load"
                                    enabled: !axiosBridge.busy
                                    onClicked: axiosBridge.loadModel(modelData.id)
                                }
                            }
                        }
                    }
                }
            }

            // 2: Chat
            Item {
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 24; spacing: 12
                    Label { text: "Interactive Inference & Chat"; color: "#F8FAFC"; font.pixelSize: 24; font.bold: true }
                    Label {
                        text: "Active Model: " + (axiosBridge.activeModelId.length > 0 ? axiosBridge.activeModelId : "(none loaded)")
                        color: "#38BDF8"
                    }

                    ScrollView {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        TextArea {
                            readOnly: true
                            wrapMode: TextArea.Wrap
                            color: "#E2E8F0"
                            text: chatTranscript
                            background: Rectangle { color: "#161E2E"; radius: 10 }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        TextField {
                            id: promptField
                            Layout.fillWidth: true
                            placeholderText: "Enter prompt..."
                            onAccepted: sendBtn.clicked()
                        }
                        Button {
                            id: sendBtn
                            text: axiosBridge.busy ? "Running..." : "Send"
                            enabled: !axiosBridge.busy
                            onClicked: {
                                if (promptField.text.trim().length === 0) return
                                chatTranscript += "\nYou: " + promptField.text + "\nAI: "
                                axiosBridge.sendPrompt(promptField.text, 256, 0.7)
                                promptField.text = ""
                            }
                        }
                        Button { text: "Stop"; enabled: axiosBridge.busy; onClicked: axiosBridge.stopGeneration() }
                    }
                }
            }

            // 3: Memory
            Item {
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 24; spacing: 12
                    Label { text: "Persistent AI Memory (SQLite)"; color: "#F8FAFC"; font.pixelSize: 24; font.bold: true }

                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        TextField { id: memTextField; Layout.fillWidth: true; placeholderText: "Add shared memory note..." }
                        TextField { id: memTagsField; Layout.preferredWidth: 160; placeholderText: "tags" }
                        Button {
                            text: "Save"
                            onClicked: {
                                axiosBridge.addMemory(memTextField.text, memTagsField.text)
                                memTextField.text = ""
                                memTagsField.text = ""
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        TextField { id: memSearchField; Layout.fillWidth: true; placeholderText: "Search memories..." }
                        Button { text: "Search"; onClicked: axiosBridge.searchMemories(memSearchField.text) }
                    }

                    ListView {
                        Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 6
                        model: axiosBridge.memoriesList
                        delegate: Rectangle {
                            width: ListView.view.width; height: 52; radius: 8; color: "#161E2E"
                            RowLayout {
                                anchors.fill: parent; anchors.margins: 10
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Label { text: "[" + modelData.id + "] " + modelData.content; color: "#E2E8F0"; elide: Text.ElideRight; Layout.fillWidth: true }
                                    Label { text: "tags: " + modelData.tags + " | " + modelData.createdAt; color: "#64748B"; font.pixelSize: 11 }
                                }
                                Button { text: "Delete"; onClicked: axiosBridge.deleteMemory(modelData.id) }
                            }
                        }
                    }
                }
            }

            // 4: Scheduler
            Item {
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 24; spacing: 12
                    Label { text: "Resource-Aware Scheduler"; color: "#F8FAFC"; font.pixelSize: 24; font.bold: true }

                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        TextField { id: schedModelField; Layout.fillWidth: true; placeholderText: "Model ID, alias, or .gguf path" }
                        TextField { id: schedCtxField; Layout.preferredWidth: 110; text: "2048"; placeholderText: "Ctx" }
                        Button {
                            text: "Explain Placement"
                            onClicked: axiosBridge.recommendSchedule(schedModelField.text, parseInt(schedCtxField.text))
                        }
                    }

                    TextArea {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        readOnly: true
                        wrapMode: TextArea.Wrap
                        color: "#E2E8F0"
                        text: axiosBridge.schedulerOutput
                        background: Rectangle { color: "#161E2E"; radius: 10 }
                    }
                }
            }

            // 5: Settings
            Item {
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 24; spacing: 14
                    Label { text: "Runtime Settings"; color: "#F8FAFC"; font.pixelSize: 24; font.bold: true }

                    CheckBox { id: preferGpuCheck; text: "Prefer GPU Offloading"; checked: axiosBridge.preferGpu }
                    RowLayout {
                        Label { text: "Max VRAM (MiB):"; color: "#E2E8F0"; Layout.preferredWidth: 180 }
                        TextField { id: vramField; text: axiosBridge.maxVramMib.toString(); Layout.preferredWidth: 140 }
                    }
                    RowLayout {
                        Label { text: "Default Context Length:"; color: "#E2E8F0"; Layout.preferredWidth: 180 }
                        TextField { id: ctxField; text: axiosBridge.defaultContextLength.toString(); Layout.preferredWidth: 140 }
                    }
                    Button {
                        text: "Apply Settings"
                        onClicked: axiosBridge.applySettings(preferGpuCheck.checked, parseInt(vramField.text), parseInt(ctxField.text))
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }
    }
}
