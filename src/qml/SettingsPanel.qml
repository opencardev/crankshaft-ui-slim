/*
 * Project: Crankshaft
 * Settings panel shell.
 *
 * This dialog only handles frame/navigation/reset. Tab content is split into
 * dedicated files under qml/settings for maintainability.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "settings" as SettingsTabs

Dialog {
    id: settingsPanel
    property int displayRotation: 0
    readonly property bool isQuarterTurn: displayRotation === 90 || displayRotation === 270
    readonly property int contentMargin: isQuarterTurn ? 12 : 18
    readonly property int sectionSpacing: isQuarterTurn ? 8 : 12
    readonly property int headerTitleSize: isQuarterTurn ? 16 : 18
    readonly property int tabFontSize: isQuarterTurn ? 10 : 11
    readonly property int panelInnerMargin: isQuarterTurn ? 10 : 14
    readonly property int railWidth: 140
    // Index of the screen shown beside the rail.
    property int currentIndex: 0
    title: ""
    modal: true
    parent: Overlay.overlay
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    // Keep content proportions readable after rotating the dialog content.
    width: isQuarterTurn
           ? Math.min(460, parent.width * 0.94)
           : Math.min(760, parent.width * 0.96)
    height: isQuarterTurn
            ? Math.min(760, parent.height * 0.96)
            : Math.min(460, parent.height * 0.94)
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    padding: 0
    z: 1000

    standardButtons: Dialog.NoButton

    background: Rectangle {
        radius: settingsPanel.isQuarterTurn ? 12 : 16
        color: settingsPanel.Material.theme === Material.Dark
               ? settingsPanel.Material.background
               : settingsPanel.Material.dialogColor
        border.width: 1
        border.color: Qt.rgba(settingsPanel.Material.accent.r,
                              settingsPanel.Material.accent.g,
                              settingsPanel.Material.accent.b, 0.65)
    }

    Item {
        id: rotatedViewport
        anchors.fill: parent
        clip: true

        Item {
            id: rotatedContent
            anchors.centerIn: parent
            width: (settingsPanel.displayRotation === 90 || settingsPanel.displayRotation === 270)
                   ? rotatedViewport.height
                   : rotatedViewport.width
            height: (settingsPanel.displayRotation === 90 || settingsPanel.displayRotation === 270)
                    ? rotatedViewport.width
                    : rotatedViewport.height

            transform: Rotation {
                angle: settingsPanel.displayRotation
                origin.x: rotatedContent.width / 2
                origin.y: rotatedContent.height / 2
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: settingsPanel.contentMargin
                spacing: settingsPanel.sectionSpacing

                RowLayout {
                    Layout.fillWidth: true
                    spacing: settingsPanel.isQuarterTurn ? 6 : 8

                    Label {
                        text: qsTr("Settings", "SettingsPanel")
                        font.pointSize: settingsPanel.headerTitleSize
                        font.bold: true
                        Layout.fillWidth: true
                    }

                    Label {
                        text: qsTr("Slim UI", "SettingsPanel")
                        font.pointSize: settingsPanel.isQuarterTurn ? 9 : 10
                        opacity: 0.7
                    }

                    // Two taps, so that a stray touch does not turn the head unit off.
                    Button {
                        id: shutDownButton
                        property int taps: 0
                        text: [qsTr("Shut down", "SettingsPanel"),
                               qsTr("Tap again to shut down", "SettingsPanel"),
                               qsTr("Shutting down...", "SettingsPanel")][taps]
                        highlighted: taps > 0
                        enabled: taps < 2
                        onClicked: {
                            taps++
                            shutDownReset.restart()
                            if (taps === 2) {
                                _serviceProvider.shutDownDevice()
                            }
                        }

                        Timer {
                            id: shutDownReset
                            interval: 5000
                            onTriggered: shutDownButton.taps = 0
                        }
                    }

                    Button {
                        visible: settingsPanel.isQuarterTurn
                        text: qsTr("Close", "SettingsPanel")
                        onClicked: settingsPanel.close()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: settingsPanel.sectionSpacing

                    // Left rail of screens, as in the OpenCarDev-Diag desktop UI. The active
                    // screen is highlighted and shown beside the rail.
                    ColumnLayout {
                        Layout.preferredWidth: settingsPanel.railWidth
                        Layout.fillHeight: true
                        spacing: settingsPanel.isQuarterTurn ? 4 : 6

                        Button {
                            Layout.fillWidth: true
                            text: qsTr("Display", "SettingsPanel")
                            font.pointSize: settingsPanel.tabFontSize
                            highlighted: settingsPanel.currentIndex === 0
                            onClicked: settingsPanel.currentIndex = 0
                        }
                        Button {
                            Layout.fillWidth: true
                            text: qsTr("Audio", "SettingsPanel")
                            font.pointSize: settingsPanel.tabFontSize
                            highlighted: settingsPanel.currentIndex === 1
                            onClicked: settingsPanel.currentIndex = 1
                        }
                        Button {
                            Layout.fillWidth: true
                            text: qsTr("Connection", "SettingsPanel")
                            font.pointSize: settingsPanel.tabFontSize
                            highlighted: settingsPanel.currentIndex === 2
                            onClicked: settingsPanel.currentIndex = 2
                        }
                        Button {
                            Layout.fillWidth: true
                            text: qsTr("Bluetooth", "SettingsPanel")
                            font.pointSize: settingsPanel.tabFontSize
                            highlighted: settingsPanel.currentIndex === 3
                            onClicked: settingsPanel.currentIndex = 3
                        }
                        Button {
                            Layout.fillWidth: true
                            text: qsTr("OBD", "SettingsPanel")
                            font.pointSize: settingsPanel.tabFontSize
                            highlighted: settingsPanel.currentIndex === 4
                            onClicked: settingsPanel.currentIndex = 4
                        }
                        Item {
                            Layout.fillHeight: true
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: settingsPanel.isQuarterTurn ? 10 : 12
                        color: settingsPanel.Material.theme === Material.Dark
                               ? Qt.rgba(1, 1, 1, 0.02)
                               : Qt.rgba(0, 0, 0, 0.025)
                        border.width: 1
                        border.color: settingsPanel.Material.theme === Material.Dark
                                      ? Qt.rgba(1, 1, 1, 0.08)
                                      : Qt.rgba(0, 0, 0, 0.14)

                        StackLayout {
                            anchors.fill: parent
                            anchors.margins: settingsPanel.panelInnerMargin
                            currentIndex: settingsPanel.currentIndex

                            SettingsTabs.DisplaySettingsTab {
                                preferencesFacade: _preferencesFacade
                            }

                            SettingsTabs.AudioSettingsTab {
                                audioBridge: _audioBridge
                            }

                            SettingsTabs.ConnectionSettingsTab {
                                preferencesFacade: _preferencesFacade
                                onRequestFactoryReset: resetConfirmationDialog.open()
                            }

                            SettingsTabs.BluetoothSettingsTab {
                                bluetoothService: _bluetoothService
                            }

                            SettingsTabs.ObdSettingsTab {
                                obdService: _obdService
                            }
                        }
                    }
                }

                RowLayout {
                    visible: !settingsPanel.isQuarterTurn
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }

                    Button {
                        text: qsTr("Close", "SettingsPanel")
                        onClicked: settingsPanel.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: resetConfirmationDialog
        title: qsTr("Confirm Reset", "SettingsPanel")
        modal: true
        parent: settingsPanel.parent
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2
        z: 1001

        standardButtons: Dialog.Ok | Dialog.Cancel

        Label {
            text: qsTr("Reset all settings to factory defaults?\n\nBrightness: 50%\nAA Fullscreen Delay: Disabled\nVolume: 50%\nMute: off\nBalance: centred\nGuidance ducking: on\nConnection: USB\nTheme: Dark", "SettingsPanel")
            wrapMode: Text.WordWrap
        }

        onAccepted: {
            _preferencesFacade.resetToDefaults()
            _preferencesFacade.saveSettings()
            // Core owns the audio state, so the reset is sent to core rather than saved locally.
            _audioBridge.resetToDefaults()
        }
    }
}
