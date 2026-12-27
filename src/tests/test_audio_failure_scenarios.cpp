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

#include "AudioBridge.h"
#include "CoreClient.h"
#include "RecordingCoreClient.h"
#include "ServiceProvider.h"

class AudioFailureScenariosTest : public QObject {
    Q_OBJECT

private:
    // Build an audio/state payload as core sends it.
    static QVariantMap audioState(bool available, bool backendAvailable = true,
                                  const QString& backend = QStringLiteral("PipeWire"),
                                  int volume = 50, bool muted = false, int balance = 0,
                                  bool duckingEnabled = true) {
        QVariantMap state;
        state[QStringLiteral("available")] = available;
        state[QStringLiteral("backend")] = backend;
        state[QStringLiteral("backend_available")] = backendAvailable;
        state[QStringLiteral("volume")] = volume;
        state[QStringLiteral("muted")] = muted;
        state[QStringLiteral("balance")] = balance;
        state[QStringLiteral("ducking_enabled")] = duckingEnabled;
        return state;
    }

    // Every message the bridge published on one topic, in order.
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
    void init() {
        auto& services = ServiceProvider::instance();
        QVERIFY(services.initialize());
    }

    void cleanup() { ServiceProvider::instance().shutdown(); }

    void testInvalidVolumeRejectedAndNotSent() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVERIFY(!bridge.setVolume(-1));
        QVERIFY(!bridge.setVolume(101));
        QVERIFY(client.published.isEmpty());
    }

    void testValidVolumeIsSentToCore() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVERIFY(bridge.setVolume(0));
        QVERIFY(bridge.setVolume(100));

        const auto sent = publishedTo(client, QStringLiteral("audio/volume/set"));
        QCOMPARE(sent.size(), 2);
        QCOMPARE(sent.at(0).payload.value(QStringLiteral("volume")).toInt(), 0);
        QCOMPARE(sent.at(1).payload.value(QStringLiteral("volume")).toInt(), 100);
    }

    void testInvalidBalanceRejectedAndNotSent() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVERIFY(!bridge.setBalance(-101));
        QVERIFY(!bridge.setBalance(101));
        QVERIFY(client.published.isEmpty());

        QVERIFY(bridge.setBalance(-100));
        const auto sent = publishedTo(client, QStringLiteral("audio/balance/set"));
        QCOMPARE(sent.size(), 1);
        QCOMPARE(sent.first().payload.value(QStringLiteral("balance")).toInt(), -100);
    }

    void testMuteAndDuckingArePublishedWithTheirKeys() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVERIFY(bridge.setMuted(true));
        QVERIFY(bridge.setDuckingEnabled(false));

        const auto mute = publishedTo(client, QStringLiteral("audio/mute/set"));
        QCOMPARE(mute.size(), 1);
        QCOMPARE(mute.first().payload.value(QStringLiteral("muted")).toBool(), true);

        const auto ducking = publishedTo(client, QStringLiteral("audio/ducking/set"));
        QCOMPARE(ducking.size(), 1);
        QCOMPARE(ducking.first().payload.value(QStringLiteral("enabled")).toBool(), false);
    }

    void testResetToDefaultsPublishesFactoryValues() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVERIFY(bridge.resetToDefaults());

        const auto volume = publishedTo(client, QStringLiteral("audio/volume/set"));
        QCOMPARE(volume.size(), 1);
        QCOMPARE(volume.first().payload.value(QStringLiteral("volume")).toInt(), 50);

        const auto mute = publishedTo(client, QStringLiteral("audio/mute/set"));
        QCOMPARE(mute.size(), 1);
        QCOMPARE(mute.first().payload.value(QStringLiteral("muted")).toBool(), false);

        const auto balance = publishedTo(client, QStringLiteral("audio/balance/set"));
        QCOMPARE(balance.size(), 1);
        QCOMPARE(balance.first().payload.value(QStringLiteral("balance")).toInt(), 0);

        const auto ducking = publishedTo(client, QStringLiteral("audio/ducking/set"));
        QCOMPARE(ducking.size(), 1);
        QCOMPARE(ducking.first().payload.value(QStringLiteral("enabled")).toBool(), true);
    }

    void testSetOutputDeviceSendsTheIdOrTheDefault() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVERIFY(bridge.setOutputDevice(QStringLiteral("bluez_output.AA_BB_CC_DD_EE_FF.1")));
        QVERIFY(bridge.setOutputDevice(QString()));

        const auto sent = publishedTo(client, QStringLiteral("audio/output/set"));
        QCOMPARE(sent.size(), 2);
        QCOMPARE(sent.at(0).payload.value(QStringLiteral("device")).toString(),
                 QStringLiteral("bluez_output.AA_BB_CC_DD_EE_FF.1"));
        // The empty id is the system default, and must be sent as an explicit empty value.
        QVERIFY(sent.at(1).payload.contains(QStringLiteral("device")));
        QVERIFY(sent.at(1).payload.value(QStringLiteral("device")).toString().isEmpty());
    }

    void testSetBluetoothAutoSelectSendsTheFlag() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVERIFY(bridge.setBluetoothAutoSelect(false));

        const auto sent = publishedTo(client, QStringLiteral("audio/bluetooth_auto_select/set"));
        QCOMPARE(sent.size(), 1);
        QCOMPARE(sent.first().payload.value(QStringLiteral("enabled")).toBool(), false);
    }

    void testServiceProviderBindsToItsCoreClient() {
        auto& services = ServiceProvider::instance();
        AudioBridge bridge(&services);
        QVERIFY(services.androidAutoService() != nullptr);

        emit services.androidAutoService()->audioStateReceived(
            audioState(true, true, QStringLiteral("PipeWire"), 30));

        QCOMPARE(bridge.volume(), 30);
    }

    void testUnavailableCoreReportsAudioUnavailable() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        emit client.audioStateReceived(audioState(false));

        QVERIFY(!bridge.isAudioAvailable());
        QCOMPARE(bridge.audioBackend(), QStringLiteral("None"));
    }

    void testAudioStateIsMirroredIntoProperties() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        emit client.audioStateReceived(
            audioState(true, true, QStringLiteral("PulseAudio"), 30, true, -20, false));

        QVERIFY(bridge.isAudioAvailable());
        QCOMPARE(bridge.audioBackend(), QStringLiteral("PulseAudio"));
        QCOMPARE(bridge.volume(), 30);
        QVERIFY(bridge.muted());
        QCOMPARE(bridge.balance(), -20);
        QVERIFY(!bridge.duckingEnabled());
    }

    void testAudioStateEmitsStateChangedOnce() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);
        QSignalSpy changes(&bridge, &AudioBridge::stateChanged);

        emit client.audioStateReceived(audioState(true, true, QStringLiteral("PipeWire"), 70));

        QCOMPARE(changes.count(), 1);
        QCOMPARE(bridge.volume(), 70);
    }

    void testOutputListIsMirroredFromCore() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVariantMap wired;
        wired[QStringLiteral("id")] = QStringLiteral("alsa_output.stereo-fallback");
        wired[QStringLiteral("name")] = QStringLiteral("Built-in Audio");
        wired[QStringLiteral("bluetooth")] = false;
        QVariantMap speaker;
        speaker[QStringLiteral("id")] = QStringLiteral("bluez_output.AA_BB_CC_DD_EE_FF.1");
        speaker[QStringLiteral("name")] = QStringLiteral("Car Speaker");
        speaker[QStringLiteral("bluetooth")] = true;

        QVariantMap state = audioState(true);
        state[QStringLiteral("outputs")] = QVariantList{wired, speaker};
        state[QStringLiteral("output")] = QStringLiteral("bluez_output.AA_BB_CC_DD_EE_FF.1");
        state[QStringLiteral("active_output")] = QStringLiteral("bluez_output.AA_BB_CC_DD_EE_FF.1");
        emit client.audioStateReceived(state);

        QCOMPARE(bridge.outputs().size(), 2);
        QCOMPARE(bridge.outputs().at(1).toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("Car Speaker"));
        QCOMPARE(bridge.selectedOutput(), QStringLiteral("bluez_output.AA_BB_CC_DD_EE_FF.1"));
        QCOMPARE(bridge.activeOutput(), QStringLiteral("bluez_output.AA_BB_CC_DD_EE_FF.1"));
    }

    void testOutputsWithoutAnIdAreDropped() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVariantMap nameless;
        nameless[QStringLiteral("name")] = QStringLiteral("No id");
        QVariantMap usable;
        usable[QStringLiteral("id")] = QStringLiteral("hdmi_output");
        usable[QStringLiteral("name")] = QStringLiteral("HDMI");

        QVariantMap state = audioState(true);
        state[QStringLiteral("outputs")] = QVariantList{nameless, usable};
        emit client.audioStateReceived(state);

        QCOMPARE(bridge.outputs().size(), 1);
        QCOMPARE(bridge.outputs().at(0).toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("hdmi_output"));
    }

    void testUnavailableCoreClearsOutputs() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        QVariantMap usable;
        usable[QStringLiteral("id")] = QStringLiteral("hdmi_output");
        QVariantMap state = audioState(true);
        state[QStringLiteral("outputs")] = QVariantList{usable};
        state[QStringLiteral("output")] = QStringLiteral("hdmi_output");
        emit client.audioStateReceived(state);
        QCOMPARE(bridge.outputs().size(), 1);

        emit client.audioStateReceived(audioState(false));

        QVERIFY(bridge.outputs().isEmpty());
        QVERIFY(bridge.selectedOutput().isEmpty());
        QVERIFY(bridge.activeOutput().isEmpty());
    }

    void testBluetoothAutoSelectIsMirroredFromCore() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);
        QVERIFY(bridge.bluetoothAutoSelect());  // on by default

        QVariantMap state = audioState(true);
        state[QStringLiteral("bluetooth_auto_select")] = false;
        emit client.audioStateReceived(state);
        QVERIFY(!bridge.bluetoothAutoSelect());

        // A state without the key keeps the last value rather than turning the switch on.
        emit client.audioStateReceived(audioState(true));
        QVERIFY(!bridge.bluetoothAutoSelect());
    }

    void testRefusedCommandSetsReasonAndResyncsControls() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);
        QSignalSpy errors(&bridge, &AudioBridge::commandErrorChanged);
        QSignalSpy changes(&bridge, &AudioBridge::stateChanged);

        emit client.audioCommandRejected(QVariantMap{
            {QStringLiteral("topic"), QStringLiteral("audio/output/set")},
            {QStringLiteral("reason"), QStringLiteral("output_not_found")}});

        QCOMPARE(bridge.commandError(), QStringLiteral("output_not_found"));
        QCOMPARE(errors.count(), 1);
        // The controls are resynced, since no audio/state follows a refusal.
        QCOMPARE(changes.count(), 1);
    }

    void testRefusedCommandWithoutReasonReportsUnknown() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);

        emit client.audioCommandRejected(QVariantMap{{QStringLiteral("topic"), QStringLiteral("audio/x")}});

        QCOMPARE(bridge.commandError(), QStringLiteral("unknown"));
    }

    void testCommandErrorClearsWhenCoreReportsState() {
        RecordingCoreClient client;
        AudioBridge bridge(&client);
        emit client.audioCommandRejected(QVariantMap{
            {QStringLiteral("topic"), QStringLiteral("audio/output/set")},
            {QStringLiteral("reason"), QStringLiteral("output_unavailable")}});
        QSignalSpy errors(&bridge, &AudioBridge::commandErrorChanged);

        emit client.audioStateReceived(audioState(true));

        QVERIFY(bridge.commandError().isEmpty());
        QCOMPARE(errors.count(), 1);
    }
};

QTEST_MAIN(AudioFailureScenariosTest)
#include "test_audio_failure_scenarios.moc"
