#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QString>

#include <functional>

class QNetworkReply;
class QTcpSocket;

QByteArray audioContentType(const QString &path);
bool isLocalPeer(const QHostAddress &peer);
/// Excludes loopback and link-local.
bool isLanAddress(const QHostAddress &address);
/// Given \p peer, the address that reaches it, as a VPN can own the default route.
QString localIpv4(const QHostAddress &peer = {});
void onRequest(QTcpSocket *socket,
               std::function<void(const QByteArray &method, const QByteArray &path, const QByteArray &range)> answer);
/// Reads only as fast as the other side takes it.
void relayReply(QTcpSocket *socket, QNetworkReply *reply, const QByteArrayList &passedOn,
                const QByteArray &extraHeaders = {});
/// Honours a single byte \p range.
void streamFile(QTcpSocket *socket, const QString &path, const QByteArray &contentType, const QByteArray &range,
                const QByteArray &extraHeaders = {});
