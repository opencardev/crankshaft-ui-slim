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

#include "CoreClient.h"

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QCoreApplication>
#include <QUrl>
#include <QTimer>
#include <QThread>

#include "Logger.h"

namespace {
auto socketStateToString(QAbstractSocket::SocketState state) -> QString {
    switch (state) {
        case QAbstractSocket::UnconnectedState:
            return QStringLiteral("Unconnected");
        case QAbstractSocket::HostLookupState:
            return QStringLiteral("HostLookup");
        case QAbstractSocket::ConnectingState:
            return QStringLiteral("Connecting");
        case QAbstractSocket::ConnectedState:
            return QStringLiteral("Connected");
        case QAbstractSocket::BoundState:
            return QStringLiteral("Bound");
        case QAbstractSocket::ClosingState:
            return QStringLiteral("Closing");
        case QAbstractSocket::ListeningState:
            return QStringLiteral("Listening");
        default:
            return QStringLiteral("Unknown");
    }
}
}

CoreClient::CoreClient(QObject* parent)
        : QObject(parent),
            m_primaryCoreUrl(m_coreUrl),
            m_connectTimeoutTimer(new QTimer(this)),
            m_transientDisconnectHoldTimer(new QTimer(this)) {
    const QString runtimeVersion = QCoreApplication::applicationVersion().trimmed();
    if (!runtimeVersion.isEmpty()) {
        m_clientVersion = runtimeVersion;
    }

    m_transientDisconnectHoldTimer->setSingleShot(true);
    connect(m_transientDisconnectHoldTimer, &QTimer::timeout, this, [this]() {
        m_transientDisconnectHoldActive = false;
        if (m_shutdownRequested ||
            (m_webSocket && m_webSocket->state() == QAbstractSocket::ConnectedState)) {
            return;
        }

        clearProjectionState(/*emitSignals=*/true, /*clearTransportMode=*/true);
    });
}

CoreClient::~CoreClient() {
    if (m_webSocket) {
        m_webSocket->close();
    }
}

auto CoreClient::initialize() -> bool {
    Logger::instance().infoContext("CoreClient", "Initialising WebSocket core client");
    m_shutdownRequested = false;
    m_reconnectScheduled = false;
    m_hasConnected = false;
    m_reconnectAttempt = 0;

    m_connectTimeoutTimer->setSingleShot(true);
    connect(m_connectTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (m_shutdownRequested || (m_webSocket && m_webSocket->state() == QAbstractSocket::ConnectedState)) {
            return;
        }

        m_isConnecting = false;

        Logger::instance().warningContext(
            "CoreClient",
            QString("Connection attempt timed out for %1 (attempt=%2, candidate=%3/%4, socketState=%5, reconnectScheduled=%6)")
                .arg(m_connectionCandidates.value(m_currentCandidateIndex, m_coreUrl))
                .arg(m_connectionAttempt)
                .arg(m_currentCandidateIndex + 1)
                .arg(m_connectionCandidates.size())
                .arg(socketStateToString(m_webSocket ? m_webSocket->state() : QAbstractSocket::UnconnectedState))
                .arg(m_reconnectScheduled ? QStringLiteral("true") : QStringLiteral("false")));

        if (!m_reconnectScheduled) {
            m_reconnectScheduled = true;
            const int reconnectDelayMs = nextReconnectDelayMs();
            Logger::instance().infoContext(
                "CoreClient",
                QString("Scheduling reconnect after timeout in %1ms (candidate=%2/%3, reconnectAttempt=%4)")
                    .arg(reconnectDelayMs)
                    .arg(m_currentCandidateIndex + 1)
                    .arg(m_connectionCandidates.size())
                    .arg(m_reconnectAttempt));
            QTimer::singleShot(reconnectDelayMs, this, &CoreClient::connectToCore);
        }
    });

    buildConnectionCandidates();
    setState(ConnectionState::Disconnected);
    connectToCore();
    return true;
}

auto CoreClient::shutdown() -> void {
    m_shutdownRequested = true;
    m_reconnectScheduled = false;
    m_reconnectAttempt = 0;
    m_transientDisconnectHoldActive = false;
    if (m_transientDisconnectHoldTimer) {
        m_transientDisconnectHoldTimer->stop();
    }
    if (m_connectTimeoutTimer) {
        m_connectTimeoutTimer->stop();
    }
    setState(ConnectionState::Disconnected);
    if (m_webSocket) {
        m_webSocket->close();
    }
    emit connectedDeviceChanged(QString());
    clearProjectionState(/*emitSignals=*/true, /*clearTransportMode=*/true);
    Logger::instance().infoContext("CoreClient", "Shutdown WebSocket core client");
}

auto CoreClient::connectToCore() -> void {
    if (m_shutdownRequested) {
        return;
    }

    m_reconnectScheduled = false;

    if (!m_hasConnected && m_connectionAttempt > 0) {
        advanceCandidate();
    }

    if (m_isConnecting || m_state == ConnectionState::Connecting) {
        Logger::instance().debugContext(
            "CoreClient",
            QString("Already connecting to core (state=%1, isConnecting=%2, socketState=%3)")
                .arg(static_cast<int>(m_state))
                .arg(m_isConnecting ? QStringLiteral("true") : QStringLiteral("false"))
                .arg(socketStateToString(m_webSocket ? m_webSocket->state() : QAbstractSocket::UnconnectedState)));
        return;
    }

    if (!m_webSocket) {
        m_webSocket = std::make_unique<QWebSocket>();

        connect(m_webSocket.get(), &QWebSocket::connected, this, &CoreClient::onWebSocketConnected);
        connect(m_webSocket.get(), &QWebSocket::disconnected, this,
                &CoreClient::onWebSocketDisconnected);
        // QWebSocket::errorOccurred was introduced in Qt 6.5. On older Qt 6 builds the
        // equivalent signal is the inherited QAbstractSocket::error, which requires an
        // explicit QOverload cast because it is an overloaded function.
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        connect(m_webSocket.get(), &QWebSocket::errorOccurred,
                this, &CoreClient::onWebSocketError);
#else
        connect(m_webSocket.get(), QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::error),
                this, &CoreClient::onWebSocketError);
#endif
        connect(m_webSocket.get(), &QWebSocket::textMessageReceived, this,
                &CoreClient::onWebSocketTextReceived);
    }

    openCurrentCandidate();
}

auto CoreClient::buildConnectionCandidates() -> void {
    m_connectionCandidates.clear();
    m_connectionCandidates.append(m_primaryCoreUrl);

    QUrl primaryUrl(m_primaryCoreUrl);
    if (primaryUrl.host().trimmed().toLower() == QStringLiteral("localhost")) {
        QUrl ipv4Url = primaryUrl;
        ipv4Url.setHost(QStringLiteral("127.0.0.1"));
        const QString ipv4 = ipv4Url.toString();
        if (ipv4 != m_primaryCoreUrl) {
            m_connectionCandidates.append(ipv4);
        }
    }

    m_currentCandidateIndex = 0;
}

auto CoreClient::openCurrentCandidate() -> void {
    if (m_connectionCandidates.isEmpty()) {
        buildConnectionCandidates();
    }

    const QString selectedUrl = m_connectionCandidates.value(m_currentCandidateIndex, m_coreUrl);
    m_coreUrl = selectedUrl;
    m_connectionAttempt++;
    m_isConnecting = true;

    Logger::instance().infoContext(
        "CoreClient",
        QString("Connecting to core WebSocket server at %1 (attempt=%2, candidate=%3/%4)")
            .arg(m_coreUrl)
            .arg(m_connectionAttempt)
            .arg(m_currentCandidateIndex + 1)
            .arg(m_connectionCandidates.size()));

    if (m_webSocket->state() != QAbstractSocket::UnconnectedState) {
        m_ignoreNextDisconnectFromAbort = true;
        Logger::instance().debugContext(
            "CoreClient",
            QString("Aborting existing socket before reconnect (state=%1)")
                .arg(socketStateToString(m_webSocket->state())));
        m_webSocket->abort();
    }
    m_webSocket->open(QUrl(m_coreUrl));
    if (m_connectTimeoutTimer) {
        m_connectTimeoutTimer->start(3000);
    }
}

auto CoreClient::advanceCandidate() -> void {
    if (m_connectionCandidates.size() <= 1) {
        return;
    }

    m_currentCandidateIndex = (m_currentCandidateIndex + 1) % m_connectionCandidates.size();
}

auto CoreClient::subscribeToTopics() -> void {
    if (!m_webSocket || m_webSocket->state() != QAbstractSocket::ConnectedState) {
        Logger::instance().warningContext("CoreClient", "Cannot subscribe: WebSocket not connected");
        return;
    }

    // Subscribe to Android Auto status events from core
    // The WebSocketServer broadcasts: android-auto/status/state-changed, connected, disconnected, error
    QJsonObject subscription;
    subscription["type"] = "subscribe";
    subscription["topic"] = "android-auto/status/*";

    QJsonDocument doc(subscription);
    m_webSocket->sendTextMessage(doc.toJson(QJsonDocument::Compact));

    QJsonObject mediaSubscription;
    mediaSubscription["type"] = "subscribe";
    mediaSubscription["topic"] = "android-auto/media/*";
    m_webSocket->sendTextMessage(QJsonDocument(mediaSubscription).toJson(QJsonDocument::Compact));

    QJsonObject webRtcSubscription;
    webRtcSubscription["type"] = "subscribe";
    webRtcSubscription["topic"] = "android-auto/webrtc/*";
    m_webSocket->sendTextMessage(QJsonDocument(webRtcSubscription).toJson(QJsonDocument::Compact));

    QJsonObject btSubscription;
    btSubscription["type"] = "subscribe";
    btSubscription["topic"] = "bluetooth/#";
    m_webSocket->sendTextMessage(QJsonDocument(btSubscription).toJson(QJsonDocument::Compact));

    // Core sends the current audio state on subscribe and after every audio/* change.
    // It also reports refused commands, so the settings can say why a change did not apply.
    for (const char* audioTopic : {"audio/state", "audio/command_rejected"}) {
        QJsonObject audioSubscription;
        audioSubscription["type"] = "subscribe";
        audioSubscription["topic"] = audioTopic;
        m_webSocket->sendTextMessage(QJsonDocument(audioSubscription).toJson(QJsonDocument::Compact));
    }

    QJsonObject obdSubscription;
    obdSubscription["type"] = "subscribe";
    obdSubscription["topic"] = "obd/#";
    m_webSocket->sendTextMessage(QJsonDocument(obdSubscription).toJson(QJsonDocument::Compact));

    Logger::instance().infoContext("CoreClient",
                                   "Subscribed to android-auto/status/*, android-auto/media/*, android-auto/webrtc/*, bluetooth/#, obd/#");
}

auto CoreClient::sendClientHello() -> void {
    if (!m_webSocket || m_webSocket->state() != QAbstractSocket::ConnectedState) {
        Logger::instance().warningContext("CoreClient", "Cannot send client hello: WebSocket not connected");
        return;
    }

    QJsonArray caps;
    for (const QString& capability : m_capabilities) {
        caps.append(capability);
    }

    QJsonObject payload;
    payload["client_kind"] = m_clientKind;
    payload["client_version"] = m_clientVersion;
    payload["client_protocol_version"] = m_clientProtocolVersion;
    payload["capabilities"] = caps;

    QJsonObject helloMessage;
    helloMessage["type"] = "client_hello";
    helloMessage["payload"] = payload;

    m_webSocket->sendTextMessage(QJsonDocument(helloMessage).toJson(QJsonDocument::Compact));
    m_clientHelloSent = true;

    Logger::instance().infoContext(
        "CoreClient",
        QString("Sent client hello (kind=%1 version=%2 protocol=%3 capabilities=%4)")
            .arg(m_clientKind)
            .arg(m_clientVersion)
            .arg(m_clientProtocolVersion)
            .arg(QStringList(m_capabilities.values()).join(",")));
}

auto CoreClient::publish(const QString& topic, const QJsonObject& payload) -> void {
    if (!m_webSocket || m_webSocket->state() != QAbstractSocket::ConnectedState) {
        Logger::instance().warningContext("CoreClient",
            QString("Cannot publish %1: WebSocket not connected").arg(topic));
        return;
    }
    QJsonObject msg;
    msg["type"] = "publish";
    msg["topic"] = topic;
    msg["payload"] = payload;
    m_webSocket->sendTextMessage(QJsonDocument(msg).toJson(QJsonDocument::Compact));
}

auto CoreClient::startSearching() -> void {
    setState(ConnectionState::Searching);

    if (m_webSocket && m_webSocket->state() == QAbstractSocket::ConnectedState) {
        QJsonObject launchMessage;
        launchMessage["type"] = "publish";
        launchMessage["topic"] = "android-auto/launch";
        launchMessage["payload"] = QJsonObject();
        m_webSocket->sendTextMessage(QJsonDocument(launchMessage).toJson(QJsonDocument::Compact));
    }

    Logger::instance().infoContext("CoreClient", "Starting device search");
}

auto CoreClient::stopSearching() -> void {
    if (m_state == ConnectionState::Searching) {
        setState(ConnectionState::Disconnected);
    }
}

auto CoreClient::connectToDevice(const QString& deviceId) -> void {
    if (deviceId.isEmpty()) {
        setState(ConnectionState::Error);
        emit connectionError(QStringLiteral("Device ID is required"));
        return;
    }

    if (!m_webSocket || m_webSocket->state() != QAbstractSocket::ConnectedState) {
        setState(ConnectionState::Error);
        emit connectionError(QStringLiteral("Not connected to core"));
        return;
    }

    setState(ConnectionState::Connecting);
    Logger::instance().infoContext(
        "CoreClient",
        QString("Connect requested for device %1; waiting for core Android Auto state events")
            .arg(deviceId));
}

auto CoreClient::disconnect() -> void {
    emit audioStateChanged(false);
    emit videoStateChanged(false);
    emit projectionReadyChanged(false);
    emit connectedDeviceChanged(QString());
    m_projectionReady = false;
    m_videoReady = false;
    m_audioReady = false;
    setState(ConnectionState::Disconnected);

    emit videoFrameReceived(QString(), 0, 0);
    if (m_webSocket && m_webSocket->state() == QAbstractSocket::ConnectedState) {
        QJsonObject disconnectMessage;
        disconnectMessage["type"] = "publish";
        disconnectMessage["topic"] = "android-auto/disconnect";
        disconnectMessage["payload"] = QJsonObject();
        m_webSocket->sendTextMessage(QJsonDocument(disconnectMessage).toJson(QJsonDocument::Compact));
    }
}

auto CoreClient::sendTouchEvent(const QString& eventType, const QVariantList& points) -> void {
    if (!m_webSocket || m_webSocket->state() != QAbstractSocket::ConnectedState) {
        Logger::instance().warningContext("CoreClient", "Cannot send touch event: not connected");
        return;
    }

    if (points.isEmpty()) {
        Logger::instance().warningContext("CoreClient", "Cannot send touch event: empty point list");
        return;
    }

    const QVariantMap firstPoint = points.first().toMap();
    if (firstPoint.isEmpty()) {
        Logger::instance().warningContext("CoreClient", "Cannot send touch event: first point is empty");
        return;
    }

    const double x = firstPoint.value("x").toDouble();
    const double y = firstPoint.value("y").toDouble();
    const int pointerId = firstPoint.value("id", 0).toInt();
    const double pressure = firstPoint.value("pressure", 1.0).toDouble();

    QJsonObject touchPayload;
    touchPayload["x"] = x;
    touchPayload["y"] = y;
    touchPayload["action"] = eventType;

    QJsonObject touchMessage;
    touchMessage["type"] = "publish";
    touchMessage["topic"] = "android-auto/touch";
    touchMessage["payload"] = touchPayload;

    const QByteArray wireMessage =
        QJsonDocument(touchMessage).toJson(QJsonDocument::Compact);

    ++m_touchEventSendCount;

    // Touch move events can arrive at 60+ Hz.  Logging every move synchronously
    // on the UI thread can starve Qt Quick input/rendering on low-power devices
    // such as Raspberry Pi 3.  Keep press/release/cancel at info level and make
    // move diagnostics debug-only and periodic.
    const bool logTouchEvent = eventType != QStringLiteral("move");
    if (logTouchEvent) {
        Logger::instance().infoContext(
            "CoreClient",
            QString("AA touch WS send #%1: event=%2 x=%3 y=%4 pointerId=%5 pressure=%6 "
                    "points=%7 bytes=%8")
                .arg(m_touchEventSendCount)
                .arg(eventType)
                .arg(x, 0, 'f', 2)
                .arg(y, 0, 'f', 2)
                .arg(pointerId)
                .arg(pressure, 0, 'f', 2)
                .arg(points.size())
                .arg(wireMessage.size()));
    } else if ((m_touchEventSendCount % 60) == 0) {
        Logger::instance().debugContext(
            "CoreClient",
            QString("AA touch move traffic: %1 sends").arg(m_touchEventSendCount));
    }

    m_webSocket->sendTextMessage(QString::fromUtf8(wireMessage));
}

auto CoreClient::sendKeyEvent(const QString& keyName, const QString& action, int keyCode) -> void {
    if (!m_webSocket || m_webSocket->state() != QAbstractSocket::ConnectedState) {
        Logger::instance().warningContext("CoreClient", "Cannot send key event: not connected");
        return;
    }

    const QString normalizedKey = keyName.trimmed().toUpper();
    if (normalizedKey.isEmpty() && keyCode < 0) {
        return;
    }

    QJsonObject keyPayload;
    if (!normalizedKey.isEmpty()) {
        keyPayload["key"] = normalizedKey;
    }
    if (!action.isEmpty()) {
        keyPayload["action"] = action;
    }
    if (keyCode >= 0) {
        keyPayload["key_code"] = keyCode;
    }

    QJsonObject keyMessage;
    keyMessage["type"] = "publish";
    keyMessage["topic"] = "android-auto/key";
    keyMessage["payload"] = keyPayload;
    m_webSocket->sendTextMessage(QJsonDocument(keyMessage).toJson(QJsonDocument::Compact));
}

auto CoreClient::setState(ConnectionState state) -> void {
    if (m_state == state) {
        return;
    }

    m_state = state;
    emit connectionStateChanged(static_cast<int>(m_state));
}

void CoreClient::onWebSocketConnected() {
    m_ignoreNextDisconnectFromAbort = false;
    Logger::instance().infoContext("CoreClient", "Connected to core WebSocket server");
    if (m_connectTimeoutTimer) {
        m_connectTimeoutTimer->stop();
    }
    m_isConnecting = false;
    m_hasConnected = true;
    m_reconnectScheduled = false;
    m_reconnectAttempt = 0;
    m_transientDisconnectHoldActive = false;
    if (m_transientDisconnectHoldTimer) {
        m_transientDisconnectHoldTimer->stop();
    }
    m_clientHelloSent = false;
    sendClientHello();
    subscribeToTopics();
}

void CoreClient::onWebSocketDisconnected() {
    if (m_ignoreNextDisconnectFromAbort) {
        m_ignoreNextDisconnectFromAbort = false;
        Logger::instance().debugContext(
            "CoreClient",
            "Ignoring disconnect emitted by local reconnect abort");
        return;
    }

    const QString socketState = socketStateToString(m_webSocket ? m_webSocket->state() : QAbstractSocket::UnconnectedState);
    const int closeCode = m_webSocket ? static_cast<int>(m_webSocket->closeCode()) : -1;
    const QString closeReason = m_webSocket ? m_webSocket->closeReason() : QStringLiteral("<no-socket>");
    const QString socketErrorString = m_webSocket ? m_webSocket->errorString() : QStringLiteral("<no-socket>");

    Logger::instance().warningContext(
        "CoreClient",
        QString("Disconnected from core WebSocket server (url=%1, attempt=%2, closeCode=%3, closeReason=%4, socketState=%5, qtError=%6)")
            .arg(m_coreUrl)
            .arg(m_connectionAttempt)
            .arg(closeCode)
            .arg(closeReason)
            .arg(socketState)
            .arg(socketErrorString));
    if (m_connectTimeoutTimer) {
        m_connectTimeoutTimer->stop();
    }
    m_isConnecting = false;
    m_transientDisconnectHoldActive = true;
    if (m_transientDisconnectHoldTimer) {
        m_transientDisconnectHoldTimer->start(m_transientDisconnectHoldMs);
    }

    if (!m_shutdownRequested && !m_reconnectScheduled) {
        m_reconnectScheduled = true;
        const int reconnectDelayMs = nextReconnectDelayMs();
        Logger::instance().infoContext(
            "CoreClient",
            QString("Scheduling reconnect after disconnect in %1ms (candidate=%2/%3, reconnectAttempt=%4)")
                .arg(reconnectDelayMs)
                .arg(m_currentCandidateIndex + 1)
                .arg(m_connectionCandidates.size())
                .arg(m_reconnectAttempt));
        QTimer::singleShot(reconnectDelayMs, this, &CoreClient::connectToCore);
    }
}

void CoreClient::onWebSocketError(QAbstractSocket::SocketError error) {
    m_ignoreNextDisconnectFromAbort = false;
    m_isConnecting = false;
    if (m_connectTimeoutTimer) {
        m_connectTimeoutTimer->stop();
    }
    m_transientDisconnectHoldActive = true;
    if (m_transientDisconnectHoldTimer) {
        m_transientDisconnectHoldTimer->start(m_transientDisconnectHoldMs);
    }

    QString errorMsg;
    switch (error) {
        case QAbstractSocket::ConnectionRefusedError:
            errorMsg = "Core server connection refused";
            break;
        case QAbstractSocket::RemoteHostClosedError:
            errorMsg = "Core server closed connection";
            break;
        case QAbstractSocket::HostNotFoundError:
            errorMsg = "Core server host not found";
            break;
        case QAbstractSocket::SocketTimeoutError:
            errorMsg = "Core server connection timeout";
            break;
        default:
            errorMsg = QString("WebSocket error: %1").arg(error);
    }

    const QString socketErrorString = m_webSocket ? m_webSocket->errorString() : QStringLiteral("<no-socket>");
    Logger::instance().warningContext(
        "CoreClient",
        QString("%1 (errorCode=%2, url=%3, attempt=%4, socketState=%5, qtError=%6)")
            .arg(errorMsg)
            .arg(static_cast<int>(error))
            .arg(m_coreUrl)
            .arg(m_connectionAttempt)
            .arg(socketStateToString(m_webSocket ? m_webSocket->state() : QAbstractSocket::UnconnectedState))
            .arg(socketErrorString));

    if (!m_shutdownRequested && !m_reconnectScheduled) {
        m_reconnectScheduled = true;
        const int reconnectDelayMs = nextReconnectDelayMs();
        Logger::instance().infoContext(
            "CoreClient",
            QString("Scheduling reconnect after socket error in %1ms (candidate=%2/%3, reconnectAttempt=%4)")
                .arg(reconnectDelayMs)
                .arg(m_currentCandidateIndex + 1)
                .arg(m_connectionCandidates.size())
                .arg(m_reconnectAttempt));
        QTimer::singleShot(reconnectDelayMs, this, &CoreClient::connectToCore);
    }
}

auto CoreClient::nextReconnectDelayMs() -> int {
    const int cappedAttempt = qBound(0, m_reconnectAttempt, 7);
    const int delayMs = qBound(500, 500 * (1 << cappedAttempt), 30000);
    m_reconnectAttempt = qMin(m_reconnectAttempt + 1, 8);

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (m_lastReconnectLogMs == 0 || (nowMs - m_lastReconnectLogMs) > 30000) {
        m_lastReconnectLogMs = nowMs;
    }

    return delayMs;
}

auto CoreClient::clearProjectionState(bool emitSignals, bool clearTransportMode) -> void {
    const bool projectionChanged = m_projectionReady;
    const bool videoChanged = m_videoReady;
    const bool audioChanged = m_audioReady;

    m_projectionReady = false;
    m_videoReady = false;
    m_audioReady = false;

    if (clearTransportMode && !m_videoTransportMode.isEmpty()) {
        m_videoTransportMode.clear();
        if (emitSignals) {
            emit videoTransportModeChanged(m_videoTransportMode);
        }
    }

    if (!emitSignals) {
        return;
    }

    if (projectionChanged) {
        emit projectionReadyChanged(false);
    }
    if (videoChanged) {
        emit videoStateChanged(false);
    }
    if (audioChanged) {
        emit audioStateChanged(false);
    }
}

void CoreClient::onWebSocketTextReceived(const QString& message) {
    QJsonDocument doc = QJsonDocument::fromJson(message.toUtf8());
    if (!doc.isObject()) {
        Logger::instance().warningContext("CoreClient", "Received invalid JSON from core");
        return;
    }

    parseAndHandleEvent(doc);
}

auto CoreClient::parseAndHandleEvent(const QJsonDocument& doc) -> void {
    QJsonObject obj = doc.object();
    QString msgType = obj.value("type").toString();

    if (msgType == "event") {
        QString topic = obj.value("topic").toString();
        QJsonObject payload = obj.value("payload").toObject();

        if (topic == "android-auto/media/video-frame") {
            ++m_h264EventCount;
            const qint64 eventIntervalMs =
                m_lastH264EventArrival.isValid() ? m_lastH264EventArrival.elapsed() : -1;
            m_lastH264EventArrival.restart();

            if (m_h264EventCount == 1 || (m_h264EventCount % 30) == 0) {
                Logger::instance().infoContext(
                    "CoreClient", "H.264 media event arrival cadence",
                    {{"count", m_h264EventCount},
                     {"interval_ms", eventIntervalMs},
                     {"core_thread",
                      QString::number(reinterpret_cast<quintptr>(QThread::currentThread()), 16)}});
            }
        }

        Logger::instance().debugContext("CoreClient", QString("Received event: %1").arg(topic));

        if (topic == "android-auto/status/state-changed") {
            const int coreState = payload.value("state").toInt();

            ConnectionState mappedState = ConnectionState::Disconnected;
            switch (coreState) {
                case 0:  // DISCONNECTED
                    mappedState = ConnectionState::Disconnected;
                    break;
                case 1:  // SEARCHING
                    mappedState = ConnectionState::Searching;
                    break;
                case 2:  // CONNECTING
                case 3:  // AUTHENTICATING
                case 4:  // SECURING
                    mappedState = ConnectionState::Connecting;
                    break;
                case 5:  // CONNECTED
                    mappedState = ConnectionState::Connected;
                    break;
                case 6:  // DISCONNECTING
                    mappedState = ConnectionState::Disconnected;
                    break;
                case 7:  // ERROR
                    mappedState = ConnectionState::Error;
                    break;
                default:
                    mappedState = ConnectionState::Error;
                    break;
            }

            setState(mappedState);

        } else if (topic == "android-auto/status/connected") {
            QJsonObject device = payload.value("device").toObject();
            QString serialNumber = device.value("serial_number").toString();
            emit connectedDeviceChanged(serialNumber);

        } else if (topic == "android-auto/status/disconnected") {
            m_transientDisconnectHoldActive = false;
            if (m_transientDisconnectHoldTimer) {
                m_transientDisconnectHoldTimer->stop();
            }
            m_projectionReady = false;
            m_videoReady = false;
            m_audioReady = false;
            emit connectedDeviceChanged(QString());
            emit videoStateChanged(false);
            emit audioStateChanged(false);
            emit projectionReadyChanged(false);
            emit videoFrameReceived(QString(), 0, 0);
            setState(ConnectionState::Disconnected);

        } else if (topic == "android-auto/status/error") {
            QString errorMsg = payload.value("error").toString("Unknown error");
            Logger::instance().errorContext("CoreClient", QString("Core error: %1").arg(errorMsg));
            m_transientDisconnectHoldActive = false;
            if (m_transientDisconnectHoldTimer) {
                m_transientDisconnectHoldTimer->stop();
            }
            m_projectionReady = false;
            m_videoReady = false;
            m_audioReady = false;
            emit projectionReadyChanged(false);
            emit videoStateChanged(false);
            emit audioStateChanged(false);
            emit connectionError(errorMsg);
            setState(ConnectionState::Error);
        } else if (topic == "android-auto/status/channel-status") {
            const bool newProjectionReady = payload.value("projection_ready").toBool(false);
            const bool newVideoReady = payload.value("video_ready").toBool(false);
            const bool newAudioReady = payload.value("media_audio_ready").toBool(false);
            const bool controlVersionReceived = payload.value("control_version_received").toBool(false);
            const bool serviceDiscoveryCompleted = payload.value("service_discovery_completed").toBool(false);
            const QString connectionStateName = payload.value("connection_state_name").toString();
            const QString reason = payload.value("reason").toString();
            const QString reportedVideoTransportMode =
                payload.value("video_transport_mode").toString();
            const QString reportedVideoTransportRequestedMode =
                payload.value("video_transport_requested").toString();
            const QString reportedVideoTransportFallbackReason =
                payload.value("video_transport_fallback_reason").toString();
            const QString newVideoTransportMode =
                reportedVideoTransportMode.trimmed().isEmpty()
                    ? m_videoTransportMode
                    : reportedVideoTransportMode.trimmed().toLower();
            const QString newVideoTransportRequestedMode =
                reportedVideoTransportRequestedMode.trimmed().isEmpty()
                    ? m_videoTransportRequestedMode
                    : reportedVideoTransportRequestedMode.trimmed().toLower();
            const bool coreReportsConnected =
                connectionStateName.compare(QStringLiteral("CONNECTED"), Qt::CaseInsensitive) == 0;

            if ((newProjectionReady || newVideoReady || newAudioReady || coreReportsConnected) &&
                m_transientDisconnectHoldActive) {
                m_transientDisconnectHoldActive = false;
                if (m_transientDisconnectHoldTimer) {
                    m_transientDisconnectHoldTimer->stop();
                }
            }

            m_videoTransportRequestedMode = newVideoTransportRequestedMode;
            m_videoTransportFallbackReason = reportedVideoTransportFallbackReason.trimmed();

            Logger::instance().debugContext(
                "CoreClient",
                QString("channel-status: state=%1 projection_ready=%2 video_ready=%3 media_audio_ready=%4 "
                        "control_version_received=%5 service_discovery_completed=%6 video_transport_mode=%7 "
                        "video_transport_requested=%8 video_transport_fallback_reason=%9 reason=%10")
                    .arg(connectionStateName)
                    .arg(newProjectionReady ? "true" : "false")
                    .arg(newVideoReady ? "true" : "false")
                    .arg(newAudioReady ? "true" : "false")
                    .arg(controlVersionReceived ? "true" : "false")
                    .arg(serviceDiscoveryCompleted ? "true" : "false")
                    .arg(newVideoTransportMode)
                    .arg(newVideoTransportRequestedMode)
                    .arg(m_videoTransportFallbackReason)
                    .arg(reason));

            if (newVideoTransportMode != m_videoTransportMode) {
                m_videoTransportMode = newVideoTransportMode;
                emit videoTransportModeChanged(m_videoTransportMode);
            }

            if (newVideoReady != m_videoReady) {
                if (m_state == ConnectionState::Connected && !newVideoReady && coreReportsConnected) {
                    Logger::instance().debugContext(
                        "CoreClient",
                        QString("Ignoring transient video_ready=false while connected (reason=%1)")
                            .arg(reason));
                } else {
                    m_videoReady = newVideoReady;
                    emit videoStateChanged(m_videoReady);
                }
            }

            if (newAudioReady != m_audioReady) {
                m_audioReady = newAudioReady;
                emit audioStateChanged(m_audioReady);
            }

            if (newProjectionReady != m_projectionReady) {
                if (m_state == ConnectionState::Connected && !newProjectionReady && coreReportsConnected) {
                    Logger::instance().debugContext(
                        "CoreClient",
                        QString("Ignoring transient projection_ready=false while connected (reason=%1)")
                            .arg(reason));
                } else {
                    m_projectionReady = newProjectionReady;
                    emit projectionReadyChanged(m_projectionReady);
                    if (m_projectionReady) {
                        setState(ConnectionState::Connected);
                    }
                }
            }

            if (coreReportsConnected && m_state != ConnectionState::Connected) {
                setState(ConnectionState::Connected);
            } else if (connectionStateName.compare(QStringLiteral("CONNECTING"), Qt::CaseInsensitive) == 0 ||
                       connectionStateName.compare(QStringLiteral("AUTHENTICATING"), Qt::CaseInsensitive) == 0 ||
                       connectionStateName.compare(QStringLiteral("SECURING"), Qt::CaseInsensitive) == 0) {
                if (m_state != ConnectionState::Connecting) {
                    setState(ConnectionState::Connecting);
                }
            } else if (connectionStateName.compare(QStringLiteral("SEARCHING"), Qt::CaseInsensitive) == 0) {
                if (m_state != ConnectionState::Searching) {
                    setState(ConnectionState::Searching);
                }
            } else if (connectionStateName.compare(QStringLiteral("ERROR"), Qt::CaseInsensitive) == 0) {
                if (m_state != ConnectionState::Error) {
                    setState(ConnectionState::Error);
                }
            } else if (m_state == ConnectionState::Connected && !m_projectionReady) {
                Logger::instance().debugContext(
                    "CoreClient",
                    QString("Connected state without projection readiness; keeping Connected "
                            "(state=%1 control_version_received=%2 service_discovery_completed=%3)")
                        .arg(connectionStateName)
                        .arg(controlVersionReceived ? "true" : "false")
                        .arg(serviceDiscoveryCompleted ? "true" : "false"));
            }
        } else if (topic == "android-auto/media/video-frame") {
            const QString encoding = payload.value("encoding").toString();
            const QString encodedData = payload.value("data").toString();
            const int width = payload.value("width").toInt();
            const int height = payload.value("height").toInt();

            if (!encodedData.isEmpty() && encoding == "h264-base64") {
                QElapsedTimer h264Base64Timer;
                h264Base64Timer.start();
                const QByteArray frameData = QByteArray::fromBase64(encodedData.toLatin1());
                const qint64 h264Base64ElapsedMs = h264Base64Timer.elapsed();
                if (!frameData.isEmpty()) {
                    ++m_h264EmitCount;
                    const qint64 emitIntervalMs =
                        m_lastH264Emit.isValid() ? m_lastH264Emit.elapsed() : -1;
                    m_lastH264Emit.restart();

                    if (m_h264EmitCount == 1 || (m_h264EmitCount % 30) == 0) {
                        Logger::instance().infoContext(
                            "CoreClient", "H.264 frame emission cadence",
                            {{"count", m_h264EmitCount},
                             {"emit_interval_ms", emitIntervalMs},
                             {"base64_decode_ms", h264Base64ElapsedMs},
                             {"encoded_size", encodedData.size()},
                             {"decoded_size", frameData.size()},
                             {"core_thread",
                              QString::number(reinterpret_cast<quintptr>(QThread::currentThread()), 16)}});
                    }
                    if (!m_hasLoggedFirstVideoFrame) {
                        m_hasLoggedFirstVideoFrame = true;
                        Logger::instance().infoContext(
                            "CoreClient", "First android-auto/media/video-frame event received",
                            {{"encoding", encoding},
                             {"width", width},
                             {"height", height},
                             {"payload_size", encodedData.size()}});
                    }
                    emit videoH264FrameReceived(frameData, width, height);
                    if (!m_videoReady) {
                        m_videoReady = true;
                        emit videoStateChanged(true);
                    }
                }
            } else if (!encodedData.isEmpty() && encoding == "jpeg-base64") {
                if (!m_hasLoggedFirstVideoFrame) {
                    m_hasLoggedFirstVideoFrame = true;
                    Logger::instance().infoContext(
                        "CoreClient", "First android-auto/media/video-frame event received",
                        {{"encoding", encoding},
                         {"width", width},
                         {"height", height},
                         {"payload_size", encodedData.size()}});
                }

                ++m_jpegEmitCount;
                if (m_jpegEmitCount == 1 || (m_jpegEmitCount % 30) == 0) {
                    Logger::instance().infoContext(
                        "CoreClient", "JPEG fallback frame emission cadence",
                        {{"count", m_jpegEmitCount},
                         {"encoded_size", encodedData.size()}});
                }

                // CoreClient forwards every arriving frame 1:1 via
                // videoFrameReceived (relied on by callers/tests); it does
                // not drop frames itself. Building the "data:" URL with
                // reserve()+append() instead of QString::arg() avoids
                // arg()'s placeholder-scanning overhead on what's often a
                // large payload, without changing that per-frame contract.
                // Actual frame-rate backpressure for slower hardware
                // belongs downstream, in whatever actually renders these
                // frames (AndroidAutoFacade already coalesces to a single
                // pending frame on its own dispatch timer).
                QString frameUrl;
                frameUrl.reserve(encodedData.size() + 32);
                frameUrl.append(QStringLiteral("data:image/jpeg;base64,"));
                frameUrl.append(encodedData);
                emit videoFrameReceived(frameUrl, width, height);

                if (!m_videoReady) {
                    m_videoReady = true;
                    emit videoStateChanged(true);
                }
            }
        } else if (topic.startsWith(QStringLiteral("android-auto/webrtc/"))) {
            emit webRtcSignalingReceived(topic, payload.toVariantMap());
        } else if (topic.startsWith(QStringLiteral("bluetooth/"))) {
            emit bluetoothEventReceived(topic, payload.toVariantMap());
        } else if (topic.startsWith(QStringLiteral("obd/"))) {
            emit obdEventReceived(topic, payload.toVariantMap());
        } else if (topic == QStringLiteral("audio/state")) {
            emit audioStateReceived(payload.toVariantMap());
        } else if (topic == QStringLiteral("audio/command_rejected")) {
            emit audioCommandRejected(payload.toVariantMap());
        }

    } else if (msgType == "error") {
        QString errorMsg = obj.value("message").toString("Unknown error");
        Logger::instance().errorContext("CoreClient", QString("Core error: %1").arg(errorMsg));
        emit connectionError(errorMsg);
    }
}
