#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QDebug>
#include <QBasicTimer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QApplication>
#include <QFont>
#include <QIcon>
#include <QMessageBox>
#include <QMutex>
#include <QMutexLocker>
#include <QQmlApplicationEngine>
#include <QQmlIncubationController>
#include <QQmlContext>
#include <QQmlComponent>
#include <QDateTime>
#include <QDir>
#include <QProcess>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QScopeGuard>
#include <QSize>
#include <QStandardPaths>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QUuid>
#include <QVariantList>
#include <QThread>
#include <QLocale>
#include <QTranslator>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#include <QFontDatabase>

#include "smtc_controller.h"
#include "mpris_controller.h"
#include "global_shortcut_controller.h"
#include "tray_controller.h"
#include "window_frame.h"

#include "app_paths.h"
#include "app_settings.h"
#include "credential_vault.h"
#include "discord_presence.h"
#include "remote_control.h"
#include "speakers.h"
#include "stream_relay.h"
#include "image_cache.h"
#include "library_controller.h"
#include "library_scanner.h"
#include "player_controller.h"
#include "services_controller.h"
#include "streaming.h"
#include "self_check.h"
#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <appmodel.h>
#endif

namespace {

#ifdef CASSETTECAT_DEV_BUILD
constexpr auto kApplicationName = "CassetteCat Dev";
constexpr auto kInstanceServerName = "CassetteCat.Desktop.Dev.Instance";
#else
constexpr auto kApplicationName = "CassetteCat";
constexpr auto kInstanceServerName = "CassetteCat.Desktop.Instance";
#endif
constexpr qint64 kMaxDebugLogBytes = 1024 * 1024;
QMutex gDebugLogMutex;
QString gDebugLogPath;
#ifdef _WIN32
#ifdef CASSETTECAT_DEV_BUILD
constexpr auto kInstanceMutexName = L"CassetteCat.AudioEngine.Desktop.Dev.InstanceMutex";
constexpr auto kAppUserModelId = L"CassetteCat.AudioEngine.Desktop.Dev.App";
#else
// The installer checks this to see if the app is running.
constexpr auto kInstanceMutexName = L"CassetteCat.AudioEngine.Desktop.InstanceMutex";
constexpr auto kAppUserModelId = L"CassetteCat.AudioEngine.Desktop.App";
#endif
#endif

// The Microsoft Store delivers MSIX updates itself.
bool installedFromStore() {
#ifdef Q_OS_WIN
    UINT32 length = 0;
    return GetCurrentPackageFullName(&length, nullptr) == ERROR_INSUFFICIENT_BUFFER;
#else
    return false;
#endif
}

bool notifyRunningInstance(const QString &serverName, const QString &openPath = {}) {
    QLocalSocket socket;
    socket.connectToServer(serverName);
    if (!socket.waitForConnected(200)) {
        if (socket.error() != QLocalSocket::ServerNotFoundError)
            qWarning() << "Instance handoff connection failed:" << socket.errorString();
        return false;
    }
    QJsonObject request{{"action", "activate"}};
    if (!openPath.isEmpty())
        request.insert("path", openPath);
    socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
    const bool written = socket.waitForBytesWritten(200);
    if (!written)
        qWarning() << "Instance handoff write failed:" << socket.errorString();
    return written;
}

enum class InstanceStartResult {
    Started,
    HandedOff,
    Unavailable,
};

InstanceStartResult startInstanceServer(QLocalServer &server, const QString &serverName, const QString &openPath = {}) {
#ifndef Q_OS_WIN
    server.setSocketOptions(QLocalServer::UserAccessOption);
#endif
    // Asked first, as listening on Linux and macOS takes the name over from a running copy.
    if (notifyRunningInstance(serverName, openPath))
        return InstanceStartResult::HandedOff;

    QLocalServer::removeServer(serverName);
    if (server.listen(serverName))
        return InstanceStartResult::Started;

    qWarning() << "Single-instance server unavailable:" << server.errorString();
    return InstanceStartResult::Unavailable;
}

bool singleInstanceSelfCheck() {
    const QString name =
        QString::fromLatin1(kInstanceServerName) + ".self-check." + QString::number(QCoreApplication::applicationPid());
    QLocalServer::removeServer(name);
    QLocalServer primary;
    if (startInstanceServer(primary, name) != InstanceStartResult::Started)
        return false;

    auto secondStart = InstanceStartResult::Unavailable;
    const std::unique_ptr<QThread> secondCopy(QThread::create([&] {
        QLocalServer second;
        secondStart = startInstanceServer(second, name, QStringLiteral("song.flac"));
    }));
    secondCopy->start();
    // On Windows a write only finishes once it's read.
    const bool received = primary.waitForNewConnection(1000) && primary.nextPendingConnection()->waitForReadyRead(1000);
    secondCopy->wait();
    const bool handedOff = received && secondStart == InstanceStartResult::HandedOff;

    primary.close();
    QLocalServer::removeServer(name);
    return handedOff;
}

void activateWindow(QQuickWindow *window) {
    if (!window)
        return;
    // Main.qml remembers the maximized state before hiding.
    if (!window->isVisible() || window->visibility() == QWindow::Minimized)
        QMetaObject::invokeMethod(window, "restoreWindow");
#ifdef Q_OS_WIN
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (hwnd) {
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        } else {
            ShowWindow(hwnd, SW_SHOW);
        }
        SetForegroundWindow(hwnd);
    }
#endif
    window->raise();
    window->requestActivate();
}

void rotateDebugLogIfNeeded(qint64 incomingBytes) {
    if (gDebugLogPath.isEmpty() || QFileInfo(gDebugLogPath).size() + incomingBytes <= kMaxDebugLogBytes)
        return;

    const QString rotatedPath = gDebugLogPath + ".1";
    QFile::remove(rotatedPath);
    // Something else may hold the log open.
    if (!QFile::rename(gDebugLogPath, rotatedPath))
        QFile::resize(gDebugLogPath, 0);
}

void initializeDebugLog() {
    QMutexLocker locker(&gDebugLogMutex);
    gDebugLogPath = debugLogFilePath();
    rotateDebugLogIfNeeded(0);
}

void writeDebugLog(QtMsgType, const QMessageLogContext &, const QString &message) {
    QMutexLocker locker(&gDebugLogMutex);
    const QString redacted = CredentialVault::redactSecrets(message);
    std::cerr << redacted.toStdString() << std::endl;
    if (gDebugLogPath.isEmpty())
        return;

    const QByteArray time = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz ").toUtf8();
    QByteArray line;
    for (const QString &part : redacted.trimmed().split('\n'))
        line += time + part.toUtf8() + '\n';
    rotateDebugLogIfNeeded(line.size());

    QFile logFile(gDebugLogPath);
    if (logFile.open(QIODevice::WriteOnly | QIODevice::Append))
        logFile.write(line);
}

struct Fonts {
    QString display = "Space Grotesk";
    QString body = "IBM Plex Sans";
    QString mono = "IBM Plex Mono";
};

Fonts loadBundledFonts() {
    Fonts fonts;
    // One file per weight: Qt on Windows draws variable fonts at their default weight.
    const struct FontEntry {
        QString path;
        QString *targetFamily;
    } fontEntries[] = {{":/qt/qml/CassetteCat/fonts/space_grotesk_regular.ttf", &fonts.display},
                       {":/qt/qml/CassetteCat/fonts/space_grotesk_light.ttf", nullptr},
                       {":/qt/qml/CassetteCat/fonts/space_grotesk_medium.ttf", nullptr},
                       {":/qt/qml/CassetteCat/fonts/space_grotesk_semibold.ttf", nullptr},
                       {":/qt/qml/CassetteCat/fonts/space_grotesk_bold.ttf", nullptr},
                       {":/qt/qml/CassetteCat/fonts/ibm_plex_sans_regular.ttf", &fonts.body},
                       {":/qt/qml/CassetteCat/fonts/ibm_plex_sans_medium.ttf", nullptr},
                       {":/qt/qml/CassetteCat/fonts/ibm_plex_sans_semibold.ttf", nullptr},
                       {":/qt/qml/CassetteCat/fonts/ibm_plex_sans_bold.ttf", nullptr},
                       {":/qt/qml/CassetteCat/fonts/ibm_plex_mono_regular.ttf", &fonts.mono},
                       {":/qt/qml/CassetteCat/fonts/ibm_plex_mono_semibold.ttf", nullptr},
                       {":/qt/qml/CassetteCat/fonts/silkscreen_regular.ttf", nullptr}};

    for (const auto &entry : fontEntries) {
        int id = QFontDatabase::addApplicationFont(entry.path);
        if (id >= 0) {
            const QStringList families = QFontDatabase::applicationFontFamilies(id);
            if (!families.isEmpty() && entry.targetFamily) {
                *entry.targetFamily = families.first();
            }
            qWarning().noquote() << "FONT_LOAD:" << entry.path << "id=" << id << "families=" << families;
        } else {
            qWarning().noquote() << "FONT_LOAD_FAIL:" << entry.path;
        }
    }
    return fonts;
}

QString fileToOpen(const QStringList &arguments) {
    for (const QString &argument : arguments.mid(1)) {
        for (const QString &path : {argument, QUrl(argument).toLocalFile()}) {
            const QFileInfo candidate(path);
            if (!path.isEmpty() && candidate.exists())
                return candidate.absoluteFilePath();
        }
    }
    return {};
}

bool checkFileToOpen() {
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("100% \u0938\u0902\u0917\u0940\u0924.mp3"));
    QFile song(path);
    return song.open(QIODevice::WriteOnly) && fileToOpen({"app", "--flag", path}) == path &&
           fileToOpen({"app", QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded())}) == path;
}

// Main.qml's restartApp() exits with it.
constexpr int kRestartExitCode = 64;

// Pages are drawn for a 1280 x 800 screen. Steps of an eighth keep text and thin lines sharp.
double layoutScale(double screenWidth, double screenHeight) {
    const double fit = std::min(screenWidth / 1280, screenHeight / 800);
    return std::clamp(std::round(fit * 8) / 8, 0.875, 1.25);
}

bool checkLayoutScale() {
    return layoutScale(1280, 800) == 1 && layoutScale(1366, 768) == 1 && layoutScale(1280, 720) == 0.875 &&
           layoutScale(1024, 640) == 0.875 && layoutScale(1920, 1080) == 1.25 && layoutScale(3840, 2160) == 1.25;
}

// A QML error, such as a handler for a removed signal, stops startup.
bool qmlSelfCheck() {
    QQmlEngine engine;
    bool ok = true;
    const QDir folder(QStringLiteral(":/qt/qml/CassetteCat/qml"));
    const QStringList files = folder.entryList({QStringLiteral("*.qml")}, QDir::Files);
    for (const QString &file : files) {
        const QQmlComponent component(&engine, QUrl(QStringLiteral("qrc") + folder.filePath(file)));
        if (component.isReady())
            continue;
        qWarning().noquote() << "[QML] self-check failed:" << file << component.errorString();
        ok = false;
    }
    return ok && !files.isEmpty();
}

bool runAllSelfChecks() {
    SelfCheck check("App");
    check.expect(checkFileToOpen(), "opens a file given by path or link");
    check.expect(checkLayoutScale(), "layout scale");
    check.expect(scanSelfCheck(), "library scan");
    check.expect(SettingsController::selfCheck(), "settings");
    check.expect(LibraryController::selfCheck(), "library controller");
    check.expect(streaming::runSelfChecks(), "streaming");
    check.expect(GlobalShortcutController::selfCheck(), "global shortcuts");
    check.expect(ServicesController::selfCheck(), "services");
    check.expect(PlayerController::selfCheck(), "player");
    check.expect(MprisController::selfCheck(), "mpris");
    check.expect(DiscordPresence::selfCheck(), "discord presence");
    check.expect(RemoteControlServer::selfCheck(), "remote control");
    check.expect(SpeakerController::selfCheck(), "speakers");
    check.expect(StreamRelay::selfCheck(), "stream relay");
    QSize labelSize;
    const QString bundledLabel = QStringLiteral("0.5/qrc:/qt/qml/CassetteCat/assets/cassettecat_icon.png");
    check.expect(!CoverImageProvider().requestImage(bundledLabel, &labelSize, QSize(0, 0)).isNull(), "bundled cover");
    check.expect(singleInstanceSelfCheck(), "single instance");
    check.expect(qmlSelfCheck(), "every QML file loads");
    return check.passed();
}

std::optional<int> runSelfCheck(int argc, char *argv[]) {
    if (argc != 2)
        return std::nullopt;
    const char *flag = argv[1];
    const std::pair<const char *, bool (*)()> checks[] = {
        {"--single-instance-self-check", singleInstanceSelfCheck},
        {"--library-self-check", [] { return scanSelfCheck() && LibraryController::selfCheck(); }},
        {"--services-self-check", ServicesController::selfCheck},
        {"--player-self-check", PlayerController::selfCheck},
        {"--streaming-self-check", [] { return streaming::runSelfChecks(); }},
        {"--vault-self-check", [] { return streaming::runSelfChecks(true); }},
        {"--self-check", runAllSelfChecks},
    };
    for (const auto &[name, run] : checks) {
        if (std::strcmp(flag, name) != 0)
            continue;
        // Keeps check output out of the user's data.
        QStandardPaths::setTestModeEnabled(true);
        return run() ? 0 : 1;
    }
    return std::nullopt;
}

#ifdef Q_OS_MACOS
// Cmd+Q closes every window first, so the window learns it's a real quit before hiding.
class MacQuitFilter : public QObject {
  public:
    MacQuitFilter(QObject *window, QObject *parent) : QObject(parent), m_window(window) {}
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == qApp && event->type() == QEvent::Quit)
            QMetaObject::invokeMethod(m_window, "quitApp");
        return false;
    }

  private:
    QObject *m_window;
};
#endif

QIcon bundledAppIcon() {
    QIcon icon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256})
        icon.addFile(":/qt/qml/CassetteCat/assets/cassettecat_icon.png", QSize(size, size));
    return icon;
}
} // namespace

#ifdef Q_OS_WIN
static void setupWindowsFrameless(QQuickWindow *window) {
    if (!window)
        return;
    HWND hwnd = (HWND)window->winId();
    if (!hwnd)
        return;

    // Windows 10 before 20H1 uses the older attribute number.
    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(hwnd, 19 /* DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1 */, &darkMode, sizeof(darkMode));
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &darkMode, sizeof(darkMode));

    // DWM needs a one-pixel extension to composite a frameless window.
    MARGINS margins = {1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    // Matching the background stops Windows 11 drawing a light border.
    COLORREF borderColor = RGB(0, 0, 0);
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &borderColor, sizeof(borderColor));

    // Frameless windows are square unless they ask.
    const int roundCorners = 2 /* DWMWCP_ROUND */;
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &roundCorners, sizeof(roundCorners));

    // Snap needs a sizable, captioned window; WindowFrame hides both.
    SetWindowLongPtr(hwnd, GWL_STYLE, GetWindowLongPtr(hwnd, GWL_STYLE) | WS_THICKFRAME | WS_CAPTION);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void registerWindowsAppIdentity() {
    const QString shortcutPath =
        QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation) + '/' + kApplicationName + ".lnk";
    IShellLinkW *shellLink = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void **>(&shellLink))))
        return;
    const std::wstring target = QCoreApplication::applicationFilePath().toStdWString();
    const std::wstring shortcut = shortcutPath.toStdWString();
    shellLink->SetPath(target.c_str());
    shellLink->SetDescription(L"CassetteCat music player");
    IPropertyStore *properties = nullptr;
    if (SUCCEEDED(shellLink->QueryInterface(IID_PPV_ARGS(&properties)))) {
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(InitPropVariantFromString(kAppUserModelId, &value))) {
            properties->SetValue(PKEY_AppUserModel_ID, value);
            PropVariantClear(&value);
        }
        const PROPERTYKEY toastActivator = {
            {0x9f4c2855, 0x9f79, 0x4b39, {0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3}}, 26};
        if (SUCCEEDED(InitPropVariantFromCLSID(toastActivatorId(), &value))) {
            properties->SetValue(toastActivator, value);
            PropVariantClear(&value);
        }
        properties->Commit();
        properties->Release();
    }
    IPersistFile *persist = nullptr;
    if (SUCCEEDED(shellLink->QueryInterface(IID_PPV_ARGS(&persist)))) {
        persist->Save(shortcut.c_str(), TRUE);
        persist->Release();
    }
    shellLink->Release();
}

#endif

static void showMainWindow(QQuickWindow *window, bool startMinimized, SmtcController &smtc, const QIcon &icon) {
#ifdef Q_OS_WIN
    window->setIcon(icon);
    if (startMinimized) {
        window->create();
        setupWindowsFrameless(window);
        smtc.initialize(static_cast<quintptr>(window->winId()));
    } else {
        window->setVisible(true);
        setupWindowsFrameless(window);
        smtc.initialize(static_cast<quintptr>(window->winId()));
        activateWindow(window);
    }
#else
    if (startMinimized) {
        window->create();
    } else {
        window->setVisible(true);
    }
#ifdef Q_OS_MACOS
    smtc.initialize(0);
#endif
#endif
}

// English plurals come from the English file, used as fallback too. Empty follows the system.
static void loadLanguage(QTranslator &translator, const QString &code) {
    QCoreApplication::removeTranslator(&translator);
    const QLocale locale = code.isEmpty() ? QLocale() : QLocale(code);
    if (translator.load(locale, QStringLiteral("cassettecat"), QStringLiteral("_"), QStringLiteral(":/i18n")) ||
        translator.load(QStringLiteral("cassettecat_en"), QStringLiteral(":/i18n")))
        QCoreApplication::installTranslator(&translator);
}

namespace {
// Multiplies the system's display scale, so choosing a larger one still makes the app larger.
double interfaceScale() {
    const double chosen = SettingsController::globalValue(QStringLiteral("ui/scale")).toDouble();
    if (chosen >= 50 && chosen <= 200)
        return chosen / 100;
#ifdef Q_OS_WIN
    const double windowsScale = double(GetDpiForSystem()) / USER_DEFAULT_SCREEN_DPI;
    return layoutScale(GetSystemMetrics(SM_CXSCREEN) / windowsScale, GetSystemMetrics(SM_CYSCREEN) / windowsScale);
#else
    return 1;
#endif
}

void prepareProcess() {
#ifdef Q_OS_WIN
    SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);
    // A flip-model swap chain waits on the compositor each resize, so edge drags stutter.
    if (!qEnvironmentVariableIsSet("QT_D3D_NO_FLIP"))
        qputenv("QT_D3D_NO_FLIP", "1");
#endif

    QSurfaceFormat surfaceFormat = QSurfaceFormat::defaultFormat();
    surfaceFormat.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(surfaceFormat);
    // Frees CPU copies after upload; the pixmap cache can rebuild them after tray release.
    if (!qEnvironmentVariableIsSet("QSG_TRANSIENT_IMAGES"))
        qputenv("QSG_TRANSIENT_IMAGES", "1");
}

// Windows passes argv in the system code page, mangling other scripts.
QStringList commandLineArguments(int argc, char *argv[]) {
    QStringList arguments;
#ifdef Q_OS_WIN
    Q_UNUSED(argv)
    LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 0; wide && i < argc; ++i)
        arguments.append(QString::fromWCharArray(wide[i]));
    LocalFree(wide);
#else
    for (int i = 0; i < argc; ++i)
        arguments.append(QString::fromLocal8Bit(argv[i]));
#endif
    return arguments;
}

std::optional<int> scanLibraryCommand(const QStringList &arguments) {
    if (arguments.size() < 3 || arguments.at(1) != "--scan-library")
        return std::nullopt;
    const QVariantList tracks = scanTracks(arguments.at(2), arguments.mid(3));
    // After the scan, so a drive unplugged midway isn't read as fewer songs.
    if (!QFileInfo(arguments.at(2)).isDir())
        return 1;
    std::cout << QJsonDocument::fromVariant(tracks).toJson(QJsonDocument::Compact).constData();
    return 0;
}

#ifdef _WIN32
// The running instance can take seconds to answer while starting.
bool handOffToRunningInstance(const QString &openPath) {
    // Windows only lets it come forward if the foreground process allows.
    AllowSetForegroundWindow(ASFW_ANY);
    constexpr int maxHandoffRetries = 20;
    for (int attempt = 0; attempt < maxHandoffRetries; ++attempt) {
        if (notifyRunningInstance(QString::fromLatin1(kInstanceServerName), openPath))
            return true;
        if (attempt + 1 < maxHandoffRetries)
            QThread::msleep(250);
    }
    qWarning() << "Existing instance detected, but handoff notification failed.";
    return false;
}

std::optional<int> handOffIfAlreadyRunning(const QString &openPath, HANDLE &instanceMutex) {
    SetLastError(0);
    instanceMutex = CreateMutexW(nullptr, FALSE, kInstanceMutexName);
    if (!instanceMutex || GetLastError() != ERROR_ALREADY_EXISTS)
        return std::nullopt;
    return handOffToRunningInstance(openPath) ? 0 : 1;
}
#endif

std::optional<int> startHandoffServer(QLocalServer &server, const QString &openPath) {
    switch (startInstanceServer(server, QString::fromLatin1(kInstanceServerName), openPath)) {
    case InstanceStartResult::HandedOff:
        return 0;
    case InstanceStartResult::Unavailable:
        qWarning() << "Proceeding without single-instance handoff server.";
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

QIcon trayIconFor(const QIcon &appIcon) {
#ifdef Q_OS_MACOS
    // The menu bar wants a template image that macOS tints.
    Q_UNUSED(appIcon);
    QIcon icon(QStringLiteral(":/qt/qml/CassetteCat/qml/icons/logo.svg"));
    icon.setIsMask(true);
    return icon;
#else
    return appIcon;
#endif
}

void reportStartupFailure() {
    qCritical() << "FATAL: engine.rootObjects() is empty after loading Main module!";
    QMessageBox::critical(nullptr, QStringLiteral("CassetteCat"),
                          QCoreApplication::translate("main", "CassetteCat couldn't start. The log may say why:\n%1")
                              .arg(QDir::toNativeSeparators(debugLogFilePath())));
}

bool startsInTray(const SettingsController &settings, const TrayController &tray) {
    return settings.value(QStringLiteral("ui/startMinimizedToTray"), false).toBool() && tray.available();
}

void acceptInstanceHandoffs(QLocalServer &server, const std::function<void(const QString &)> &handOff) {
    const auto serve = [handOff](QLocalSocket *socket) {
        const auto processRequest = [handOff, socket] {
            const QString path = QJsonDocument::fromJson(socket->readAll()).object().value("path").toString();
            qInfo() << "Instance handoff received:" << path;
            handOff(path);
            socket->disconnectFromServer();
        };
        QObject::connect(socket, &QLocalSocket::readyRead, socket, processRequest);
        QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        if (socket->bytesAvailable())
            processRequest();
    };
    const auto acceptPending = [&server, serve] {
        while (QLocalSocket *socket = server.nextPendingConnection())
            serve(socket);
    };
    QObject::connect(&server, &QLocalServer::newConnection, &server, acceptPending);
    acceptPending();
}

QString localFileFromUri(const QString &uri) {
    const QUrl url(uri);
    const QFileInfo file(url.toLocalFile());
    return url.isLocalFile() && file.exists() && file.isFile() ? file.filePath() : QString();
}

void logQmlWarnings(const QList<QQmlError> &warnings) {
    for (const auto &w : warnings)
        qWarning() << "QML warning:" << w.toString();
}

// The window's own controller gave so little per frame that a 0.4 s page took 6 s.
class PageIncubator : public QObject, public QQmlIncubationController {
  protected:
    void incubatingObjectCountChanged(int count) override {
        if (count == 0)
            m_timer.stop();
        else if (!m_timer.isActive())
            m_timer.start(kFrameMs, Qt::PreciseTimer, this);
    }
    void timerEvent(QTimerEvent *) override {
        incubateFor(kSliceMs);
    }

  private:
    static constexpr int kFrameMs = 16;
    static constexpr int kSliceMs = 8;
    QBasicTimer m_timer;
};

QQuickWindow *firstWindow(const QQmlApplicationEngine &engine) {
    for (QObject *root : engine.rootObjects()) {
        if (auto *window = qobject_cast<QQuickWindow *>(root))
            return window;
    }
    return nullptr;
}

#ifdef Q_OS_MACOS
// Mac apps keep running when closed; clicking the Dock icon brings the window back.
void followMacWindowConventions(QApplication &app, QQuickWindow *mainWindow) {
    app.installEventFilter(new MacQuitFilter(mainWindow, &app));
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app, [mainWindow](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            return;
        for (const QWindow *window : QGuiApplication::topLevelWindows())
            if (window->isVisible())
                return;
        activateWindow(mainWindow);
    });
}
#endif
} // namespace

int main(int argc, char *argv[]) {
    // Destroyed last, so the new copy finds no running one to hand over to.
    QString installer;
    QStringList installerArguments;
    QString reopenProgram;
    const auto startNext = qScopeGuard([&] {
        if (!installer.isEmpty() && QProcess::startDetached(installer, installerArguments))
            return;
        if (!reopenProgram.isEmpty())
            QProcess::startDetached(reopenProgram, {});
    });
    qInstallMessageHandler(writeDebugLog);
    // It uses globals that are gone after quit.
    std::atexit([] { qInstallMessageHandler(nullptr); });

    // Before a scan, which finds saved details by these.
    QCoreApplication::setOrganizationName("CassetteCat");
    QCoreApplication::setApplicationName(kApplicationName);
    if (const std::optional<int> result = scanLibraryCommand(commandLineArguments(argc, argv)))
        return *result;

    prepareProcess();
    const bool scaleGiven = qEnvironmentVariableIsSet("QT_SCALE_FACTOR");
    if (!scaleGiven)
        qputenv("QT_SCALE_FACTOR", QByteArray::number(interfaceScale()));
    QApplication app(argc, argv);
    // Programs opened from here would inherit it.
    if (!scaleGiven)
        qunsetenv("QT_SCALE_FACTOR");
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle("Basic");
    QCoreApplication::setApplicationVersion(QStringLiteral(CASSETTECAT_VERSION));
    // Wayland matches the desktop file by this, for the dock icon and name.
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.samyyy2311.CassetteCat"));
    initializeDebugLog();
    QTranslator translator;
#ifdef Q_OS_WIN
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
#endif

    const Fonts fonts = loadBundledFonts();

    if (const std::optional<int> result = runSelfCheck(argc, argv))
        return *result;
#ifdef Q_OS_WIN
    registerWindowsAppIdentity();
#endif

    const QString openPath = fileToOpen(QCoreApplication::arguments());

    QLocalServer instanceServer;
#ifdef _WIN32
    HANDLE instanceMutex = nullptr;
    if (const std::optional<int> result = handOffIfAlreadyRunning(openPath, instanceMutex))
        return *result;
#endif
    if (const std::optional<int> result = startHandoffServer(instanceServer, openPath))
        return *result;

    QQuickWindow *mainWindow = nullptr;

    const QIcon appIcon = bundledAppIcon();
    app.setWindowIcon(appIcon);

    QFont defaultFont(fonts.display);
    defaultFont.setStyleHint(QFont::SansSerif);
    app.setFont(defaultFont);

    LibraryController library(&app);
    StreamingController streaming(settingsFilePath(), &app);
    PlayerController player(&app, &streaming);
    PreviewPlayer previewPlayer(&player, &streaming, &app);
    ServicesController services(&app);
    QObject::connect(&services, &ServicesController::lyricsSaved, &library, &LibraryController::addLyrics);
    services.setArtistSongTitles([&library](const QString &artist) { return library.songTitlesBy(artist); });
    SettingsController appSettings(&app);
    loadLanguage(translator, appSettings.value(QStringLiteral("ui/language")).toString());
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&appSettings]() {
        qInfo() << "APP_ABOUT_TO_QUIT: app is exiting";
        appSettings.sync();
    });
    SmtcController smtc(&player, &app);
    smtc.setCoverLookup([&streaming](const QString &filePath) { return streaming.remoteArtwork(filePath); });
    QObject::connect(&streaming, &StreamingController::remoteArtChanged, &smtc, &SmtcController::refreshCover);
    // A server song restored at launch gets its cover's address only once its library loads.
    QObject::connect(&streaming, &StreamingController::remoteLibraryLoadingChanged, &smtc, [&] {
        if (!streaming.remoteLibraryLoading())
            smtc.refreshCover();
    });
    MprisController mpris(&player, &app);
    mpris.setCoverLookup([&streaming](const QString &filePath) { return streaming.remoteArtwork(filePath); });
    QObject::connect(&streaming, &StreamingController::remoteArtChanged, &mpris, &MprisController::refreshCover);
    QObject::connect(&streaming, &StreamingController::remoteLibraryLoadingChanged, &mpris, [&] {
        if (!streaming.remoteLibraryLoading())
            mpris.refreshCover();
    });
    DiscordPresence discord(&player, &app);
    RemoteControlServer phoneRemote(&player, &library, &app);
    phoneRemote.setCoverLookup([&streaming](const QString &filePath) { return streaming.remoteArtwork(filePath); });
    QObject::connect(&streaming, &StreamingController::remoteArtChanged, &phoneRemote,
                     &RemoteControlServer::coversArrived);
    // A queue sent before the library loaded has no cover addresses to fetch from until it has.
    QObject::connect(&streaming, &StreamingController::remoteLibraryLoadingChanged, &phoneRemote, [&] {
        if (!streaming.remoteLibraryLoading())
            phoneRemote.coversArrived();
    });
    SpeakerController speakers(&streaming, &app);
    player.setSpeakers(&speakers);
    // Otherwise the speaker keeps playing a song this computer no longer serves.
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &speakers, [&speakers] { speakers.leaveBeforeQuit(); });
    GlobalShortcutController globalShortcuts(&app);
    TrayController tray(trayIconFor(appIcon), &app);

    const auto openExternalPath = [&](const QString &path) {
        const QVariantList tracks = library.openPaths({path});
        if (!tracks.isEmpty())
            player.requestPlayback(tracks, 0);
    };

    QObject::connect(&mpris, &MprisController::openUriRequested, [&](const QString &uri) {
        if (const QString path = localFileFromUri(uri); !path.isEmpty())
            openExternalPath(path);
    });
    QObject::connect(&mpris, &MprisController::raiseRequested, [&]() { activateWindow(mainWindow); });
    mpris.initialize();

    acceptInstanceHandoffs(instanceServer, [&](const QString &path) {
        if (!path.isEmpty())
            openExternalPath(path);
        activateWindow(mainWindow);
    });
    // Before the engine, so it outlives QML on quit.
    WindowFrame windowFrame;
    PageIncubator pageIncubator;
    QQmlApplicationEngine engine;
    engine.setIncubationController(&pageIncubator);
    engine.rootContext()->setContextProperty("displayFontFamily", fonts.display);
    engine.rootContext()->setContextProperty("bodyFontFamily", fonts.body);
    engine.rootContext()->setContextProperty("monoFontFamily", fonts.mono);
    engine.rootContext()->setContextProperty("library", &library);
    engine.rootContext()->setContextProperty("streaming", &streaming);
    engine.rootContext()->setContextProperty("player", &player);
    engine.rootContext()->setContextProperty("previewPlayer", &previewPlayer);
    engine.rootContext()->setContextProperty("services", &services);
    engine.rootContext()->setContextProperty("appSettings", &appSettings);
    engine.rootContext()->setContextProperty("installedFromStore", installedFromStore());
    engine.rootContext()->setContextProperty("smtc", &smtc);
    engine.rootContext()->setContextProperty("windowFrame", &windowFrame);
    engine.rootContext()->setContextProperty("mpris", &mpris);
    engine.rootContext()->setContextProperty("discord", &discord);
    engine.rootContext()->setContextProperty("phoneRemote", &phoneRemote);
    engine.rootContext()->setContextProperty("speakers", &speakers);
    engine.rootContext()->setContextProperty("globalShortcuts", &globalShortcuts);
    engine.rootContext()->setContextProperty("tray", &tray);
    engine.addImageProvider("cover", new CoverImageProvider);

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [](const QUrl &url) {
            qWarning() << "Failed to create QML root object from URL:" << url;
            QCoreApplication::exit(-1);
        },
        Qt::QueuedConnection);
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, logQmlWarnings);

    QObject::connect(&appSettings, &SettingsController::languageChanged, &engine, [&] {
        loadLanguage(translator, appSettings.value(QStringLiteral("ui/language")).toString());
        engine.retranslate();
    });
    engine.loadFromModule("CassetteCat", "Main");
    // After the first pass this only reads headers.
    QThreadPool::globalInstance()->start(shrinkOversizedCachedImages);
    if (engine.rootObjects().isEmpty()) {
        reportStartupFailure();
        return 1;
    }

    mainWindow = firstWindow(engine);
    if (mainWindow) {
        // Hidden in the tray, the window gives its graphics memory back.
        mainWindow->setPersistentGraphics(false);
    }
    if (mainWindow)
        showMainWindow(mainWindow, startsInTray(appSettings, tray), smtc, appIcon);
#ifdef Q_OS_MACOS
    followMacWindowConventions(app, mainWindow);
#endif

    if (!openPath.isEmpty())
        openExternalPath(openPath);

    // Windows would stop an update partway while it shuts down. Stays set if the shutdown is cancelled,
    // so a restart asked for later ignores it.
    bool sessionEnding = false;
    QObject::connect(&app, &QGuiApplication::commitDataRequest, [&sessionEnding] { sessionEnding = true; });

    const int result = app.exec();
    qInfo() << "APP_EXEC_RETURNED:" << result;
#ifdef _WIN32
    CloseHandle(instanceMutex);
#endif
    const bool restarting = result == kRestartExitCode;
    if (restarting)
        reopenProgram = QCoreApplication::applicationFilePath();
    if (restarting || !sessionEnding) {
        installer = services.updateInstaller();
        installerArguments = {restarting ? "/SILENT" : "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"};
        if (restarting)
            installerArguments.append("/RELAUNCH=1");
    }
    return restarting ? 0 : result;
}
