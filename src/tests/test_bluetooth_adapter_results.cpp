/*
 * Project: Crankshaft
 * This file is part of Crankshaft project.
 * Copyright (C) 2025 OpenCarDev Team
 *
 *  Crankshaft is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  Crankshaft is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with Crankshaft. If not, see <http://www.gnu.org/licenses/>.
 */

#include <QtTest/QtTest>

#include "BluetoothAdapter.h"
#include "RecordingCoreClient.h"

namespace {

const QString kSpeaker = QStringLiteral("AA:BB:CC:DD:EE:FF");
const QString kOther = QStringLiteral("11:22:33:44:55:66");

QVariantMap connectResult(bool success, const QString& address,
                          const QString& error = QString()) {
  return QVariantMap{{QStringLiteral("success"), success},
                     {QStringLiteral("address"), address},
                     {QStringLiteral("name"), QStringLiteral("Car Speaker")},
                     {QStringLiteral("error"), error}};
}

QVariantMap disconnectResult(bool success, const QString& address,
                             const QString& error = QString()) {
  return QVariantMap{{QStringLiteral("success"), success},
                     {QStringLiteral("address"), address},
                     {QStringLiteral("error"), error}};
}

QVariantMap scanResult(bool success, bool discovering, const QVariantList& devices,
                       const QString& error = QString()) {
  return QVariantMap{{QStringLiteral("success"), success},
                     {QStringLiteral("discovering"), discovering},
                     {QStringLiteral("devices"), devices},
                     {QStringLiteral("error"), error}};
}

QVariantMap device(const QString& address) {
  return QVariantMap{{QStringLiteral("address"), address},
                     {QStringLiteral("name"), QStringLiteral("Some device")},
                     {QStringLiteral("paired"), false}};
}

}  // namespace

class BluetoothAdapterResultsTest : public QObject {
  Q_OBJECT

 private:
  // Connects the adapter to a speaker, so the tests can start from a connected state.
  static void connectSpeaker(RecordingCoreClient& client) {
    emit client.bluetoothEventReceived(QStringLiteral("bluetooth/connect/result"),
                                       connectResult(true, kSpeaker));
  }

  static QList<RecordingCoreClient::Published> publishedTo(const RecordingCoreClient& client,
                                                           const QString& topic) {
    QList<RecordingCoreClient::Published> matches;
    for (const auto& message : client.published) {
      if (message.topic == topic) {
        matches.append(message);
      }
    }
    return matches;
  }

 private slots:
  void connectFailureLeavesNoDeviceAndReportsError() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);

    emit client.bluetoothEventReceived(QStringLiteral("bluetooth/connect/result"),
                                       connectResult(false, kSpeaker, QStringLiteral("Refused")));

    QVERIFY(!adapter.hasConnectedAudioDevice());
    QCOMPARE(adapter.lastError(), QStringLiteral("Refused"));
  }

  void connectSuccessSetsTheConnectedDevice() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);

    connectSpeaker(client);

    QVERIFY(adapter.hasConnectedAudioDevice());
    QCOMPARE(adapter.connectedAudioAddress(), kSpeaker);
    QCOMPARE(adapter.connectedAudioName(), QStringLiteral("Car Speaker"));
  }

  void disconnectFailureKeepsTheDeviceConnected() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);
    connectSpeaker(client);

    emit client.bluetoothEventReceived(QStringLiteral("bluetooth/disconnect/result"),
                                       disconnectResult(false, kSpeaker,
                                                        QStringLiteral("Busy")));

    QVERIFY(adapter.hasConnectedAudioDevice());
    QCOMPARE(adapter.connectedAudioAddress(), kSpeaker);
    QCOMPARE(adapter.lastError(), QStringLiteral("Busy"));
  }

  void disconnectSuccessClearsTheDeviceAndSignalsOnce() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);
    connectSpeaker(client);
    QSignalSpy disconnected(&adapter, &BluetoothAdapter::audioDisconnected);

    emit client.bluetoothEventReceived(QStringLiteral("bluetooth/disconnect/result"),
                                       disconnectResult(true, kSpeaker));

    QVERIFY(!adapter.hasConnectedAudioDevice());
    QCOMPARE(disconnected.count(), 1);
  }

  void disconnectOfAnotherDeviceKeepsTheSpeaker() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);
    connectSpeaker(client);
    QSignalSpy disconnected(&adapter, &BluetoothAdapter::audioDisconnected);

    emit client.bluetoothEventReceived(QStringLiteral("bluetooth/disconnect/result"),
                                       disconnectResult(true, kOther));

    QVERIFY(adapter.hasConnectedAudioDevice());
    QCOMPARE(disconnected.count(), 0);
  }

  void disconnectWithNothingConnectedSendsNothing() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);

    adapter.disconnectAudioDevice();

    QVERIFY(client.published.isEmpty());
    QCOMPARE(adapter.statusMessage(), QStringLiteral("No audio device connected"));
  }

  void disconnectSendsTheConnectedAddress() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);
    connectSpeaker(client);
    client.published.clear();

    adapter.disconnectAudioDevice();

    const auto sent = publishedTo(client, QStringLiteral("bluetooth/disconnect"));
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent.first().payload.value(QStringLiteral("address")).toString(), kSpeaker);
  }

  void refreshListsDevicesWithoutStartingAScan() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);

    adapter.refreshDevices();

    QCOMPARE(publishedTo(client, QStringLiteral("bluetooth/devices/request")).size(), 1);
    QVERIFY(publishedTo(client, QStringLiteral("bluetooth/scan/request")).isEmpty());
  }

  void failedScanIsReportedAndNotShownAsScanning() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);
    QSignalSpy discovering(&adapter, &BluetoothAdapter::discoveringChanged);

    emit client.bluetoothEventReceived(
        QStringLiteral("bluetooth/scan/result"),
        scanResult(false, false, QVariantList(), QStringLiteral("No adapter")));

    QVERIFY(!adapter.isDiscovering());
    QCOMPARE(discovering.count(), 0);
    QCOMPARE(adapter.lastError(), QStringLiteral("No adapter"));
  }

  void scanStateFollowsCore() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);

    emit client.bluetoothEventReceived(QStringLiteral("bluetooth/scan/result"),
                                       scanResult(true, true, QVariantList()));
    QVERIFY(adapter.isDiscovering());

    emit client.bluetoothEventReceived(
        QStringLiteral("bluetooth/scan/stopped"),
        QVariantMap{{QStringLiteral("success"), true}, {QStringLiteral("discovering"), false}});
    QVERIFY(!adapter.isDiscovering());
  }

  void emptyListClearsPreviouslyFoundDevices() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);
    emit client.bluetoothEventReceived(
        QStringLiteral("bluetooth/scan/result"),
        scanResult(true, true, QVariantList{device(kOther)}));
    QCOMPARE(adapter.getDiscoveredAudioDevices().size(), 1);

    emit client.bluetoothEventReceived(QStringLiteral("bluetooth/scan/result"),
                                       scanResult(true, true, QVariantList()));

    QVERIFY(adapter.getDiscoveredAudioDevices().isEmpty());
  }

  void resultWithoutAddressIsNotReportedAsFound() {
    RecordingCoreClient client;
    BluetoothAdapter adapter(&client);
    QSignalSpy found(&adapter, &BluetoothAdapter::deviceDiscovered);

    emit client.bluetoothEventReceived(QStringLiteral("bluetooth/scan/result"),
                                       QVariantMap{{QStringLiteral("success"), true}});

    QCOMPARE(found.count(), 0);
  }
};

QTEST_MAIN(BluetoothAdapterResultsTest)
#include "test_bluetooth_adapter_results.moc"
