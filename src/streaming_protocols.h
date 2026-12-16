#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>
#include <QVariantMap>

namespace streaming::protocol {

// An address with no scheme gets http:// on a home network and https:// otherwise; a typed http:// is kept anywhere.
QString normalizeServerUrl(const QString &raw, int defaultPort = 0);
bool isUnencryptedPublicUrl(const QString &raw);
bool isPrivateOrLocalHost(const QString &host);
QString withoutTrailingSlashes(QString url);
// The name the app gives Subsonic servers, which they record as who saved a queue. It names this computer, with a
// tag from its machine id, as two computers can share a name.
QString subsonicClientName();
// Whether \p client is this computer, by its tag, so it still is after the computer is renamed.
bool isThisSubsonicClient(const QString &client);
QString md5Hex(const QString &input);
QString randomSalt();
// The sign-in part of a Subsonic request: the username with a salted password token, or an app key alone.
using SubsonicAuth = QList<QPair<QString, QString>>;
SubsonicAuth subsonicPasswordAuth(const QString &username, const QString &password);
SubsonicAuth subsonicKeyAuth(const QString &key);
// A saved sign-in carries its server's address, so one left over from another server is never sent anywhere.
QString boundSubsonicSecret(const QString &base, const QString &secret);
QString subsonicSecretFor(const QString &stored, const QString &base);
QUrl subsonicUrl(const QString &base, const QString &endpoint, const SubsonicAuth &auth,
                 const QList<QPair<QString, QString>> &extra = {});
QJsonArray jsonArrayTolerant(const QJsonObject &object, const char *key);
QJsonObject parseSubsonicBody(const QByteArray &body);
QVariantMap subsonicTrackMap(const QJsonObject &song, const QString &albumName, const QString &albumCover);
/// What \p loaded brought, and the \p known songs of the server's \p albums that couldn't be loaded.
QVariantList tracksAfterPartialRefresh(const QVariantList &loaded, const QVariantList &known,
                                       const QStringList &albums);
QString jellyfinAuthHeader(const QString &deviceId, const QString &accessToken);
QVariantMap jellyfinTrackMap(const QJsonObject &item);

} // namespace streaming::protocol
