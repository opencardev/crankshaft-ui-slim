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

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class CoreClient;

/**
 * @brief OBD status for the QML settings screen. Presentation state only.
 *
 * Core owns the OBD session. This class turns core's obd/* events into the status, readings and
 * trouble-code properties the screen shows, and sends obd/dtc/request. Reason codes are mapped to
 * text here, so QML never interprets them.
 */
class ObdAdapter : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString adapterText READ adapterText NOTIFY statusChanged)
    Q_PROPERTY(bool readingsStale READ readingsStale NOTIFY statusChanged)
    Q_PROPERTY(QString speedText READ speedText NOTIFY readingsChanged)
    Q_PROPERTY(QString voltageText READ voltageText NOTIFY readingsChanged)
    Q_PROPERTY(QStringList storedCodes READ storedCodes NOTIFY dtcChanged)
    Q_PROPERTY(QStringList pendingCodes READ pendingCodes NOTIFY dtcChanged)
    Q_PROPERTY(QString storedMessage READ storedMessage NOTIFY dtcChanged)
    Q_PROPERTY(QString pendingMessage READ pendingMessage NOTIFY dtcChanged)
    Q_PROPERTY(bool storedBusy READ storedBusy NOTIFY dtcChanged)
    Q_PROPERTY(bool pendingBusy READ pendingBusy NOTIFY dtcChanged)

public:
    explicit ObdAdapter(CoreClient* coreClient, QObject* parent = nullptr);
    ~ObdAdapter() override;

    /// Screen text for a core state. The reason is the one core sent with that state.
    [[nodiscard]] static auto statusTextFor(const QString& state, const QString& reason) -> QString;
    /// Screen text for a reason code from core. Unknown codes show as "OBD error: <code>".
    [[nodiscard]] static auto reasonText(const QString& reason) -> QString;

    [[nodiscard]] auto statusText() const -> QString;
    [[nodiscard]] auto adapterText() const -> QString;
    [[nodiscard]] auto readingsStale() const -> bool;
    [[nodiscard]] auto speedText() const -> QString;
    [[nodiscard]] auto voltageText() const -> QString;
    [[nodiscard]] auto storedCodes() const -> QStringList;
    [[nodiscard]] auto pendingCodes() const -> QStringList;
    [[nodiscard]] auto storedMessage() const -> QString;
    [[nodiscard]] auto pendingMessage() const -> QString;
    [[nodiscard]] auto storedBusy() const -> bool;
    [[nodiscard]] auto pendingBusy() const -> bool;

public slots:
    /// Asks core to read trouble codes. kind is "stored" or "pending". Does nothing if a read of
    /// that kind is already waiting for an answer.
    Q_INVOKABLE void requestDtcs(const QString& kind);

private slots:
    void onObdEvent(const QString& topic, const QVariantMap& payload);

signals:
    void statusChanged();
    void readingsChanged();
    void dtcChanged();

private:
    // One trouble-code read, shown in its own section of the screen.
    struct DtcRead {
        QStringList codes;
        QString message;
        QString emptyText;
        bool busy = false;
        QTimer timeout;
    };

    auto dtcRead(const QString& kind) -> DtcRead*;
    void giveUpDtcRead(DtcRead& read);
    void publishRequest(const QString& kind);

    CoreClient* m_coreClient;
    QString m_state;
    QString m_reason;
    QString m_adapter;
    QString m_transport;
    double m_speed = 0.0;
    bool m_hasSpeed = false;
    double m_voltage = 0.0;
    bool m_hasVoltage = false;
    DtcRead m_stored;
    DtcRead m_pending;
};
