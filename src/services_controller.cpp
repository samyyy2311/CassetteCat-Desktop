#include "services_controller.h"

#include "app_paths.h"
#include "app_settings.h"
#include "image_cache.h"
#include "lyrics_store.h"
#include "network_requests.h"
#include "self_check.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

QNetworkRequest services::detail::request(const QUrl &url) {
    QNetworkRequest request(url);
    request.setTransferTimeout(requestTimeoutMs);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("CassetteCat/%1 (https://github.com/samyyy2311/CassetteCat-Desktop)")
                          .arg(QCoreApplication::applicationVersion()));
    return request;
}

ServicesController::ServicesController(QObject *parent) : QObject(parent), m_net(new QNetworkAccessManager(this)) {
    lyrics::moveFromSettings();
    // Connected first, so a lookup the answer starts isn't the one forgotten.
    connect(this, &ServicesController::musicBrainzTagsReady, this,
            [this](const QString &filePath) { m_tagLookups.remove(filePath); });
    QSettings s(settingsFilePath(), QSettings::IniFormat);
    s.beginGroup("artist_images");
    for (const QString &key : s.childKeys()) {
        const QString imageUrl = s.value(key).toString();
        if (imageUrl.startsWith("http://", Qt::CaseInsensitive) ||
            imageUrl.startsWith("https://", Qt::CaseInsensitive)) {
            m_artistImages.insert(key, imageUrl);
        } else if (QUrl(imageUrl).isLocalFile() && QFileInfo::exists(QUrl(imageUrl).toLocalFile())) {
            m_artistImages.insert(key, imageUrl);
        }
    }
    s.endGroup();
    s.beginGroup("artist_images_chosen");
    for (const QString &key : s.childKeys()) {
        // A chosen photo whose copy was cleared lets the online one show again.
        const QString image = s.value(key).toString();
        if (image == chosenNoImage || QFileInfo::exists(QUrl(image).toLocalFile()))
            m_chosenArtistImages.insert(key, image);
    }
    s.endGroup();
}

bool ServicesController::onlineEnabled() const {
    return !SettingsController::globalValue("network/offlineBlackout", false).toBool();
}

bool ServicesController::serviceEnabled(const QString &service) const {
    return SettingsController::globalValue("services/" + service, true).toBool();
}

bool ServicesController::serviceEnabled(const QSettings &settings, const QString &service) {
    return settings.value("services/" + service, true).toBool();
}

bool ServicesController::selfCheck() {
    SelfCheck check("Services");
    check.expect(checkPlaylistSaves(), "playlist saves");
    check.expect(checkLoves(), "loves");
    check.expect(checkKeptLoves(), "kept loves");
    check.expect(checkUntaggedLoves(), "untagged loves");
    ServicesController lookups;
    lookups.m_tagLookups = {{"a.flac", 1}, {"b.flac", 2}};
    emit lookups.musicBrainzTagsReady("a.flac", {}, {});
    check.expect(lookups.m_tagLookups.keys() == QStringList{"b.flac"}, "forgets a tag lookup once it's answered");
    const QVariantList notes = releaseNotesFrom(
        QStringLiteral("## [1.1.0]\n* First.\n### Lyrics\n* **Lyrics**: synced.\n* `Faster`.\n### Empty\n\n---\n\n"
                       "## [1.0.0]\n* Old.\n"),
        QStringLiteral("1.1.0"));
    check.expect(
        notes == QVariantList{QVariantMap{{"title", QString()}, {"notes", QStringList{"First."}}},
                              QVariantMap{{"title", "Lyrics"}, {"notes", QStringList{"Lyrics: synced.", "Faster."}}}},
        "release notes keep their parts");
    check.expect(compareVersions("v1.10.0", "1.9.2") == 1 && compareVersions("1.3.0-beta.1", "1.3.0") == -1 &&
                     compareVersions("1.3.0", "v1.3.0") == 0,
                 "puts versions in order");
    const auto update = [](const char *url, const QString &digest) {
        return updateFrom({{"tag_name", "v2.0.0"},
                           {"assets", QJsonArray{QJsonObject{{"name", "CassetteCat-v2.0.0.zip"}},
                                                 QJsonObject{{"name", "CassetteCat-v2.0.0-windows-x64-setup.exe"},
                                                             {"browser_download_url", url},
                                                             {"digest", digest}}}}});
    };
    const QString digest = "sha256:" + QString(64, 'a');
    const char *installer = "https://github.com/samyyy2311/CassetteCat-Desktop/releases/download/v2.0.0/setup.exe";
    check.expect(update(installer, digest).url == QUrl(installer) && update(installer, digest).version == "2.0.0",
                 "finds the installer in a release");
    check.expect(update(installer, {}).url.isEmpty() && update("http://github.com/setup.exe", digest).url.isEmpty() &&
                     update("https://example.com/setup.exe", digest).url.isEmpty(),
                 "leaves an installer it can't check");
    class PendingReply final : public QNetworkReply {
      public:
        void abort() override {
            setFinished(true);
            emit finished();
        }

      protected:
        qint64 readData(char *, qint64) override {
            return -1;
        }
    };

    ServicesController services;
    QTemporaryDir settingsDir;
    check.expect(settingsDir.isValid(), "makes a settings folder");
    QSettings serviceSettings(settingsDir.filePath("settings.ini"), QSettings::IniFormat);
    serviceSettings.setValue("services/deezer", false);
    check.expect(!serviceEnabled(serviceSettings, "deezer"), "turns a service off");
    check.expect(serviceEnabled(serviceSettings, "wiki"), "leaves other services on");
    check.expect(serviceEnabled(serviceSettings, "archive"), "starts with services on");

    PendingReply replies[8];
    for (auto &reply : replies)
        services.trackReply(&reply);
    services.m_radioReply = &replies[0];
    const auto running = [](const PendingReply &reply) { return reply.isRunning(); };
    const auto finished = [](const PendingReply &reply) { return reply.isFinished(); };
    services.setBlackoutEnabled(false);
    check.expect(std::all_of(std::begin(replies), std::end(replies), running),
                 "leaves requests running outside blackout");
    services.cancelRadioRequests();
    check.expect(replies[0].isFinished(), "cancels the radio request");
    check.expect(!services.m_radioReply, "forgets the cancelled radio request");
    check.expect(std::all_of(std::begin(replies) + 1, std::end(replies), running), "leaves other requests running");
    services.setBlackoutEnabled(true);
    check.expect(std::all_of(std::begin(replies), std::end(replies), finished), "cancels every request in blackout");
    services.setBlackoutEnabled(true);
    check.expect(services.m_pendingReplies.isEmpty(), "forgets cancelled requests");

    const QStringList coverServices{"services/itunes", "services/deezer", "services/archive"};
    for (const QString &key : coverServices)
        SettingsController::setGlobalValue(key, false);
    int answers = 0;
    const auto counting = connect(&services, &ServicesController::coverSearchResultsReady, &services,
                                  [&](const QVariantList &covers) { answers += covers.isEmpty() ? 1 : 100; });
    services.setBlackoutEnabled(false);
    services.searchAlbumCovers("Album", "Artist");
    check.expect(answers == 1 && services.m_pendingReplies.isEmpty(), "searches for covers only where it may");
    services.setBlackoutEnabled(true);
    disconnect(counting);
    for (const QString &key : coverServices)
        SettingsController::setGlobalValue(key, true);

    const QJsonArray namesakes = deezerNamesakes(
        QJsonDocument::fromJson(R"([{"id": 1, "name": "Ann", "nb_fan": 10}, {"id": 2, "name": "ANN!", "nb_fan": 500},
                                    {"id": 3, "name": "Anne", "nb_fan": 900}])")
            .array(),
        canonicalArtistName("Ann"));
    check.expect(namesakes.size() == 2 && mostFollowed(namesakes).value("id").toInt() == 2,
                 "picks the best known of the artists sharing a name");

    // The 4:00 live recording is skipped; the 1999 album beats a compilation.
    const QJsonObject search = QJsonDocument::fromJson(R"json({"recordings": [
        {"score": 100, "title": "Song (Live)", "length": 240000, "artist-credit": [{"name": "Band"}],
         "releases": [{"title": "Live", "status": "Official", "media": [{"position": 1, "track": [{"number": "1"}]}]}]},
        {"score": 98, "title": "Song", "length": 201000,
         "artist-credit": [{"name": "Band", "joinphrase": " feat. "}, {"name": "Singer"}],
         "releases": [
            {"title": "Greatest Hits", "status": "Official", "date": "2005",
             "release-group": {"primary-type": "Album", "secondary-types": ["Compilation"]},
             "media": [{"position": 1, "track": [{"number": "12"}]}]},
            {"title": "First Album", "status": "Official", "date": "2020",
             "release-group": {"primary-type": "Album"},
             "media": [{"position": 1, "track": [{"number": "4"}]}]},
            {"title": "First Album", "status": "Official", "date": "1999-03-01",
             "release-group": {"primary-type": "Album"},
             "media": [{"position": 2, "track": [{"number": "4"}]}]}]}]})json")
                                   .object();
    const QVariantMap expected{{"title", "Song"},        {"artist", "Band feat. Singer"},
                               {"album", "First Album"}, {"year", 1999},
                               {"trackNumber", 4},       {"discNumber", 2}};
    for (const char *media : {"[]", R"([{"track": []}])"}) {
        const QByteArray bare = QByteArray(R"({"recordings": [{"score": 100, "title": "Song", "releases": [
            {"title": "First Album", "status": "Official", "release-group": {"primary-type": "Album"}, "media": )") +
                                media + "}]}]}";
        const QVariantMap tags = musicBrainzTagsFrom(QJsonDocument::fromJson(bare).object(), {});
        check.expect(tags.value("album") == "First Album" && !tags.contains("trackNumber"),
                     "takes a release listed without its songs");
    }
    check.expect(musicBrainzTagsFrom(search, {{"durationSeconds", 200}}) == expected,
                 "picks the original album's MusicBrainz tags");
    check.expect(musicBrainzTagsFrom(search, {{"durationSeconds", 200}, {"album", "greatest hits"}}).value("album") ==
                     QStringLiteral("Greatest Hits"),
                 "keeps the album a file already names");
    check.expect(musicBrainzTagsFrom(search, {{"durationSeconds", 150}}).isEmpty(),
                 "skips recordings of another length");
    check.expect(musicBrainzTagsFrom(search, {{"durationSeconds", 200}, {"album", "first album"}}).value("year") ==
                     1999,
                 "takes the original's year");
    check.expect(musicBrainzTagsFrom(search, {{"durationSeconds", 240}}) ==
                     QVariantMap{{"title", "Song (Live)"}, {"artist", "Band"}},
                 "leaves the album alone without an original");

    const auto loved = [](const char *json) { return QJsonDocument::fromJson(json).object(); };
    const std::optional<LovedPage> two =
        lovedTracksPage(loved(R"({"lovedtracks": {"track": [{"name": "One", "artist": {"name": "A"}},
                  {"name": "Two", "artist": {"name": "B"}}], "@attr": {"totalPages": "3"}}})"));
    check.expect(two && two->songs.size() == 2 && two->total == 3, "reads a page of loved songs");
    const std::optional<LovedPage> solo = lovedTracksPage(loved(
        R"({"lovedtracks": {"track": {"name": "Solo", "artist": {"name": "C"}}, "@attr": {"totalPages": "1"}}})"));
    check.expect(solo && solo->songs.size() == 1, "reads a page holding one loved song");
    check.expect(!lovedTracksPage(loved(R"({"error": 6, "message": "User not found"})")),
                 "turns down an error instead of an empty list");
    const std::optional<LovedPage> feedback =
        feedbackPage(loved(R"({"feedback": [{"track_metadata": {"artist_name": "A", "track_name": "One"}},
                  {"track_metadata": null}], "total_count": 1500})"));
    check.expect(feedback && feedback->songs.size() == 1 && feedback->total == 1500,
                 "reads ListenBrainz loves, skipping recordings without details");

    const auto encoded = [](const char *format) {
        QByteArray image;
        QBuffer buffer(&image);
        buffer.open(QIODevice::WriteOnly);
        QImage picture(64, 64, QImage::Format_RGB32);
        picture.fill(Qt::red);
        picture.save(&buffer, format);
        return image;
    };
    for (const char *format : {"JPG", "PNG"}) {
        const QByteArray image = encoded(format);
        check.expect(isWholeImage(image), "takes a whole cover");
        check.expect(!isWholeImage(image.first(image.size() - image.size() / 8)), "refuses a cover that was cut off");
    }

    check.expect(canonicalArtistName("Beyonc\u00e9!") == QStringLiteral("beyonc\u00e9") &&
                     canonicalArtistName("!!!") != canonicalArtistName("212121") && canonicalArtistName(" ").isEmpty(),
                 "keeps artists named in symbols apart");

    check.expect(compareVersions("0.6.1", "0.6.0") > 0, "orders a newer patch version");
    check.expect(compareVersions("0.6.0", "0.6.0") == 0, "matches the same version");
    check.expect(compareVersions("0.5.1", "0.6.0") < 0, "orders an older minor version");
    check.expect(compareVersions("v1.0.0", "0.9.9") > 0, "ignores a leading v");
    return check.passed();
}

QNetworkReply *ServicesController::trackReply(QNetworkReply *reply) {
    m_pendingReplies.append(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] { m_pendingReplies.removeAll(reply); });
    return reply;
}

namespace {
QUrlQuery radioQuery(const QString &searchQuery, const QString &country, const QString &language, const QString &tag,
                     const QString &sort, bool reverse) {
    QUrlQuery q;
    const QString normalizedSort =
        QStringList{"votes", "clicktrend", "name", "country", "bitrate"}.contains(sort) ? sort : "votes";
    q.addQueryItem("order", normalizedSort);
    q.addQueryItem("reverse", reverse ? "true" : "false");
    q.addQueryItem("lastcheckok", "1");
    q.addQueryItem("limit", "80");
    const std::pair<const char *, QString> filters[] = {
        {"name", searchQuery}, {"country", country}, {"language", language}, {"tag", tag}};
    for (const auto &[name, value] : filters) {
        if (!value.trimmed().isEmpty())
            q.addQueryItem(name, value.trimmed());
    }
    return q;
}

QVariantList radioStationsFrom(const QJsonArray &results) {
    QVariantList stations;
    for (const auto &value : results) {
        const auto obj = value.toObject();
        const QString streamUrl = obj.value("url_resolved").toString();
        if (streamUrl.isEmpty())
            continue;
        stations.append(QVariantMap{{"id", obj.value("stationuuid").toString()},
                                    {"name", obj.value("name").toString().trimmed()},
                                    {"streamUrl", streamUrl},
                                    {"favicon", obj.value("favicon").toString()},
                                    {"tags", obj.value("tags").toString()},
                                    {"country", obj.value("country").toString()},
                                    {"language", obj.value("language").toString()},
                                    {"bitrate", obj.value("bitrate").toInt()}});
    }
    return stations;
}
} // namespace

void ServicesController::fetchRadioStations(const QString &searchQuery, const QString &country, const QString &language,
                                            const QString &tag, const QString &sort, bool reverse) {
    if (!onlineEnabled() || !serviceEnabled("radio"))
        return;
    cancelRadioRequests();
    const int requestToken = m_radioRequestToken;
    QUrl url("https://de1.api.radio-browser.info/json/stations/search");
    url.setQuery(radioQuery(searchQuery, country, language, tag, sort, reverse));

    auto *reply = trackReply(m_net->get(services::detail::request(url)));
    m_radioReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, requestToken]() {
        if (reply == m_radioReply)
            m_radioReply = nullptr;
        reply->deleteLater();
        if (requestToken != m_radioRequestToken)
            return;
        // Failures are sent too, so the page offers a retry.
        const bool failed = reply->error() != QNetworkReply::NoError;
        emit radioStationsLoaded(onlineEnabled() && serviceEnabled("radio") && !failed
                                     ? radioStationsFrom(QJsonDocument::fromJson(reply->readAll()).array())
                                     : QVariantList(),
                                 failed);
    });
}

void ServicesController::cancelRadioRequests() {
    ++m_radioRequestToken;
    if (m_radioReply && m_radioReply->isRunning())
        m_radioReply->abort();
    m_radioReply = nullptr;
}

void ServicesController::cancelNetworkRequests() {
    ++m_lyricsRequestToken;
    const bool loadingRadio = m_radioReply;
    cancelRadioRequests();
    if (loadingRadio)
        emit radioStationsLoaded({}, true);
    cancelNetworkReplies(m_pendingReplies);
}

void ServicesController::setBlackoutEnabled(bool enabled) {
    if (!enabled)
        return;
    cancelNetworkRequests();
}

void ServicesController::openExternalUrl(const QString &url) {
    const QUrl address(url);
    if (address.scheme() != u"https" && address.scheme() != u"http")
        return;
    QDesktopServices::openUrl(address);
}

int ServicesController::compareVersions(const QString &v1, const QString &v2) {
    const auto parseVersion = [](QString v) -> QList<int> {
        if (v.startsWith('v', Qt::CaseInsensitive))
            v = v.mid(1);
        const QStringList parts = v.section('-', 0, 0).split('.');
        QList<int> numbers;
        for (const QString &part : parts) {
            numbers.append(part.toInt());
        }
        while (numbers.size() < 3)
            numbers.append(0);
        return numbers;
    };
    const QList<int> nums1 = parseVersion(v1);
    const QList<int> nums2 = parseVersion(v2);
    const int count = qMax(nums1.size(), nums2.size());
    for (int i = 0; i < count; ++i) {
        const int n1 = i < nums1.size() ? nums1[i] : 0;
        const int n2 = i < nums2.size() ? nums2[i] : 0;
        if (n1 > n2)
            return 1;
        if (n1 < n2)
            return -1;
    }
    return int(v2.contains('-')) - int(v1.contains('-'));
}

QVariantList ServicesController::releaseNotes(const QString &version) const {
    QFile changelog(QStringLiteral(":/qt/qml/CassetteCat/CHANGELOG.md"));
    if (!changelog.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return releaseNotesFrom(QString::fromUtf8(changelog.readAll()), version);
}

QVariantList ServicesController::releaseNotesFrom(const QString &changelog, const QString &version) {
    QList<std::pair<QString, QStringList>> parts;
    bool inSection = false;
    for (const QString &line : changelog.split('\n')) {
        if (line.startsWith(QStringLiteral("## ["))) {
            if (inSection)
                break;
            inSection = line.startsWith(QStringLiteral("## [") + version + ']');
        } else if (inSection && line.startsWith(QStringLiteral("### "))) {
            parts.append({line.mid(4).trimmed(), {}});
        } else if (inSection && line.startsWith(QStringLiteral("* "))) {
            if (parts.isEmpty())
                parts.append({QString(), {}});
            parts.last().second.append(line.mid(2).remove(QStringLiteral("**")).remove(u'`').trimmed());
        }
    }
    QVariantList sections;
    for (const auto &[title, notes] : parts) {
        if (!notes.isEmpty())
            sections.append(QVariantMap{{"title", title}, {"notes", notes}});
    }
    return sections;
}

static QString updatesFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/updates");
}

bool ServicesController::canInstallUpdates() const {
#ifdef Q_OS_WIN
    return QFileInfo::exists(QCoreApplication::applicationDirPath() + QStringLiteral("/../unins000.exe"));
#else
    return false;
#endif
}

ServicesController::Update ServicesController::updateFrom(const QJsonObject &release) {
    for (const QJsonValue &asset : release.value("assets").toArray()) {
        if (!asset["name"].toString().endsWith(QLatin1String("-windows-x64-setup.exe")))
            continue;
        const QUrl url(asset["browser_download_url"].toString());
        const QString digest = asset["digest"].toString();
        if (url.scheme() != QLatin1String("https") || url.host() != QLatin1String("github.com") ||
            !digest.startsWith(QLatin1String("sha256:")))
            return {};
        QString version = release.value("tag_name").toString();
        if (version.startsWith('v', Qt::CaseInsensitive))
            version.remove(0, 1);
        return {version, url, QByteArray::fromHex(digest.mid(7).toLatin1())};
    }
    return {};
}

void ServicesController::downloadUpdate() {
    if (m_updateDownloading)
        return;
    if (m_update.url.isEmpty() || !canInstallUpdates()) {
        emit updateDownloadFailed();
        return;
    }
    const Update update = m_update;
    const QString path = updatesFolder() + QStringLiteral("/CassetteCat-setup.exe");
    const auto ready = [this, path, update] {
        m_updateInstaller = path;
        emit updateReady(update.version);
    };
    const auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    QFile downloaded(path);
    if (downloaded.open(QIODevice::ReadOnly) && hash->addData(&downloaded) && hash->result() == update.sha256) {
        ready();
        return;
    }
    downloaded.close();
    // It may hold an older version, so it can't install if this download fails.
    m_updateInstaller.clear();
    if (!onlineEnabled()) {
        emit updateDownloadFailed();
        return;
    }
    hash->reset();
    QDir().mkpath(updatesFolder());
    const auto file = std::make_shared<QSaveFile>(path);
    if (!file->open(QIODevice::WriteOnly)) {
        emit updateDownloadFailed();
        return;
    }
    m_updateDownloading = true;
    QNetworkReply *reply = trackReply(m_net->get(services::detail::request(update.url)));
    const auto save = [reply, file, hash] {
        const QByteArray data = reply->readAll();
        hash->addData(data);
        file->write(data);
    };
    connect(reply, &QNetworkReply::readyRead, this, save);
    connect(reply, &QNetworkReply::finished, this, [this, reply, save, file, hash, update, ready] {
        reply->deleteLater();
        m_updateDownloading = false;
        // A later check found this version withdrawn or replaced.
        if (update.sha256 != m_update.sha256) {
            if (!m_update.url.isEmpty())
                downloadUpdate();
            return;
        }
        save();
        if (reply->error() == QNetworkReply::NoError && hash->result() == update.sha256 && file->commit()) {
            ready();
            return;
        }
        qWarning() << "Could not download the update:" << reply->errorString() << file->errorString();
        emit updateDownloadFailed();
    });
}

void ServicesController::checkForUpdates(bool manual) {
    if (!onlineEnabled()) {
        if (manual) {
            emit updateCheckFailed(tr("Offline blackout is enabled."), manual);
        }
        return;
    }

    const QUrl url(QStringLiteral("https://api.github.com/repos/samyyy2311/CassetteCat-Desktop/releases/latest"));
    QNetworkRequest request = services::detail::request(url);
    request.setRawHeader("Accept", "application/vnd.github.v3+json");

    QNetworkReply *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, manual]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit updateCheckFailed(reply->errorString(), manual);
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject()) {
            emit updateCheckFailed(tr("Invalid response from GitHub."), manual);
            return;
        }

        const QJsonObject root = doc.object();
        QString tag = root.value(QStringLiteral("tag_name")).toString();
        const QString releaseUrl = root.value(QStringLiteral("html_url")).toString();
        const QString body = root.value(QStringLiteral("body")).toString();

        if (tag.startsWith('v', Qt::CaseInsensitive)) {
            tag = tag.mid(1);
        }

        const bool updateAvailable = compareVersions(tag, QCoreApplication::applicationVersion()) > 0;
        m_update = updateAvailable ? updateFrom(root) : Update();
        if (!updateAvailable) {
            m_updateInstaller.clear();
            QDir(updatesFolder()).removeRecursively();
        }
        emit updateCheckFinished(updateAvailable, tag, releaseUrl, body, manual);
    });
}
