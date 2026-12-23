#include "tray_controller.h"

#ifdef Q_OS_WIN
#include <malloc.h>
#include <windows.h>
#include <appmodel.h>
#include <shobjidl.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Notifications.h>
#elif defined(__GLIBC__)
#include <malloc.h>
#endif

#include <QAction>
#include <QCoreApplication>
#include <QCursor>
#include <QDebug>
#include <QFileInfo>
#include <QMenu>
#include <QPointer>
#include <QQmlEngine>
#include <QSystemTrayIcon>
#include <QUrl>
#include <QUuid>

QUuid toastActivatorId() {
#ifdef CASSETTECAT_DEV_BUILD
    return QUuid(QStringLiteral("06029372-f06d-433e-ac2d-76562a16ceed"));
#else
    return QUuid(QStringLiteral("b9fcef0f-e504-414f-9e33-9d9fed843c9e"));
#endif
}

#ifdef Q_OS_WIN
namespace {
using namespace winrt::Windows::UI::Notifications;

// The Store app already has an identity, and giving it another fails.
bool isStoreApp() {
    UINT32 length = 0;
    return GetCurrentPackageFullName(&length, nullptr) == ERROR_INSUFFICIENT_BUFFER;
}

winrt::hstring appId() {
    PWSTR id = nullptr;
    winrt::check_hresult(GetCurrentProcessExplicitAppUserModelID(&id));
    const winrt::hstring result(id);
    CoTaskMemFree(id);
    return result;
}

// MinGW has no header for this one.
constexpr GUID kNotificationActivationCallback = {
    0x53e31837, 0x6600, 0x4a81, {0x93, 0x95, 0x75, 0xcf, 0xfe, 0x74, 0x6f, 0x94}};

struct NotificationActivationCallback : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Activate(LPCWSTR appId, LPCWSTR arguments, const void *inputs, ULONG count) = 0;
};

// Windows reports clicks in the notification center only through COM. Lives as long as the app, so it isn't counted.
class ToastActivator final : public IClassFactory, public NotificationActivationCallback {
  public:
    void start(TrayController *owner) {
        m_owner = owner;
        const HRESULT result = CoRegisterClassObject(toastActivatorId(), static_cast<IClassFactory *>(this),
                                                     CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &m_cookie);
        if (FAILED(result))
            qWarning() << "Notification clicks won't open the app:" << Qt::hex << result;
    }

    void stop() {
        if (m_cookie)
            CoRevokeClassObject(m_cookie);
        m_cookie = 0;
        m_owner = nullptr;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object) override {
        if (IsEqualGUID(iid, IID_IUnknown) || IsEqualGUID(iid, IID_IClassFactory))
            *object = static_cast<IClassFactory *>(this);
        else if (IsEqualGUID(iid, kNotificationActivationCallback))
            *object = static_cast<NotificationActivationCallback *>(this);
        else {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *outer, REFIID iid, void **object) override {
        return outer ? CLASS_E_NOAGGREGATION : QueryInterface(iid, object);
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Activate(LPCWSTR, LPCWSTR, const void *, ULONG) override {
        if (m_owner)
            emit m_owner->showRequested();
        return S_OK;
    }

  private:
    TrayController *m_owner = nullptr;
    DWORD m_cookie = 0;
};
ToastActivator toastActivator;

// Tray balloons never reach the notification center, so one missed or held by Do Not Disturb is lost.
void showToast(TrayController *owner, const QString &title, const QString &message, const QString &coverFile,
               bool nowPlaying) {
    QString xml = "<toast><visual><binding template=\"ToastGeneric\"><text>" + title.toHtmlEscaped() + "</text><text>" +
                  message.toHtmlEscaped() + "</text>";
    if (!coverFile.isEmpty())
        xml += "<image placement=\"appLogoOverride\" src=\"" +
               QUrl::fromLocalFile(coverFile).toString(QUrl::FullyEncoded).toHtmlEscaped() + "\"/>";
    xml += "</binding></visual>";
    if (nowPlaying)
        xml += "<audio silent=\"true\"/>";
    xml += "</toast>";

    winrt::Windows::Data::Xml::Dom::XmlDocument document;
    document.LoadXml(xml.toStdWString());
    ToastNotification toast(document);
    toast.Tag(nowPlaying ? L"now-playing" : L"notice");
    // The Store app has no shortcut to link, so its clicks come this way.
    toast.Activated([owner = QPointer(owner)](const auto &, const auto &) {
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [owner] {
                if (owner)
                    emit owner->showRequested();
            },
            Qt::QueuedConnection);
    });
    const auto notifier = isStoreApp() ? ToastNotificationManager::CreateToastNotifier()
                                       : ToastNotificationManager::CreateToastNotifier(appId());
    notifier.Show(toast);
}

// Clicking one does nothing once the app has quit.
void clearToasts() {
    try {
        if (isStoreApp())
            ToastNotificationManager::History().Clear();
        else
            ToastNotificationManager::History().Clear(appId());
    } catch (const winrt::hresult_error &error) {
        qWarning() << "Couldn't clear notifications:" << QString::fromStdWString(error.message().c_str());
    }
}
} // namespace
#endif

TrayController::TrayController(const QIcon &icon, QObject *parent) : QObject(parent) {
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    m_tray = new QSystemTrayIcon(icon, this);
#ifdef Q_OS_WIN
    toastActivator.start(this);
#endif
    m_menu = new QMenu;
    m_menu->setFixedWidth(210);
    m_menu->setStyleSheet("QMenu {"
                          " background: #1B1A18; color: #F5F0EC; border: 1px solid #35322E;"
                          " padding: 4px; font: 10pt 'IBM Plex Sans';"
                          "}"
                          "QMenu::item { padding: 7px 28px 7px 12px; border-radius: 5px; margin: 1px; }"
                          "QMenu::item:selected { background: #302D29; }"
                          "QMenu::separator { height: 1px; background: #3B3834; margin: 4px 8px; }");

    auto *showAction = m_menu->addAction(tr("Show CassetteCat"));
    auto *previousAction = m_menu->addAction(tr("Previous"));
    m_playPauseAction = m_menu->addAction(tr("Play"));
    auto *nextAction = m_menu->addAction(tr("Next"));
    m_menu->addSeparator();
    auto *quitAction = m_menu->addAction(tr("Quit"));

    connect(showAction, &QAction::triggered, this, &TrayController::showRequested);
    connect(previousAction, &QAction::triggered, this, &TrayController::previousRequested);
    connect(m_playPauseAction, &QAction::triggered, this, &TrayController::playPauseRequested);
    connect(nextAction, &QAction::triggered, this, &TrayController::nextRequested);
    connect(quitAction, &QAction::triggered, this, &TrayController::quitRequested);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            emit showRequested();
        }
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, &TrayController::showRequested);

    m_tray->setToolTip(QCoreApplication::applicationName());
#ifdef Q_OS_LINUX
    // The desktop draws the menu itself and may not report right-clicks.
    m_tray->setContextMenu(m_menu);
#endif
    m_tray->show();

#ifndef Q_OS_LINUX
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason != QSystemTrayIcon::Context || !m_menu)
            return;
        const QRect trayRect = m_tray->geometry();
        const QPoint anchor = trayRect.isValid() ? QPoint(trayRect.center().x(), trayRect.bottom()) : QCursor::pos();
        m_menu->popup(anchor);
    });
#endif
}

TrayController::~TrayController() {
#ifdef Q_OS_WIN
    toastActivator.stop();
    clearToasts();
#endif
    delete m_menu;
}

bool TrayController::available() const {
    return m_tray != nullptr;
}

void TrayController::setTrack(const QString &title, const QString &artist) {
    if (!m_tray)
        return;
    const QString app = QCoreApplication::applicationName();
    m_tray->setToolTip(title.isEmpty() ? app : app + '\n' + title + (artist.isEmpty() ? QString() : " - " + artist));
}

void TrayController::setPlaying(bool playing) {
    if (m_playPauseAction)
        m_playPauseAction->setText(playing ? tr("Pause") : tr("Play"));
}

void TrayController::notifyHidden() {
    showNotification("CassetteCat", tr("CassetteCat is still available in the system tray."));
}

void TrayController::releaseMemory(QObject *window) {
    if (QQmlEngine *engine = qmlEngine(window))
        engine->trimComponentCache();
#ifdef Q_OS_WIN
    _heapmin();
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
#elif defined(__GLIBC__)
    malloc_trim(0);
#endif
}

void TrayController::showNotification(const QString &title, const QString &message) {
    notify(title, message, QString(), false);
}

void TrayController::showNowPlaying(const QString &title, const QString &artist, const QString &cover) {
    const QUrl url(cover);
    const QString file = url.isLocalFile() ? url.toLocalFile() : cover;
    notify(title, artist, QFileInfo(file).isFile() ? file : QString(), true);
}

void TrayController::notify(const QString &title, const QString &message, const QString &coverFile, bool nowPlaying) {
    if (!m_tray)
        return;
#ifdef Q_OS_WIN
    try {
        showToast(this, title, message, coverFile, nowPlaying);
        return;
    } catch (const winrt::hresult_error &error) {
        qWarning() << "Couldn't show a notification:" << QString::fromStdWString(error.message().c_str());
    }
#else
    Q_UNUSED(nowPlaying);
#endif
    if (QSystemTrayIcon::supportsMessages())
        m_tray->showMessage(title, message, coverFile.isEmpty() ? m_tray->icon() : QIcon(coverFile), 3500);
}
