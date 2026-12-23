#include "app_settings.h"

#include "app_paths.h"

#include <cmath>
#include <filesystem>
#include <optional>

#include <QClipboard>
#include <QCryptographicHash>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QLocale>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSEngine>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTextStream>
#include <QMutexLocker>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

QString dataFilePath(const QString &name) {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/" + name + ".json";
}

// Lists and objects inside a map from QML arrive as script values, which don't read back.
QVariant plainValue(const QVariant &value) {
    return value.metaType() == QMetaType::fromType<QJSValue>() ? value.value<QJSValue>().toVariant() : value;
}

// QSettings reads INI values back as text, "true" or "1".
std::optional<bool> boolFromText(const QVariant &value, bool acceptDigits) {
    if (value.typeId() != QMetaType::QString)
        return std::nullopt;
    const QString s = value.toString().trimmed();
    if (s.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0 || (acceptDigits && s == QLatin1String("1")))
        return true;
    if (s.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0 || (acceptDigits && s == QLatin1String("0")))
        return false;
    return std::nullopt;
}

// QML passes whole defaults like 1.0 as int.
QVariant wholeOrFraction(const QVariant &val) {
    bool isNumber = false;
    const double number = val.toDouble(&isNumber);
    if (isNumber && !std::isfinite(number))
        return 0;
    if (isNumber && number != std::floor(number))
        return number;
    // Milliseconds overflow int, and toInt() truncates silently.
    const qint64 whole = val.toLongLong();
    return whole == int(whole) ? QVariant(int(whole)) : QVariant(whole);
}

QVariant coerceTo(const QVariant &val, int typeId) {
    switch (typeId) {
    case QMetaType::Bool:
        return boolFromText(val, true).value_or(val.toBool());
    case QMetaType::Int:
        return wholeOrFraction(val);
    case QMetaType::Double:
        return val.toDouble();
    case QMetaType::Float:
        return val.toFloat();
    case QMetaType::LongLong:
        return val.toLongLong();
    case QMetaType::ULongLong:
        return val.toULongLong();
    case QMetaType::QString:
        return val.toString();
    case QMetaType::QStringList:
        return val.toStringList();
    case QMetaType::QVariantList:
        return val.toList();
    default:
        return val;
    }
}

QVariant coerceSettingsValue(const QVariant &val, const QVariant &defaultValue) {
    if (!val.isValid())
        return defaultValue;
    if (defaultValue.isValid() && !defaultValue.isNull())
        return coerceTo(val, defaultValue.typeId());
    if (const std::optional<bool> flag = boolFromText(val, false))
        return *flag;
    return val;
}

QStringList linesBetween(QFile &file, qint64 offset, qint64 endOffset) {
    char previous = 0;
    const bool cutLine = offset > 0 && file.seek(offset - 1) && file.getChar(&previous) && previous != '\n';
    file.seek(offset);
    QTextStream in(&file);
    if (cutLine)
        in.readLine();
    QStringList lines;
    while (in.pos() < endOffset && !in.atEnd())
        lines.append(in.readLine());
    return lines;
}

} // namespace

SettingsController::SettingsController(QObject *parent)
    : QObject(parent), m_settings(settingsFilePath(), QSettings::IniFormat) {
    s_instance = this;
    m_settings.sync();
    const QString path = m_settings.fileName();
    if (m_settings.status() == QSettings::FormatError) {
        qWarning() << "Some settings couldn't be read; the file is kept as settings.ini.bad";
        QFile::remove(path + ".bad");
        QFile::copy(path, path + ".bad");
    } else if (m_settings.status() == QSettings::AccessError || !m_settings.isWritable()) {
        qWarning() << "Settings can't be saved to" << path;
    }
}

SettingsController::~SettingsController() {
    if (s_instance == this) {
        s_instance = nullptr;
    }
    sync();
}

SettingsController *SettingsController::instance() {
    return s_instance;
}

QVariant SettingsController::globalValue(const QString &key, const QVariant &defaultValue) {
    if (s_instance) {
        return s_instance->value(key, defaultValue);
    }
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    return coerceSettingsValue(settings.value(key, defaultValue), defaultValue);
}

void SettingsController::setGlobalValue(const QString &key, const QVariant &value) {
    if (s_instance) {
        s_instance->setValue(key, value);
        return;
    }
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    settings.setValue(key, value);
    settings.sync();
}

QVariantMap SettingsController::globalGroup(const QString &group) {
    const auto collect = [&group](QSettings &settings) {
        QVariantMap values;
        settings.beginGroup(group);
        for (const QString &key : settings.childKeys())
            values.insert(key, settings.value(key));
        settings.endGroup();
        return values;
    };
    if (s_instance) {
        QMutexLocker locker(&s_instance->m_mutex);
        return collect(s_instance->m_settings);
    }
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    return collect(settings);
}

void SettingsController::removeGlobal(const QString &key) {
    const auto remove = [&key](QSettings &settings) {
        settings.remove(key);
        settings.sync();
    };
    if (s_instance) {
        QMutexLocker locker(&s_instance->m_mutex);
        remove(s_instance->m_settings);
        return;
    }
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    remove(settings);
}

QString SettingsController::loadDataFile(const QString &name, const QString &legacyKey) {
    QFile file(dataFilePath(name));
    if (file.exists()) {
        const bool opened = file.open(QIODevice::ReadOnly);
        const QByteArray data = opened ? file.readAll() : QByteArray();
        if (opened && file.error() == QFileDevice::NoError)
            return QString::fromUtf8(data);
        qWarning() << "Could not read" << name << file.errorString();
        s_unreadData.insert(name);
        return {};
    }
    const QString legacy = globalValue(legacyKey).toString();
    if (!legacy.isEmpty())
        saveDataFile(name, legacy, legacyKey);
    return legacy;
}

bool SettingsController::saveDataFile(const QString &name, const QString &text, const QString &legacyKey) {
    // Built without the existing data, so it would replace all of it.
    if (s_unreadData.contains(name))
        return false;
    QDir().mkpath(QFileInfo(dataFilePath(name)).absolutePath());
    QSaveFile file(dataFilePath(name));
    const QByteArray data = text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        qWarning() << "Could not save" << name << file.errorString();
        return false;
    }
    if (globalValue(legacyKey).isValid())
        removeGlobal(legacyKey);
    return true;
}

QString SettingsController::loadData(const QString &name, const QString &legacyKey) const {
    return loadDataFile(name, legacyKey);
}

bool SettingsController::saveData(const QString &name, const QString &text, const QString &legacyKey) {
    return saveDataFile(name, text, legacyKey);
}

// QSettings writes once idle, batching changes; forcing a write per value stalled resizing and song changes.
void SettingsController::setValue(const QString &key, const QVariant &value) {
    QMutexLocker locker(&m_mutex);
    m_settings.setValue(key, plainValue(value));
}

void SettingsController::setValues(const QVariantMap &values) {
    QMutexLocker locker(&m_mutex);
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        m_settings.setValue(it.key(), plainValue(it.value()));
    }
}

QVariant SettingsController::value(const QString &key, const QVariant &defaultValue) const {
    QMutexLocker locker(&m_mutex);
    return coerceSettingsValue(m_settings.value(key, defaultValue), defaultValue);
}

void SettingsController::sync() {
    QMutexLocker locker(&m_mutex);
    m_settings.sync();
}

bool SettingsController::exportTextFile(const QUrl &url, const QString &text) {
    const QString path = url.toLocalFile();
    if (path.isEmpty())
        return false;
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    if (output.write(text.toUtf8()) < 0)
        return false;
    return output.commit();
}

// Atomic, so a failed save leaves no partial file.
bool SettingsController::saveImage(const QUrl &url, const QImage &image) {
    const QString path = url.toLocalFile();
    if (path.isEmpty())
        return false;
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly) && image.save(&output, "PNG") && output.commit();
}

namespace {
// Named for the computer, so two computers saving to one synced folder keep a copy each. The short code tells apart two
// with the same name.
QString autoBackupName(QString computer, const QByteArray &id, bool older) {
    computer.remove(QRegularExpression(QStringLiteral(R"([<>:"/\\|?*\x00-\x1f])")));
    computer = computer.trimmed();
    return QStringLiteral("CassetteCat backup") + (computer.isEmpty() ? QString() : QStringLiteral(" - ") + computer) +
           QStringLiteral(" ") +
           QString::fromLatin1(QCryptographicHash::hash(id, QCryptographicHash::Sha256).toHex().left(6)) +
           (older ? QStringLiteral(" (older)") : QString()) + QStringLiteral(".json");
}
const QString kAutoBackupName = autoBackupName(QSysInfo::machineHostName(), QSysInfo::machineUniqueId(), false);
const QString kOlderBackupName = autoBackupName(QSysInfo::machineHostName(), QSysInfo::machineUniqueId(), true);

// Replaces the destination in one step, so a move that fails leaves both files as they were.
bool replaceFile(const QString &from, const QString &to) {
    std::error_code error;
    std::filesystem::rename(QFileInfo(from).filesystemFilePath(), QFileInfo(to).filesystemFilePath(), error);
    return !error;
}

QString writeAutoBackup(const QString &folder, const QByteArray &data) {
    const QDir dir(folder);
    if (folder.isEmpty() || !dir.exists())
        return QStringLiteral("missing");
    // Too big to restore, so it mustn't replace one that can be.
    if (data.size() > SettingsController::kMaxBackupBytes)
        return QStringLiteral("failed");
    const QString latest = dir.filePath(kAutoBackupName);
    const QString older = dir.filePath(kOlderBackupName);
    const QString part = latest + QStringLiteral(".part");
    // The last copy steps aside, and becomes the older one only once the new one is in place. One an earlier save left
    // aside goes where it was headed before anything here can remove it; the older copy it replaces is the one before.
    const QString aside = older + QStringLiteral(".next");
    if (QFileInfo(aside).isFile()) {
        if (!QFile::exists(latest))
            QFile::rename(aside, latest);
        else
            replaceFile(aside, older);
    }
    // Written beside it, on the disk, and read back first, so a full disk or a crash never replaces a good copy with a
    // short one.
    QFile::remove(part);
    QSaveFile output(part);
    const bool written = output.open(QIODevice::WriteOnly) && output.write(data) == data.size() && output.commit();
    QFile writtenBack(part);
    if (!written || !writtenBack.open(QIODevice::ReadOnly) || writtenBack.readAll() != data) {
        writtenBack.close();
        QFile::remove(part);
        return QStringLiteral("failed");
    }
    writtenBack.close();
    // A copy still aside makes this fail, so it's never removed.
    const bool hadLatest = QFile::exists(latest);
    if (hadLatest && !QFile::rename(latest, aside)) {
        QFile::remove(part);
        return QStringLiteral("failed");
    }
    if (!QFile::rename(part, latest)) {
        if (hadLatest)
            QFile::rename(aside, latest);
        QFile::remove(part);
        return QStringLiteral("failed");
    }
    if (hadLatest)
        replaceFile(aside, older);
    return {};
}

// The older copy and one waiting aside count too, as the next save keeps them.
bool autoBackupThere(const QString &folder) {
    const QDir dir(folder);
    return !folder.isEmpty() &&
           (QFile::exists(dir.filePath(kAutoBackupName)) || QFile::exists(dir.filePath(kOlderBackupName)) ||
            QFileInfo(dir.filePath(kOlderBackupName + QStringLiteral(".next"))).isFile());
}
} // namespace

QString SettingsController::saveAutoBackup(const QUrl &folder, const QString &text) {
    return writeAutoBackup(folder.toLocalFile(), text.toUtf8());
}

bool SettingsController::hasAutoBackup(const QUrl &folder) const {
    return autoBackupThere(folder.toLocalFile());
}

QString SettingsController::readTextFile(const QUrl &url, qint64 maxBytes) const {
    const QString path = url.toLocalFile();
    if (path.isEmpty())
        return {};
    QFile input(path);
    if (input.size() > maxBytes || !input.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    // Read with the limit too, as the file can grow after the size check.
    const QByteArray data = input.read(maxBytes + 1);
    return data.size() > maxBytes ? QString() : QString::fromUtf8(data);
}

void SettingsController::copyToClipboard(const QString &text) {
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
}

bool SettingsController::copyImageToClipboard(const QImage &image) {
    auto *cb = QGuiApplication::clipboard();
    if (image.isNull() || !cb)
        return false;
    cb->setImage(image);
    return true;
}

void SettingsController::showInFolder(const QString &filePath) {
    if (filePath.isEmpty())
        return;
    const QString native = QDir::toNativeSeparators(filePath);
#if defined(Q_OS_WIN)
    QProcess::startDetached("explorer.exe", {"/select,", native});
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(filePath).absolutePath()));
#endif
}

// Off when Windows' "Show animations" is.
bool SettingsController::systemAnimations() const {
#if defined(Q_OS_WIN)
    BOOL on = TRUE;
    return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0) || on;
#else
    return true;
#endif
}

QString SettingsController::getLogFilePath() const {
    return debugLogFilePath();
}

QString SettingsController::readRecentLogs(int maxLines) const {
    if (maxLines <= 0) {
        return QString();
    }
    QFile file(debugLogFilePath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return tr("No logs available.");
    }
    const qint64 fileSize = file.size();
    if (fileSize == 0) {
        return QString();
    }
    const qint64 stepSize = qMax<qint64>(64 * 1024, static_cast<qint64>(maxLines) * 512);
    qint64 endOffset = fileSize;
    qint64 offset = qMax<qint64>(0, fileSize - stepSize);

    QStringList lines;
    while (true) {
        lines = linesBetween(file, offset, endOffset) + lines;
        if (lines.size() > maxLines)
            lines = lines.mid(lines.size() - maxLines);
        if (lines.size() >= maxLines || offset == 0)
            break;
        endOffset = offset;
        offset = qMax<qint64>(0, offset - stepSize);
    }

    return lines.join('\n');
}

void SettingsController::clearLogs() {
    QFile file(debugLogFilePath());
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        file.close();
    }
    const QString rotatedPath = debugLogFilePath() + ".1";
    if (QFile::exists(rotatedPath)) {
        QFile::remove(rotatedPath);
    }
}

void SettingsController::openLogFile() {
    const QString path = debugLogFilePath();
    if (QFileInfo::exists(path)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
}

bool SettingsController::selfCheck() {
    const bool keepsTextFraction = coerceSettingsValue(QStringLiteral("0.5"), 1).toDouble() == 0.5;
    const bool keepsNumberFraction = coerceSettingsValue(0.5, 1).toDouble() == 0.5;
    const bool keepsInteger = coerceSettingsValue(QStringLiteral("3"), 1).toInt() == 3 &&
                              coerceSettingsValue(QStringLiteral("1765812345678"), 0).toLongLong() == 1765812345678;
    const bool rejectsNaN = coerceSettingsValue(std::nan(""), 1).toInt() == 0;
    const bool readsBool = coerceSettingsValue(QStringLiteral("true"), false).toBool();
    QJSEngine engine;
    const bool savesLists =
        plainValue(QVariant::fromValue(engine.evaluate("['a']"))) == QVariant(QVariantList{QStringLiteral("a")});
    // A folder in the file's place stands in for an unreadable file.
    const QString unread = QStringLiteral("self-check-unread");
    QDir().mkpath(dataFilePath(unread));
    const bool readNothing = loadDataFile(unread, unread).isEmpty();
    QDir().rmdir(dataFilePath(unread));
    const bool keepsUnread = readNothing && !saveDataFile(unread, QStringLiteral("{}"), unread);
    QFile::remove(dataFilePath(unread));
    s_unreadData.remove(unread);

    QTemporaryDir backups;
    if (!backups.isValid()) {
        qWarning() << "Automatic backup self-check couldn't make a folder to work in";
        return false;
    }
    const QDir dir(backups.path());
    const auto contents = [&](const QString &name) {
        QFile file(dir.filePath(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("absent");
    };
    const bool savesFirst = writeAutoBackup(dir.path(), "one").isEmpty() && contents(kAutoBackupName) == "one" &&
                            contents(kOlderBackupName) == "absent";
    const bool keepsOlder = writeAutoBackup(dir.path(), "two").isEmpty() &&
                            writeAutoBackup(dir.path(), "three").isEmpty() && contents(kAutoBackupName) == "three" &&
                            contents(kOlderBackupName) == "two";
    const bool reportsMissing = writeAutoBackup(dir.filePath(QStringLiteral("unplugged")), "four") == u"missing";
    // A folder in the temporary file's place stands in for a write that fails, such as on a full disk.
    dir.mkdir(kAutoBackupName + QStringLiteral(".part"));
    const bool keepsGoodCopy = writeAutoBackup(dir.path(), "five") == u"failed" &&
                               contents(kAutoBackupName) == "three" && contents(kOlderBackupName) == "two";
    // The last copy can't step aside, so both copies stay as they were.
    QDir(dir.filePath(kAutoBackupName + QStringLiteral(".part"))).removeRecursively();
    dir.mkdir(kOlderBackupName + QStringLiteral(".next"));
    const bool keepsBothOnFailedSwap = writeAutoBackup(dir.path(), "six") == u"failed" &&
                                       contents(kAutoBackupName) == "three" && contents(kOlderBackupName) == "two";
    QDir(dir.filePath(kOlderBackupName + QStringLiteral(".next"))).removeRecursively();
    // The new copy is in place but the last one can't become the older one: it stays aside until the next save.
    QFile::remove(dir.filePath(kOlderBackupName));
    dir.mkdir(kOlderBackupName);
    const bool savesWithOlderBlocked = writeAutoBackup(dir.path(), "seven").isEmpty() &&
                                       contents(kAutoBackupName) == "seven" &&
                                       contents(kOlderBackupName + QStringLiteral(".next")) == "three";
    QDir(dir.filePath(kOlderBackupName)).removeRecursively();
    dir.mkdir(kAutoBackupName + QStringLiteral(".part"));
    const bool keepsAsideCopy = savesWithOlderBlocked && writeAutoBackup(dir.path(), "eight") == u"failed" &&
                                contents(kAutoBackupName) == "seven" && contents(kOlderBackupName) == "three" &&
                                contents(kOlderBackupName + QStringLiteral(".next")) == "absent";
    QDir(dir.filePath(kAutoBackupName + QStringLiteral(".part"))).removeRecursively();
    const auto putAside = [&](const QByteArray &text) {
        QFile file(dir.filePath(kOlderBackupName + QStringLiteral(".next")));
        return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
    };
    bool keepsOlderOnFailedRecovery = true;
#if defined(Q_OS_WIN)
    // An open file can't be replaced on Windows; elsewhere this can't be forced as cheaply, so it's left out there.
    {
        QFile held(dir.filePath(kOlderBackupName));
        keepsOlderOnFailedRecovery = putAside("six") && held.open(QIODevice::ReadOnly) &&
                                     writeAutoBackup(dir.path(), "nine") == u"failed" &&
                                     contents(kOlderBackupName) == "three" && contents(kAutoBackupName) == "seven" &&
                                     contents(kOlderBackupName + QStringLiteral(".next")) == "six";
    }
#else
    keepsOlderOnFailedRecovery = putAside("six");
#endif
    // The copy aside replaces the older one, then the save goes ahead.
    const bool recoversOverOlder = keepsOlderOnFailedRecovery && writeAutoBackup(dir.path(), "ten").isEmpty() &&
                                   contents(kAutoBackupName) == "ten" && contents(kOlderBackupName) == "seven" &&
                                   contents(kOlderBackupName + QStringLiteral(".next")) == "absent";
    const bool refusesUnrestorable =
        writeAutoBackup(dir.path(), QByteArray(SettingsController::kMaxBackupBytes + 1, 'a')) == u"failed" &&
        contents(kAutoBackupName) == "ten" && contents(kOlderBackupName) == "seven";
    // Folder names outside plain English letters.
    const QDir accented(dir.filePath(QStringLiteral("Müsik ♫ 音楽")));
    const bool keepsAccentedFolder =
        dir.mkdir(QStringLiteral("Müsik ♫ 音楽")) && writeAutoBackup(accented.path(), "a").isEmpty() &&
        writeAutoBackup(accented.path(), "b").isEmpty() && writeAutoBackup(accented.path(), "c").isEmpty() && [&] {
            QFile latestFile(accented.filePath(kAutoBackupName)), olderFile(accented.filePath(kOlderBackupName));
            return latestFile.open(QIODevice::ReadOnly) && latestFile.readAll() == "c" &&
                   olderFile.open(QIODevice::ReadOnly) && olderFile.readAll() == "b";
        }();
    const QDir waiting(dir.filePath(QStringLiteral("waiting")));
    const bool countsCopyAside = dir.mkdir(QStringLiteral("waiting")) && !autoBackupThere(waiting.path()) &&
                                 [&] {
                                     QFile aside(waiting.filePath(kOlderBackupName + QStringLiteral(".next")));
                                     return aside.open(QIODevice::WriteOnly) && aside.write("a") == 1;
                                 }() &&
                                 autoBackupThere(waiting.path()) && dir.mkdir(QStringLiteral("older")) &&
                                 [&] {
                                     QFile older(dir.filePath(QStringLiteral("older/") + kOlderBackupName));
                                     return older.open(QIODevice::WriteOnly) && older.write("a") == 1;
                                 }() &&
                                 autoBackupThere(dir.filePath(QStringLiteral("older")));
    const bool namesComputer =
        autoBackupName(QStringLiteral("Desk/Top: 1"), "a", false) == u"CassetteCat backup - DeskTop 1 ca9781.json" &&
        autoBackupName(QStringLiteral("Laptop"), "a", true) == u"CassetteCat backup - Laptop ca9781 (older).json" &&
        autoBackupName(QStringLiteral("Laptop"), "a", false) != autoBackupName(QStringLiteral("Laptop"), "b", false);
    const bool backsUp = savesFirst && keepsOlder && reportsMissing && keepsGoodCopy && keepsBothOnFailedSwap &&
                         keepsAsideCopy && keepsOlderOnFailedRecovery && recoversOverOlder && keepsAccentedFolder &&
                         countsCopyAside && namesComputer && refusesUnrestorable;
    if (!backsUp)
        qWarning() << "Automatic backup self-check failed:" << savesFirst << keepsOlder << reportsMissing
                   << keepsGoodCopy << keepsBothOnFailedSwap << keepsAsideCopy << keepsOlderOnFailedRecovery
                   << recoversOverOlder << keepsAccentedFolder << countsCopyAside << namesComputer
                   << refusesUnrestorable;
    return backsUp && keepsUnread && keepsTextFraction && keepsNumberFraction && keepsInteger && rejectsNaN &&
           readsBool && savesLists;
}

QVariantList SettingsController::languages() const {
    QVariantList languages;
    const QStringList files =
        QDir(QStringLiteral(":/i18n")).entryList({QStringLiteral("cassettecat_*.qm")}, QDir::Files);
    const QStringList offered = QStringLiteral(CASSETTECAT_OFFERED_LANGUAGES).split(QLatin1Char(','));
    for (const QString &file : files) {
        const QString code = file.mid(QStringLiteral("cassettecat_").size()).chopped(QStringLiteral(".qm").size());
        if (!offered.contains(code))
            continue;
        const QLocale locale(code);
        // Qt calls bare en "American English".
        QString name = code == QLatin1String("en") ? QStringLiteral("English") : locale.nativeLanguageName();
        if (code.contains(QLatin1Char('_')))
            name += QStringLiteral(" (%1)").arg(locale.nativeTerritoryName());
        if (!name.isEmpty())
            name[0] = name[0].toUpper();
        languages.append(QVariantMap{{QStringLiteral("code"), code}, {QStringLiteral("name"), name}});
    }
    return languages;
}

void SettingsController::setLanguage(const QString &code) {
    if (value(QStringLiteral("ui/language")).toString() == code)
        return;
    setValue(QStringLiteral("ui/language"), code);
    emit languageChanged();
}
