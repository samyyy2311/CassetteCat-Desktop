#pragma once

#include <QByteArray>
#include <QString>

class QHostAddress;
class QTcpSocket;

// Plain HTTP pieces shared by the servers that answer devices on the home network.
QByteArray audioContentType(const QString &path);
bool isLocalPeer(const QHostAddress &peer);
/// This computer's address on the home network, or empty without one.
QString localIpv4();
/// Sends \p path with \p contentType, honouring a single byte \p range, then closes the connection. \p extraHeaders
/// are complete header lines.
void streamFile(QTcpSocket *socket, const QString &path, const QByteArray &contentType, const QByteArray &range,
                const QByteArray &extraHeaders = {});
