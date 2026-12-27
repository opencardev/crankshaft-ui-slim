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

#include "CoreClient.h"
#include "ObdAdapter.h"

namespace {

// Records what the adapter publishes to core, and lets a test deliver obd/* events from core.
class RecordingCoreClient : public CoreClient {
 public:
  using CoreClient::CoreClient;

  struct Published {
    QString topic;
    QJsonObject payload;
  };
  QList<Published> published;

  auto publish(const QString& topic, const QJsonObject& payload) -> void override {
    published.append({topic, payload});
  }

  void deliver(const QString& topic, const QVariantMap& payload) {
    emit obdEventReceived(topic, payload);
  }
};

}  // namespace

class ObdAdapterTest : public QObject {
  Q_OBJECT

 private slots:
  void statusTextForEachState();
  void reasonTextMapsKnownCodes();
  void readingsShowDashesUntilCoreSendsThem();
  void speedAndVoltageAreFormatted();
  void otherPidsAreIgnored();
  void staleStateGreysReadingsAndShowsText();
  void adapterTextNamesFamilyAndTransport();
  void storedReadPublishesRequestAndShowsCodes();
  void emptyReadShowsEmptyText();
  void readWithReasonShowsReasonText();
  void secondRequestWhileBusyIsNotSent();
  void unknownKindIsNotPublished();
};

void ObdAdapterTest::statusTextForEachState() {
  QCOMPARE(ObdAdapter::statusTextFor(QString(), QString()),
           QStringLiteral("Waiting for OBD status..."));
  QCOMPARE(ObdAdapter::statusTextFor(QStringLiteral("disabled"), QString()),
           QStringLiteral("OBD is off. Enable it in the core configuration."));
  QCOMPARE(ObdAdapter::statusTextFor(QStringLiteral("stopped"), QString()),
           QStringLiteral("OBD is not running."));
  QCOMPARE(ObdAdapter::statusTextFor(QStringLiteral("connecting"), QString()),
           QStringLiteral("Connecting to the adapter..."));
  QCOMPARE(ObdAdapter::statusTextFor(QStringLiteral("connected"), QString()),
           QStringLiteral("Connected"));
  QCOMPARE(ObdAdapter::statusTextFor(QStringLiteral("reconnecting"), QStringLiteral("no_reply")),
           QStringLiteral("Reconnecting..."));
  QCOMPARE(ObdAdapter::statusTextFor(QStringLiteral("stale"), QStringLiteral("no_fresh_reading")),
           QStringLiteral("Values may be out of date"));
  QCOMPARE(ObdAdapter::statusTextFor(QStringLiteral("error"),
                                     QStringLiteral("transport_open_failed")),
           QStringLiteral("Could not open the adapter connection."));
  QCOMPARE(ObdAdapter::statusTextFor(QStringLiteral("someday"), QString()),
           QStringLiteral("OBD state: someday"));
}

void ObdAdapterTest::reasonTextMapsKnownCodes() {
  QCOMPARE(ObdAdapter::reasonText(QString()), QStringLiteral("OBD error."));
  QCOMPARE(ObdAdapter::reasonText(QStringLiteral("no_reply")),
           QStringLiteral("The adapter is not answering."));
  QCOMPARE(ObdAdapter::reasonText(QStringLiteral("not_paired")),
           QStringLiteral("Pair the adapter first. Hold its button to open pairing, then pair."));
  QCOMPARE(ObdAdapter::reasonText(QStringLiteral("mystery")),
           QStringLiteral("OBD error: mystery"));
}

void ObdAdapterTest::readingsShowDashesUntilCoreSendsThem() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);

  QCOMPARE(adapter.speedText(), QStringLiteral("--"));
  QCOMPARE(adapter.voltageText(), QStringLiteral("--"));
  QVERIFY(!adapter.readingsStale());
}

void ObdAdapterTest::speedAndVoltageAreFormatted() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);
  QSignalSpy readings(&adapter, &ObdAdapter::readingsChanged);

  client.deliver(QStringLiteral("obd/pid"),
                 {{QStringLiteral("pid"), 0x0D},
                  {QStringLiteral("value"), 52.4},
                  {QStringLiteral("unit"), QStringLiteral("km/h")}});
  client.deliver(QStringLiteral("obd/pid"),
                 {{QStringLiteral("pid"), 0x42},
                  {QStringLiteral("value"), 14.06},
                  {QStringLiteral("unit"), QStringLiteral("V")}});

  QCOMPARE(adapter.speedText(), QStringLiteral("52 km/h"));
  QCOMPARE(adapter.voltageText(), QStringLiteral("14.1 V"));
  QCOMPARE(readings.count(), 2);
}

void ObdAdapterTest::otherPidsAreIgnored() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);
  QSignalSpy readings(&adapter, &ObdAdapter::readingsChanged);

  client.deliver(QStringLiteral("obd/pid"),
                 {{QStringLiteral("pid"), 0x05}, {QStringLiteral("value"), 90.0}});

  QCOMPARE(adapter.speedText(), QStringLiteral("--"));
  QCOMPARE(readings.count(), 0);
}

void ObdAdapterTest::staleStateGreysReadingsAndShowsText() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);

  client.deliver(QStringLiteral("obd/state"),
                 {{QStringLiteral("state"), QStringLiteral("stale")},
                  {QStringLiteral("reason"), QStringLiteral("no_fresh_reading")}});
  QVERIFY(adapter.readingsStale());
  QCOMPARE(adapter.statusText(), QStringLiteral("Values may be out of date"));

  client.deliver(QStringLiteral("obd/state"),
                 {{QStringLiteral("state"), QStringLiteral("connected")}});
  QVERIFY(!adapter.readingsStale());
  QCOMPARE(adapter.statusText(), QStringLiteral("Connected"));
}

void ObdAdapterTest::adapterTextNamesFamilyAndTransport() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);

  client.deliver(QStringLiteral("obd/state"),
                 {{QStringLiteral("state"), QStringLiteral("connected")},
                  {QStringLiteral("adapter"), QStringLiteral("elm327")},
                  {QStringLiteral("transport"), QStringLiteral("usb")}});

  QCOMPARE(adapter.adapterText(), QStringLiteral("ELM327 · USB"));
}

void ObdAdapterTest::storedReadPublishesRequestAndShowsCodes() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);

  adapter.requestDtcs(QStringLiteral("stored"));
  QCOMPARE(client.published.size(), 1);
  QCOMPARE(client.published.first().topic, QStringLiteral("obd/dtc/request"));
  QCOMPARE(client.published.first().payload.value(QStringLiteral("kind")).toString(),
           QStringLiteral("stored"));
  QVERIFY(adapter.storedBusy());

  client.deliver(QStringLiteral("obd/dtc/result"),
                 {{QStringLiteral("kind"), QStringLiteral("stored")},
                  {QStringLiteral("codes"), QStringList{QStringLiteral("P0133"),
                                                        QStringLiteral("P0420")}},
                  {QStringLiteral("reason"), QString()}});

  QVERIFY(!adapter.storedBusy());
  QCOMPARE(adapter.storedCodes(), (QStringList{QStringLiteral("P0133"), QStringLiteral("P0420")}));
  QCOMPARE(adapter.storedMessage(), QString());
}

void ObdAdapterTest::emptyReadShowsEmptyText() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);

  adapter.requestDtcs(QStringLiteral("pending"));
  client.deliver(QStringLiteral("obd/dtc/result"),
                 {{QStringLiteral("kind"), QStringLiteral("pending")},
                  {QStringLiteral("codes"), QStringList()},
                  {QStringLiteral("reason"), QString()}});

  QVERIFY(adapter.pendingCodes().isEmpty());
  QCOMPARE(adapter.pendingMessage(), QStringLiteral("No pending codes"));
}

void ObdAdapterTest::readWithReasonShowsReasonText() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);

  adapter.requestDtcs(QStringLiteral("stored"));
  client.deliver(QStringLiteral("obd/dtc/result"),
                 {{QStringLiteral("kind"), QStringLiteral("stored")},
                  {QStringLiteral("codes"), QStringList()},
                  {QStringLiteral("reason"), QStringLiteral("obd_not_running")}});

  QVERIFY(!adapter.storedBusy());
  QCOMPARE(adapter.storedMessage(),
           QStringLiteral("OBD is not running. Try again after it starts."));
}

void ObdAdapterTest::secondRequestWhileBusyIsNotSent() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);

  adapter.requestDtcs(QStringLiteral("stored"));
  adapter.requestDtcs(QStringLiteral("stored"));

  QCOMPARE(client.published.size(), 1);
}

void ObdAdapterTest::unknownKindIsNotPublished() {
  RecordingCoreClient client;
  ObdAdapter adapter(&client);

  adapter.requestDtcs(QStringLiteral("clear"));

  QVERIFY(client.published.isEmpty());
  QVERIFY(!adapter.storedBusy());
  QVERIFY(!adapter.pendingBusy());
}

QTEST_MAIN(ObdAdapterTest)
#include "test_obd_adapter.moc"
