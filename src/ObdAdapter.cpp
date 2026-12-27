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

#include "ObdAdapter.h"

#include <QHash>
#include <QJsonObject>
#include <QtGlobal>

#include "CoreClient.h"
#include "Logger.h"

namespace {

// Mode 01 PIDs that core publishes on obd/pid.
constexpr int kSpeedPid = 0x0D;
constexpr int kVoltagePid = 0x42;

// A trouble-code read with no answer from core is given up after this long. Core does not send
// its own timeout.
constexpr int kDtcTimeoutMs = 15000;

const QString kNoReplyText = QStringLiteral("No reply from the adapter");

}  // namespace

ObdAdapter::ObdAdapter(CoreClient* coreClient, QObject* parent)
    : QObject(parent), m_coreClient(coreClient) {
    m_stored.emptyText = QStringLiteral("No stored codes");
    m_pending.emptyText = QStringLiteral("No pending codes");
    m_stored.timeout.setSingleShot(true);
    m_stored.timeout.setInterval(kDtcTimeoutMs);
    m_pending.timeout.setSingleShot(true);
    m_pending.timeout.setInterval(kDtcTimeoutMs);
    connect(&m_stored.timeout, &QTimer::timeout, this, [this] { giveUpDtcRead(m_stored); });
    connect(&m_pending.timeout, &QTimer::timeout, this, [this] { giveUpDtcRead(m_pending); });

    if (m_coreClient) {
        connect(m_coreClient, &CoreClient::obdEventReceived, this, &ObdAdapter::onObdEvent);
    }
    Logger::instance().debugContext("ObdAdapter", "Created (core WebSocket mode)");
}

ObdAdapter::~ObdAdapter() {
    Logger::instance().debugContext("ObdAdapter", "Destroyed");
}

auto ObdAdapter::statusTextFor(const QString& state, const QString& reason) -> QString {
    if (state.isEmpty()) {
        return QStringLiteral("Waiting for OBD status...");
    }
    if (state == QLatin1String("disabled")) {
        return QStringLiteral("OBD is off. Enable it in the core configuration.");
    }
    if (state == QLatin1String("stopped")) {
        return QStringLiteral("OBD is not running.");
    }
    if (state == QLatin1String("connecting")) {
        return QStringLiteral("Connecting to the adapter...");
    }
    if (state == QLatin1String("connected")) {
        return QStringLiteral("Connected");
    }
    if (state == QLatin1String("reconnecting")) {
        return QStringLiteral("Reconnecting...");
    }
    if (state == QLatin1String("stale")) {
        return QStringLiteral("Values may be out of date");
    }
    if (state == QLatin1String("error")) {
        return reasonText(reason);
    }
    return QStringLiteral("OBD state: %1").arg(state);
}

auto ObdAdapter::reasonText(const QString& reason) -> QString {
    static const QHash<QString, QString> texts = {
        {QStringLiteral("transport_open_failed"),
         QStringLiteral("Could not open the adapter connection.")},
        {QStringLiteral("adapter_init_failed"), QStringLiteral("The adapter did not accept setup.")},
        {QStringLiteral("reconnect_exhausted"), QStringLiteral("Could not reconnect to the adapter.")},
        {QStringLiteral("no_fresh_reading"), QStringLiteral("No recent readings from the adapter.")},
        {QStringLiteral("no_reply"), QStringLiteral("The adapter is not answering.")},
        {QStringLiteral("obd_disabled"), QStringLiteral("OBD is off.")},
        {QStringLiteral("obd_not_running"),
         QStringLiteral("OBD is not running. Try again after it starts.")},
        {QStringLiteral("invalid_kind"), QStringLiteral("Internal error: unknown code type.")},
        // Core logs these from the BLE transport but does not publish them yet, so they show only
        // once core carries the transport reason into obd/state.
        {QStringLiteral("not_paired"),
         QStringLiteral("Pair the adapter first. Hold its button to open pairing, then pair.")},
        {QStringLiteral("device_not_found"),
         QStringLiteral("The adapter was not found. Check its address in the settings.")},
        {QStringLiteral("connect_failed"),
         QStringLiteral("Could not talk to the adapter. Pair it again if this continues.")},
        {QStringLiteral("services_not_resolved"),
         QStringLiteral("Could not talk to the adapter. Pair it again if this continues.")},
        {QStringLiteral("gatt_not_found"),
         QStringLiteral("Could not talk to the adapter. Pair it again if this continues.")},
        {QStringLiteral("notify_failed"),
         QStringLiteral("Could not talk to the adapter. Pair it again if this continues.")},
    };

    if (reason.isEmpty()) {
        return QStringLiteral("OBD error.");
    }
    const auto it = texts.constFind(reason);
    if (it != texts.cend()) {
        return *it;
    }
    return QStringLiteral("OBD error: %1").arg(reason);
}

auto ObdAdapter::statusText() const -> QString {
    return statusTextFor(m_state, m_reason);
}

auto ObdAdapter::adapterText() const -> QString {
    if (m_adapter.isEmpty()) {
        return {};
    }
    if (m_transport.isEmpty()) {
        return m_adapter.toUpper();
    }
    return QStringLiteral("%1 · %2").arg(m_adapter.toUpper(), m_transport.toUpper());
}

auto ObdAdapter::readingsStale() const -> bool {
    return m_state == QLatin1String("stale");
}

auto ObdAdapter::speedText() const -> QString {
    return m_hasSpeed ? QStringLiteral("%1 km/h").arg(qRound(m_speed)) : QStringLiteral("--");
}

auto ObdAdapter::voltageText() const -> QString {
    return m_hasVoltage ? QStringLiteral("%1 V").arg(m_voltage, 0, 'f', 1) : QStringLiteral("--");
}

auto ObdAdapter::storedCodes() const -> QStringList {
    return m_stored.codes;
}

auto ObdAdapter::pendingCodes() const -> QStringList {
    return m_pending.codes;
}

auto ObdAdapter::storedMessage() const -> QString {
    return m_stored.message;
}

auto ObdAdapter::pendingMessage() const -> QString {
    return m_pending.message;
}

auto ObdAdapter::storedBusy() const -> bool {
    return m_stored.busy;
}

auto ObdAdapter::pendingBusy() const -> bool {
    return m_pending.busy;
}

void ObdAdapter::requestDtcs(const QString& kind) {
    DtcRead* read = dtcRead(kind);
    if (!read || read->busy) {
        return;
    }
    read->busy = true;
    read->message.clear();
    read->timeout.start();
    publishRequest(kind);
    emit dtcChanged();
}

void ObdAdapter::onObdEvent(const QString& topic, const QVariantMap& payload) {
    if (topic == QLatin1String("obd/state")) {
        m_state = payload.value(QStringLiteral("state")).toString();
        m_reason = payload.value(QStringLiteral("reason")).toString();
        m_adapter = payload.value(QStringLiteral("adapter")).toString();
        m_transport = payload.value(QStringLiteral("transport")).toString();
        emit statusChanged();
    } else if (topic == QLatin1String("obd/pid")) {
        const int pid = payload.value(QStringLiteral("pid")).toInt();
        const double value = payload.value(QStringLiteral("value")).toDouble();
        if (pid == kSpeedPid) {
            m_speed = value;
            m_hasSpeed = true;
        } else if (pid == kVoltagePid) {
            m_voltage = value;
            m_hasVoltage = true;
        } else {
            return;
        }
        emit readingsChanged();
    } else if (topic == QLatin1String("obd/dtc/result")) {
        DtcRead* read = dtcRead(payload.value(QStringLiteral("kind")).toString());
        if (!read) {
            return;
        }
        const QString reason = payload.value(QStringLiteral("reason")).toString();
        read->codes = payload.value(QStringLiteral("codes")).toStringList();
        if (!reason.isEmpty()) {
            read->message = reasonText(reason);
        } else {
            read->message = read->codes.isEmpty() ? read->emptyText : QString();
        }
        read->timeout.stop();
        read->busy = false;
        emit dtcChanged();
    }
}

auto ObdAdapter::dtcRead(const QString& kind) -> DtcRead* {
    if (kind == QLatin1String("stored")) {
        return &m_stored;
    }
    if (kind == QLatin1String("pending")) {
        return &m_pending;
    }
    return nullptr;
}

void ObdAdapter::giveUpDtcRead(DtcRead& read) {
    read.busy = false;
    read.message = kNoReplyText;
    emit dtcChanged();
}

void ObdAdapter::publishRequest(const QString& kind) {
    if (!m_coreClient) {
        return;
    }
    QJsonObject payload;
    payload[QStringLiteral("kind")] = kind;
    m_coreClient->publish(QStringLiteral("obd/dtc/request"), payload);
}
