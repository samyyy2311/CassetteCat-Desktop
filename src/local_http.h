#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QString>

#include <functional>

class QNetworkReply;
class QTcpSocket;

// Plain HTTP pieces shared by the servers that answer devices on the home network.
QByteArray audioContentType(const QString &path);
bool isLocalPeer(const QHostAddress &peer);
/// A private address on the home network, so neither this computer itself nor a link-local address.
bool isLanAddress(const QHostAddress &address);
/// This computer's address on the home network, or empty without one. Given \p peer, the address that reaches it, as
/// a VPN can own the default route.
QString localIpv4(const QHostAddress &peer = {});
/// Calls \p answer with the method, path and range of the one request \p socket may send.
void onRequest(QTcpSocket *socket,
               std::function<void(const QByteArray &method, const QByteArray &path, const QByteArray &range)> answer);
/// Passes \p reply on as it arrives, reading only as fast as the other side takes it, then closes the connection.
/// \p passedOn are the headers sent on from the reply, and \p extraHeaders complete header lines.
void relayReply(QTcpSocket *socket, QNetworkReply *reply, const QByteArrayList &passedOn,
                const QByteArray &extraHeaders = {});
/// Sends \p path with \p contentType, honouring a single byte \p range, then closes the connection. \p extraHeaders
/// are complete header lines.
void streamFile(QTcpSocket *socket, const QString &path, const QByteArray &contentType, const QByteArray &range,
                const QByteArray &extraHeaders = {});
