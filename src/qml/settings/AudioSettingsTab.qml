/*
 * Project: Crankshaft
 * Audio settings tab content.
 *
 * Core owns the audio state. These controls send commands through audioBridge
 * and show the values core reports back.
 *
 * The controls are set from core's state in syncControls(), not bound to it. A
 * binding is lost once the user changes the control, and core's later changes
 * would then never reach it.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "../components" as Components

Item {
    id: root

    required property var audioBridge

    // Core reports availability; until it does, the controls are shown disabled.
    readonly property bool audioAvailable: root.audioBridge ? root.audioBridge.isAudioAvailable : false

    readonly property string selectedOutput: root.audioBridge ? root.audioBridge.selectedOutput : ""
    readonly property string activeOutput: root.audioBridge ? root.audioBridge.activeOutput : ""

    // The chosen output is not the one in use: audio is on the system default, or on another output.
    readonly property bool outputFallback: root.selectedOutput !== "" && root.activeOutput !== root.selectedOutput

    // Rows are {id, label}. The first row is the system default, with an empty id.
    property var outputChoices: []

    function outputName(id) {
        const listed = root.audioBridge ? root.audioBridge.outputs : []
        for (const output of listed) {
            if (output.id === id) {
                return output.name
            }
        }
        return id
    }

    // Maps the reason core gave for a refused command to text for the user.
    function commandErrorText(reason) {
        switch (reason) {
        case "output_not_found":
            return qsTr("That output is no longer connected. Choose another.", "SettingsPanel")
        case "output_unavailable":
            return qsTr("The output could not be changed. Try again.", "SettingsPanel")
        case "out_of_range":
            return qsTr("That value is out of range.", "SettingsPanel")
        case "audio_unavailable":
            return qsTr("Audio is not available on this system.", "SettingsPanel")
        default:
            return qsTr("Core did not accept the audio change.", "SettingsPanel")
        }
    }

    // Rebuilds the choices from core's listing. The model is replaced only when the list
    // changes, so an open dropdown is not reset by unrelated updates.
    function refreshOutputChoices() {
        const choices = [{ id: "", label: qsTr("System default", "SettingsPanel") }]
        const listed = root.audioBridge ? root.audioBridge.outputs : []
        for (const output of listed) {
            const label = output.bluetooth
                ? qsTr("%1 (Bluetooth)", "SettingsPanel").arg(output.name)
                : output.name
            choices.push({ id: output.id, label: label })
        }
        if (JSON.stringify(choices) !== JSON.stringify(root.outputChoices)) {
            root.outputChoices = choices
        }

        const selected = root.selectedOutput
        const index = choices.findIndex((choice) => choice.id === selected)
        const current = index < 0 ? 0 : index
        if (outputCombo.currentIndex !== current) {
            outputCombo.currentIndex = current
        }
    }

    // Sets every control from core's state. Runs on each core update, so the controls follow
    // core even after the user has changed them.
    function syncControls() {
        root.refreshOutputChoices()
        if (!root.audioBridge) {
            return
        }
        bluetoothAutoSwitch.checked = root.audioBridge.bluetoothAutoSelect
        muteSwitch.checked = root.audioBridge.muted
        duckingSwitch.checked = root.audioBridge.duckingEnabled
        // A slider being dragged keeps its position. It is set from core when the drag ends.
        if (!volumeSlider.pressed) {
            volumeSlider.value = root.audioBridge.volume
        }
        if (!balanceSlider.pressed) {
            balanceSlider.value = root.audioBridge.balance
        }
    }

    Component.onCompleted: root.syncControls()

    Connections {
        target: root.audioBridge
        function onStateChanged() { root.syncControls() }
    }

    // Sets the sliders from core when a drag ends, in case core's update arrived during it.
    Connections {
        target: volumeSlider
        function onPressedChanged() { root.syncControls() }
    }

    Connections {
        target: balanceSlider
        function onPressedChanged() { root.syncControls() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        Label {
            Layout.fillWidth: true
            visible: !root.audioAvailable
            text: qsTr("Audio unavailable: core is not reporting an audio output.", "SettingsPanel")
            wrapMode: Text.WordWrap
            font.italic: true
        }

        Label {
            Layout.fillWidth: true
            visible: root.audioBridge ? root.audioBridge.commandError !== "" : false
            text: root.commandErrorText(root.audioBridge ? root.audioBridge.commandError : "")
            wrapMode: Text.WordWrap
            color: Material.color(Material.Red)
        }

        Components.SettingsCard {
            Layout.fillWidth: true
            enabled: root.audioAvailable
            title: qsTr("Output", "SettingsPanel")

            ComboBox {
                id: outputCombo
                Layout.fillWidth: true
                model: root.outputChoices
                textRole: "label"
                valueRole: "id"
                onActivated: (index) => {
                    if (root.audioBridge) {
                        root.audioBridge.setOutputDevice(outputCombo.currentValue)
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Switch to a Bluetooth speaker when it connects", "SettingsPanel")
                    wrapMode: Text.WordWrap
                }

                Switch {
                    id: bluetoothAutoSwitch
                    // clicked, not toggled: toggled also fires when syncControls() sets the value.
                    onClicked: {
                        if (root.audioBridge) {
                            root.audioBridge.setBluetoothAutoSelect(checked)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: root.outputFallback
                text: root.activeOutput === ""
                      ? qsTr("The chosen output is not connected. Audio is playing on the system default.", "SettingsPanel")
                      : qsTr("Audio is playing on %1, not the chosen output.", "SettingsPanel").arg(root.outputName(root.activeOutput))
                wrapMode: Text.WordWrap
                font.italic: true
            }
        }

        Components.SettingsCard {
            Layout.fillWidth: true
            enabled: root.audioAvailable
            title: qsTr("Volume", "SettingsPanel")

            Components.SettingsSlider {
                id: volumeSlider
                Layout.fillWidth: true
                label: ""
                onUserValueChanged: (newValue) => {
                    if (root.audioBridge) {
                        root.audioBridge.setVolume(newValue)
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Mute", "SettingsPanel")
                }

                Switch {
                    id: muteSwitch
                    onClicked: {
                        if (root.audioBridge) {
                            root.audioBridge.setMuted(checked)
                        }
                    }
                }
            }
        }

        Components.SettingsCard {
            Layout.fillWidth: true
            enabled: root.audioAvailable
            title: qsTr("Balance", "SettingsPanel")

            Components.SettingsSlider {
                id: balanceSlider
                Layout.fillWidth: true
                label: ""
                from: -100
                to: 100
                valueSuffix: ""
                onUserValueChanged: (newValue) => {
                    if (root.audioBridge) {
                        root.audioBridge.setBalance(newValue)
                    }
                }
            }
        }

        Components.SettingsCard {
            Layout.fillWidth: true
            enabled: root.audioAvailable
            title: qsTr("Guidance", "SettingsPanel")

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Lower music during navigation prompts", "SettingsPanel")
                    wrapMode: Text.WordWrap
                }

                Switch {
                    id: duckingSwitch
                    onClicked: {
                        if (root.audioBridge) {
                            root.audioBridge.setDuckingEnabled(checked)
                        }
                    }
                }
            }
        }

        Item { Layout.fillHeight: true }
    }
}
