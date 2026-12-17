#include "app_settings.h"

#include "app_paths.h"

#include <cmath>
#include <optional>

#include <QClipboard>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QLocale>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>
#include <QMutexLocker>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

QString dataFilePath(const QString &name) {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/" + name + ".json";
}

// QSettings reads INI values back as text, so a switch can come back as "true" or "1".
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

// QML passes whole-number defaults such as 1.0 as int, so keep a stored fraction.
QVariant wholeOrFraction(const QVariant &val) {
    bool isNumber = false;
    const double number = val.toDouble(&isNumber);
    if (isNumber && !std::isfinite(number))
        return 0;
    if (isNumber && number != std::floor(number))
        return number;
    // A time in milliseconds doesn't fit an int, and toInt() cuts it short without saying so.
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
    // What's being saved was built without the data already there, so it would replace all of it.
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

// QSettings writes the file itself once the event loop is idle, so changes made together are saved in one write.
// Forcing a write for every value rewrote the whole file each time, which stalled resizing and song changes.
void SettingsController::setValue(const QString &key, const QVariant &value) {
    QMutexLocker locker(&m_mutex);
    m_settings.setValue(key, value);
}

void SettingsController::setValues(const QVariantMap &values) {
    QMutexLocker locker(&m_mutex);
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        m_settings.setValue(it.key(), it.value());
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

// Written whole or not at all, so a failed save leaves no half-written file.
bool SettingsController::saveImage(const QUrl &url, const QImage &image) {
    const QString path = url.toLocalFile();
    if (path.isEmpty())
        return false;
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly) && image.save(&output, "PNG") && output.commit();
}

QString SettingsController::readTextFile(const QUrl &url, qint64 maxBytes) const {
    const QString path = url.toLocalFile();
    if (path.isEmpty())
        return {};
    QFile input(path);
    if (input.size() > maxBytes || !input.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    // Read with the limit too, as the file can grow after its size was checked.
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

// Off when Windows' "Show animations" is, which people turn off when motion bothers them.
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
    // A folder in the file's place stands in for a file that exists but can't be opened.
    const QString unread = QStringLiteral("self-check-unread");
    QDir().mkpath(dataFilePath(unread));
    const bool readNothing = loadDataFile(unread, unread).isEmpty();
    QDir().rmdir(dataFilePath(unread));
    const bool keepsUnread = readNothing && !saveDataFile(unread, QStringLiteral("{}"), unread);
    QFile::remove(dataFilePath(unread));
    s_unreadData.remove(unread);
    return keepsUnread && keepsTextFraction && keepsNumberFraction && keepsInteger && rejectsNaN && readsBool;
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
        // Qt names English with no country "American English"; the source language is just English here.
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
