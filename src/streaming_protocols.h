#pragma once

#include <optional>

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVariantMap>

namespace streaming::protocol {

// Home addresses get http://, others https://; a typed http:// is kept.
QString normalizeServerUrl(const QString &raw, int defaultPort = 0);
bool isUnencryptedPublicUrl(const QString &raw);
bool isPrivateOrLocalHost(const QString &host);
QString withoutTrailingSlashes(QString url);
// Servers record it as a queue's owner; tagged from the machine id, as names can clash.
QString subsonicClientName();
// By tag, so it survives a rename.
bool isThisSubsonicClient(const QString &client);
QString md5Hex(const QString &input);
QString randomSalt();
// Username with a salted token, or an app key alone.
using SubsonicAuth = QList<QPair<QString, QString>>;
SubsonicAuth subsonicPasswordAuth(const QString &username, const QString &password);
SubsonicAuth subsonicKeyAuth(const QString &key);
// Bound to its server's address, so a leftover is never sent elsewhere.
QString boundSubsonicSecret(const QString &base, const QString &secret);
QString subsonicSecretFor(const QString &stored, const QString &base);
QUrl subsonicUrl(const QString &base, const QString &endpoint, const SubsonicAuth &auth,
                 const QList<QPair<QString, QString>> &extra = {});
QJsonArray jsonArrayTolerant(const QJsonObject &object, const char *key);
QJsonObject parseSubsonicBody(const QByteArray &body);
QVariantMap subsonicTrackMap(const QJsonObject &song, const QString &albumName, const QString &albumCover);
/// Albums that failed keep their \p known songs.
QVariantList tracksAfterPartialRefresh(const QVariantList &loaded, const QVariantList &known,
                                       const QSet<QString> &loadedAlbums,
                                       const std::optional<QStringList> &listedAlbums);
QVariantList tracksKeepingKnown(const QVariantList &loaded, const QVariantList &known, const QString &prefix);
QString jellyfinAuthHeader(const QString &deviceId, const QString &accessToken);
QVariantMap jellyfinTrackMap(const QJsonObject &item);

} // namespace streaming::protocol
