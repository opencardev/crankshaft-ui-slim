/*
 * Project: Crankshaft
 * OBD settings screen content.
 *
 * Presentation only. ObdAdapter supplies the status text, the readings and the trouble-code
 * state, and it sends the read requests to core.
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components" as Components

Item {
    id: root

    required property var obdService

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        Components.SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Adapter", "ObdSettingsTab")

            Label {
                width: parent.width
                wrapMode: Text.WordWrap
                text: root.obdService.statusText
            }

            Label {
                width: parent.width
                visible: text !== ""
                opacity: 0.7
                text: root.obdService.adapterText
            }
        }

        Components.SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Readings", "ObdSettingsTab")
            opacity: root.obdService.readingsStale ? 0.5 : 1.0

            RowLayout {
                width: parent.width

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Speed", "ObdSettingsTab")
                }

                Label {
                    text: root.obdService.speedText
                }
            }

            RowLayout {
                width: parent.width

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Battery", "ObdSettingsTab")
                }

                Label {
                    text: root.obdService.voltageText
                }
            }
        }

        Components.SettingsCard {
            Layout.fillWidth: true
            title: qsTr("Trouble codes", "ObdSettingsTab")

            RowLayout {
                width: parent.width
                spacing: 8

                Button {
                    text: qsTr("Read stored", "ObdSettingsTab")
                    enabled: !root.obdService.storedBusy
                    onClicked: root.obdService.requestDtcs("stored")
                }

                Button {
                    text: qsTr("Read pending", "ObdSettingsTab")
                    enabled: !root.obdService.pendingBusy
                    onClicked: root.obdService.requestDtcs("pending")
                }
            }

            Label {
                width: parent.width
                wrapMode: Text.WordWrap
                text: root.obdService.storedBusy
                      ? qsTr("Reading stored codes...", "ObdSettingsTab")
                      : root.obdService.storedCodes.length > 0
                        ? qsTr("Stored: %1", "ObdSettingsTab").arg(root.obdService.storedCodes.join(", "))
                        : root.obdService.storedMessage
            }

            Label {
                width: parent.width
                wrapMode: Text.WordWrap
                text: root.obdService.pendingBusy
                      ? qsTr("Reading pending codes...", "ObdSettingsTab")
                      : root.obdService.pendingCodes.length > 0
                        ? qsTr("Pending: %1", "ObdSettingsTab").arg(root.obdService.pendingCodes.join(", "))
                        : root.obdService.pendingMessage
            }

            Label {
                width: parent.width
                wrapMode: Text.WordWrap
                opacity: 0.7
                text: qsTr("Read-only. Clearing codes is not available.", "ObdSettingsTab")
            }
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
