#include "smtc_controller.h"
#include "player_controller.h"

#ifdef Q_OS_MACOS
#include "macos_now_playing.h"
#endif

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <string>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPointer>
#include <QThreadPool>
#include <QUrl>
#include <algorithm>
#include <functional>
#include <iterator>
#include <memory>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <inspectable.h>
#include <winstring.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <shobjidl.h>

static const GUID CLSID_TaskbarListLocal = {
    0x56fdf344, 0xfd6d, 0x11d0, {0x95, 0x8a, 0x00, 0x60, 0x97, 0xc9, 0xa0, 0x90}};

static const GUID IID_ITaskbarList3Local = {
    0xea1afb91, 0x9e28, 0x4b86, {0x90, 0xe9, 0x9e, 0x9f, 0x8a, 0x5e, 0xef, 0xaf}};

static const GUID IID_ISystemMediaTransportControlsInterop = {
    0xddb0472d, 0xc911, 0x4a1f, {0x86, 0xd9, 0xdc, 0x3d, 0x71, 0xa9, 0x5f, 0x5a}};

static const GUID IID_ISystemMediaTransportControls = {
    0x99fa3ff4, 0x1742, 0x42a6, {0x90, 0x2e, 0x08, 0x7d, 0x41, 0xf9, 0x65, 0xec}};

static const GUID IID_ISystemMediaTransportControls2 = {
    0xea98d2f6, 0x7f3c, 0x4af2, {0xa5, 0x86, 0x72, 0x88, 0x98, 0x08, 0xef, 0xb1}};

static const GUID IID_ISystemMediaTransportControlsDisplayUpdater = {
    0x8abbc53e, 0xfa55, 0x4ecf, {0xad, 0x8e, 0xc9, 0x84, 0xe5, 0xdd, 0x15, 0x50}};

static const GUID IID_IMusicDisplayProperties = {
    0x6bbf0c59, 0xd0a0, 0x4d26, {0x92, 0xa0, 0xf9, 0x78, 0xe1, 0xd1, 0x8e, 0x7b}};

static const GUID IID_IMusicDisplayProperties2 = {
    0x00368462, 0x97d3, 0x44b9, {0xb0, 0x0f, 0x00, 0x8a, 0xfc, 0xef, 0xaf, 0x18}};

static const GUID IID_ISystemMediaTransportControlsTimelineProperties = {
    0x5125316a, 0xc3a2, 0x475b, {0x85, 0x07, 0x93, 0x53, 0x4d, 0xc8, 0x8f, 0x15}};

static const GUID IID_ITypedEventHandler_ButtonPressed = {
    0x0557e996, 0x7b23, 0x5bae, {0xaa, 0x81, 0xea, 0x0d, 0x67, 0x11, 0x43, 0xa4}};

static const GUID IID_ITypedEventHandler_PlaybackPosition = {
    0x44e34f15, 0xbdc0, 0x50a7, {0xac, 0xe4, 0x39, 0xe9, 0x1f, 0xb7, 0x53, 0xf1}};

enum MediaPlaybackStatus {
    MediaPlaybackStatus_Closed = 0,
    MediaPlaybackStatus_Changing = 1,
    MediaPlaybackStatus_Stopped = 2,
    MediaPlaybackStatus_Playing = 3,
    MediaPlaybackStatus_Paused = 4
};

enum MediaPlaybackType {
    MediaPlaybackType_Unknown = 0,
    MediaPlaybackType_Music = 1,
    MediaPlaybackType_Video = 2,
    MediaPlaybackType_Image = 3
};

enum SystemMediaTransportControlsButton {
    SystemMediaTransportControlsButton_Play = 0,
    SystemMediaTransportControlsButton_Pause = 1,
    SystemMediaTransportControlsButton_Stop = 2,
    SystemMediaTransportControlsButton_Record = 3,
    SystemMediaTransportControlsButton_FastForward = 4,
    SystemMediaTransportControlsButton_Rewind = 5,
    SystemMediaTransportControlsButton_Next = 6,
    SystemMediaTransportControlsButton_Previous = 7,
    SystemMediaTransportControlsButton_ChannelUp = 8,
    SystemMediaTransportControlsButton_ChannelDown = 9
};

std::wstring thumbnailTip(const char *text) {
    return QCoreApplication::translate("SmtcController", text).toStdWString();
}

struct EventRegistrationToken {
    __int64 value;
};

struct TimeSpan {
    __int64 Duration;
};

struct ISystemMediaTransportControlsInterop : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetForWindow(HWND appWindow, REFIID riid, void **mediaTransportControl) = 0;
};

struct IMusicDisplayProperties : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Title(HSTRING *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Title(HSTRING value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AlbumArtist(HSTRING *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AlbumArtist(HSTRING value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Artist(HSTRING *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Artist(HSTRING value) = 0;
};

struct IMusicDisplayProperties2 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_AlbumTitle(HSTRING *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AlbumTitle(HSTRING value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TrackNumber(UINT32 *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_TrackNumber(UINT32 value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Genres(void **value) = 0;
};

struct ISystemMediaTransportControlsDisplayUpdater : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Type(MediaPlaybackType *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Type(MediaPlaybackType value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AppMediaId(HSTRING *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AppMediaId(HSTRING value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Thumbnail(void **value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Thumbnail(void *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_MusicProperties(IMusicDisplayProperties **value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_VideoProperties(void **value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ImageProperties(void **value) = 0;
    virtual HRESULT STDMETHODCALLTYPE CopyFromFileAsync(MediaPlaybackType type, void *source, void **operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE ClearAll() = 0;
    virtual HRESULT STDMETHODCALLTYPE Update() = 0;
};

struct ISystemMediaTransportControlsButtonPressedEventArgs : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Button(SystemMediaTransportControlsButton *value) = 0;
};

struct IPlaybackPositionChangeRequestedEventArgs : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_RequestedPlaybackPosition(TimeSpan *value) = 0;
};

struct ISystemMediaTransportControlsTimelineProperties : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_StartTime(TimeSpan *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_StartTime(TimeSpan value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_EndTime(TimeSpan *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_EndTime(TimeSpan value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_MinSeekTime(TimeSpan *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_MinSeekTime(TimeSpan value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_MaxSeekTime(TimeSpan *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_MaxSeekTime(TimeSpan value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Position(TimeSpan *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Position(TimeSpan value) = 0;
};

struct ISystemMediaTransportControls : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_PlaybackStatus(MediaPlaybackStatus *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_PlaybackStatus(MediaPlaybackStatus value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DisplayUpdater(ISystemMediaTransportControlsDisplayUpdater **value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_SoundLevel(int *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsPlayEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsPlayEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsStopEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsStopEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsPauseEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsPauseEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsRecordEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsRecordEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsFastForwardEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsFastForwardEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsRewindEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsRewindEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsPreviousEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsPreviousEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsNextEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsNextEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsChannelUpEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsChannelUpEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsChannelDownEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsChannelDownEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ButtonPressed(IUnknown *handler, EventRegistrationToken *token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ButtonPressed(EventRegistrationToken token) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_PropertyChanged(void *handler, EventRegistrationToken *token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_PropertyChanged(EventRegistrationToken token) = 0;
};

struct ISystemMediaTransportControls2 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_AutoRepeatMode(int *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AutoRepeatMode(int value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ShuffleEnabled(boolean *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_ShuffleEnabled(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_PlaybackRate(double *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_PlaybackRate(double value) = 0;
    virtual HRESULT STDMETHODCALLTYPE
    UpdateTimelineProperties(ISystemMediaTransportControlsTimelineProperties *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_PlaybackPositionChangeRequested(IUnknown *handler,
                                                                          EventRegistrationToken *token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_PlaybackPositionChangeRequested(EventRegistrationToken token) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_PlaybackRateChangeRequested(void *handler, EventRegistrationToken *token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_PlaybackRateChangeRequested(EventRegistrationToken token) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ShuffleEnabledChangeRequested(void *handler,
                                                                        EventRegistrationToken *token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ShuffleEnabledChangeRequested(EventRegistrationToken token) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_AutoRepeatModeChangeRequested(void *handler,
                                                                        EventRegistrationToken *token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_AutoRepeatModeChangeRequested(EventRegistrationToken token) = 0;
};

typedef HRESULT(WINAPI *RoGetActivationFactoryFunc)(HSTRING, REFIID, void **);
typedef HRESULT(WINAPI *RoActivateInstanceFunc)(HSTRING, IInspectable **);
typedef HRESULT(WINAPI *WindowsCreateStringFunc)(PCNZWCH, UINT32, HSTRING *);
typedef HRESULT(WINAPI *WindowsDeleteStringFunc)(HSTRING);

struct ITypedEventHandler_ButtonPressed : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Invoke(ISystemMediaTransportControls *sender,
                                             ISystemMediaTransportControlsButtonPressedEventArgs *args) = 0;
};

struct ITypedEventHandler_PlaybackPosition : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Invoke(ISystemMediaTransportControls2 *sender,
                                             IPlaybackPositionChangeRequestedEventArgs *args) = 0;
};

template <typename Interface, const GUID &InterfaceId> class ComHandler : public Interface {
  public:
    virtual ~ComHandler() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == InterfaceId) {
            *ppv = static_cast<Interface *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return InterlockedIncrement(&m_ref);
    }

    ULONG STDMETHODCALLTYPE Release() override {
        ULONG res = InterlockedDecrement(&m_ref);
        if (res == 0)
            delete this;
        return res;
    }

  private:
    LONG m_ref = 1;
};

class ButtonHandler final : public ComHandler<ITypedEventHandler_ButtonPressed, IID_ITypedEventHandler_ButtonPressed> {
  public:
    explicit ButtonHandler(SmtcController *parent) : m_parent(parent) {}

    HRESULT STDMETHODCALLTYPE Invoke(ISystemMediaTransportControls *sender,
                                     ISystemMediaTransportControlsButtonPressedEventArgs *args) override {
        Q_UNUSED(sender);
        if (!args)
            return S_OK;
        SystemMediaTransportControlsButton btn;
        if (SUCCEEDED(args->get_Button(&btn))) {
            switch (btn) {
            case SystemMediaTransportControlsButton_Play:
                post(&SmtcController::playRequested);
                break;
            case SystemMediaTransportControlsButton_Pause:
                post(&SmtcController::pauseRequested);
                break;
            case SystemMediaTransportControlsButton_Next:
                post(&SmtcController::nextRequested);
                break;
            case SystemMediaTransportControlsButton_Previous:
                post(&SmtcController::previousRequested);
                break;
            default:
                break;
            }
        }
        return S_OK;
    }

  private:
    // Windows calls on its own thread, where the controller may be dying.
    void post(void (SmtcController::*request)()) const {
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [parent = m_parent, request] {
                if (parent)
                    emit(parent->*request)();
            },
            Qt::QueuedConnection);
    }

    QPointer<SmtcController> m_parent;
};

class SeekHandler final
    : public ComHandler<ITypedEventHandler_PlaybackPosition, IID_ITypedEventHandler_PlaybackPosition> {
  public:
    explicit SeekHandler(SmtcController *parent) : m_parent(parent) {}

    HRESULT STDMETHODCALLTYPE Invoke(ISystemMediaTransportControls2 *sender,
                                     IPlaybackPositionChangeRequestedEventArgs *args) override {
        Q_UNUSED(sender);
        if (!args)
            return S_OK;
        TimeSpan span;
        if (SUCCEEDED(args->get_RequestedPlaybackPosition(&span))) {
            const qint64 ms = span.Duration / 10000;
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [parent = m_parent, ms] {
                    if (parent)
                        emit parent->seekRequested(ms);
                },
                Qt::QueuedConnection);
        }
        return S_OK;
    }

  private:
    QPointer<SmtcController> m_parent;
};
#endif

class SmtcController::Private {
  public:
#ifdef Q_OS_WIN
    int thumbnailRequest = 0;
    HMODULE hCombase = nullptr;
    RoGetActivationFactoryFunc pRoGetActivationFactory = nullptr;
    RoActivateInstanceFunc pRoActivateInstance = nullptr;
    WindowsCreateStringFunc pWindowsCreateString = nullptr;
    WindowsDeleteStringFunc pWindowsDeleteString = nullptr;
    ISystemMediaTransportControls *controls = nullptr;
    ISystemMediaTransportControls2 *controls2 = nullptr;
    EventRegistrationToken buttonToken = {0};
    EventRegistrationToken seekToken = {0};
    bool initialized = false;

    // Added once Windows reports the taskbar button.
    enum ThumbButton : UINT { ThumbPrevious = 1, ThumbPlayPause, ThumbNext };
    HWND window = nullptr;
    UINT taskbarCreatedMessage = 0;
    ITaskbarList3 *taskbar = nullptr;
    HICON previousIcon = nullptr;
    HICON playIcon = nullptr;
    HICON pauseIcon = nullptr;
    HICON nextIcon = nullptr;
    std::unique_ptr<QAbstractNativeEventFilter> thumbFilter;

    static HICON loadIcon(const char *name, int size) {
        QFile file(QStringLiteral(":/qt/qml/CassetteCat/qml/icons/%1.svg").arg(QLatin1String(name)));
        if (!file.open(QIODevice::ReadOnly))
            return nullptr;
        QImage image = QImage::fromData(file.readAll(), "SVG");
        if (image.isNull())
            return nullptr;
        image = image.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        return image.toHICON();
    }

    THUMBBUTTON playPauseButton(bool playing) const {
        THUMBBUTTON button{};
        button.dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        button.iId = ThumbPlayPause;
        button.hIcon = playing ? pauseIcon : playIcon;
        wcscpy_s(button.szTip, thumbnailTip(playing ? QT_TRANSLATE_NOOP("SmtcController", "Pause")
                                                    : QT_TRANSLATE_NOOP("SmtcController", "Play"))
                                   .c_str());
        button.dwFlags = THBF_ENABLED;
        return button;
    }

    void addThumbButtons(bool playing) {
        // Explorer asks again after restarting, with a fresh button.
        releaseTaskbar();
        if (FAILED(CoCreateInstance(CLSID_TaskbarListLocal, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList3Local,
                                    reinterpret_cast<void **>(&taskbar))) ||
            FAILED(taskbar->HrInit())) {
            if (taskbar)
                taskbar->Release();
            taskbar = nullptr;
            return;
        }
        const UINT dpi = GetDpiForWindow(window);
        const int size = GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : USER_DEFAULT_SCREEN_DPI);
        previousIcon = loadIcon("skip-back", size);
        playIcon = loadIcon("play", size);
        pauseIcon = loadIcon("pause", size);
        nextIcon = loadIcon("skip-forward", size);

        THUMBBUTTON buttons[3]{};
        buttons[0].dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        buttons[0].iId = ThumbPrevious;
        buttons[0].hIcon = previousIcon;
        wcscpy_s(buttons[0].szTip, thumbnailTip(QT_TRANSLATE_NOOP("SmtcController", "Previous")).c_str());
        buttons[0].dwFlags = THBF_ENABLED;
        buttons[1] = playPauseButton(playing);
        buttons[2].dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        buttons[2].iId = ThumbNext;
        buttons[2].hIcon = nextIcon;
        wcscpy_s(buttons[2].szTip, thumbnailTip(QT_TRANSLATE_NOOP("SmtcController", "Next")).c_str());
        buttons[2].dwFlags = THBF_ENABLED;
        taskbar->ThumbBarAddButtons(window, 3, buttons);
    }

    void updateThumbPlaying(bool playing) {
        if (!taskbar)
            return;
        THUMBBUTTON button = playPauseButton(playing);
        taskbar->ThumbBarUpdateButtons(window, 1, &button);
    }

    void releaseThumbButtons() {
        if (thumbFilter)
            QCoreApplication::instance()->removeNativeEventFilter(thumbFilter.get());
        thumbFilter.reset();
        releaseTaskbar();
    }

    void releaseTaskbar() {
        if (taskbar)
            taskbar->Release();
        taskbar = nullptr;
        for (HICON icon : {previousIcon, playIcon, pauseIcon, nextIcon})
            if (icon)
                DestroyIcon(icon);
        previousIcon = playIcon = pauseIcon = nextIcon = nullptr;
    }

    bool loadCombase() {
        if (hCombase)
            return true;
        hCombase = LoadLibraryW(L"combase.dll");
        if (!hCombase)
            return false;
        pRoGetActivationFactory =
            reinterpret_cast<RoGetActivationFactoryFunc>(GetProcAddress(hCombase, "RoGetActivationFactory"));
        pRoActivateInstance = reinterpret_cast<RoActivateInstanceFunc>(GetProcAddress(hCombase, "RoActivateInstance"));
        pWindowsCreateString =
            reinterpret_cast<WindowsCreateStringFunc>(GetProcAddress(hCombase, "WindowsCreateString"));
        pWindowsDeleteString =
            reinterpret_cast<WindowsDeleteStringFunc>(GetProcAddress(hCombase, "WindowsDeleteString"));
        return pRoGetActivationFactory && pRoActivateInstance && pWindowsCreateString && pWindowsDeleteString;
    }

    void installThumbButtons(SmtcController *owner, HWND hwnd);

    HRESULT createControls(HWND hwnd) {
        HSTRING hsClassName = nullptr;
        const wchar_t className[] = L"Windows.Media.SystemMediaTransportControls";
        HRESULT hr = pWindowsCreateString(className, static_cast<UINT32>(std::size(className) - 1), &hsClassName);
        if (FAILED(hr))
            return hr;
        ISystemMediaTransportControlsInterop *interop = nullptr;
        hr = pRoGetActivationFactory(hsClassName, IID_ISystemMediaTransportControlsInterop,
                                     reinterpret_cast<void **>(&interop));
        pWindowsDeleteString(hsClassName);
        if (SUCCEEDED(hr) && interop) {
            hr = interop->GetForWindow(hwnd, IID_ISystemMediaTransportControls, reinterpret_cast<void **>(&controls));
            interop->Release();
        }
        return hr;
    }

    void enableControls(SmtcController *owner) {
        controls->put_IsEnabled(TRUE);
        controls->put_IsPlayEnabled(TRUE);
        controls->put_IsPauseEnabled(TRUE);
        controls->put_IsNextEnabled(TRUE);
        controls->put_IsPreviousEnabled(TRUE);
        controls->put_PlaybackStatus(MediaPlaybackStatus_Closed);

        auto handler = new ButtonHandler(owner);
        controls->add_ButtonPressed(handler, &buttonToken);
        handler->Release();

        // Flyout seeking needs a newer interface than old Windows 10 builds have.
        const HRESULT hr =
            controls->QueryInterface(IID_ISystemMediaTransportControls2, reinterpret_cast<void **>(&controls2));
        if (SUCCEEDED(hr) && controls2) {
            auto seekHandler = new SeekHandler(owner);
            controls2->add_PlaybackPositionChangeRequested(seekHandler, &seekToken);
            seekHandler->Release();
        }
    }

    // Opening waits on Windows, so it runs elsewhere and the cover follows the title.
    void loadThumbnail(SmtcController *owner, const QString &artworkPath) {
        const int wanted = ++thumbnailRequest;
        const QUrl artworkUrl(artworkPath);
        const QString localArtworkPath = artworkUrl.isLocalFile() ? artworkUrl.toLocalFile() : artworkPath;
        if (!QFileInfo::exists(localArtworkPath))
            return;
        QThreadPool::globalInstance()->start([owner = QPointer(owner), wanted, localArtworkPath] {
            const bool joined = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            try {
                const auto file = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(
                                      QDir::toNativeSeparators(localArtworkPath).toStdWString())
                                      .get();
                const auto thumbnail =
                    winrt::Windows::Storage::Streams::RandomAccessStreamReference::CreateFromFile(file);
                QMetaObject::invokeMethod(
                    QCoreApplication::instance(),
                    [owner, wanted, thumbnail] {
                        if (owner && owner->d->thumbnailRequest == wanted)
                            owner->d->showThumbnail(winrt::get_abi(thumbnail));
                    },
                    Qt::QueuedConnection);
            } catch (...) {
                qWarning() << "[SMTC] Failed to load artwork:" << localArtworkPath;
            }
            if (joined)
                CoUninitialize();
        });
    }

    void showThumbnail(void *thumbnail) const {
        ISystemMediaTransportControlsDisplayUpdater *updater = nullptr;
        if (!controls || FAILED(controls->get_DisplayUpdater(&updater)) || !updater)
            return;
        updater->put_Thumbnail(thumbnail);
        updater->Update();
        updater->Release();
    }

    void setMusicProperties(ISystemMediaTransportControlsDisplayUpdater *updater, const QString &title,
                            const QString &artist, const QString &album) {
        IMusicDisplayProperties *props = nullptr;
        if (FAILED(updater->get_MusicProperties(&props)) || !props)
            return;
        HSTRING hsTitle = nullptr, hsArtist = nullptr, hsAlbum = nullptr;
        const std::wstring wTitle = title.toStdWString();
        const std::wstring wArtist = artist.toStdWString();
        const std::wstring wAlbum = album.toStdWString();
        pWindowsCreateString(wTitle.c_str(), static_cast<UINT32>(wTitle.length()), &hsTitle);
        pWindowsCreateString(wArtist.c_str(), static_cast<UINT32>(wArtist.length()), &hsArtist);
        pWindowsCreateString(wAlbum.c_str(), static_cast<UINT32>(wAlbum.length()), &hsAlbum);
        props->put_Title(hsTitle);
        props->put_Artist(hsArtist);
        IMusicDisplayProperties2 *props2 = nullptr;
        // Set even when empty, or the last album stays.
        if (SUCCEEDED(props->QueryInterface(IID_IMusicDisplayProperties2, reinterpret_cast<void **>(&props2))) &&
            props2) {
            props2->put_AlbumTitle(hsAlbum);
            props2->Release();
        }
        pWindowsDeleteString(hsTitle);
        pWindowsDeleteString(hsArtist);
        pWindowsDeleteString(hsAlbum);
        props->Release();
    }
#endif
};

#ifdef Q_OS_WIN
namespace {
class ThumbButtonFilter final : public QAbstractNativeEventFilter {
  public:
    ThumbButtonFilter(std::function<void()> created, std::function<void(UINT)> clicked, HWND window,
                      UINT createdMessage)
        : m_created(std::move(created)), m_clicked(std::move(clicked)), m_window(window),
          m_createdMessage(createdMessage) {}

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *) override {
        if (eventType != "windows_generic_MSG")
            return false;
        const MSG *msg = static_cast<const MSG *>(message);
        if (msg->hwnd != m_window)
            return false;
        if (msg->message == m_createdMessage) {
            m_created();
        } else if (msg->message == WM_COMMAND && HIWORD(msg->wParam) == THBN_CLICKED) {
            m_clicked(LOWORD(msg->wParam));
            return true;
        }
        return false;
    }

  private:
    std::function<void()> m_created;
    std::function<void(UINT)> m_clicked;
    HWND m_window;
    UINT m_createdMessage;
};
} // namespace
#endif

#ifdef Q_OS_WIN
void SmtcController::Private::installThumbButtons(SmtcController *owner, HWND hwnd) {
    window = hwnd;
    taskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarButtonCreated");
    thumbFilter = std::make_unique<ThumbButtonFilter>(
        [this, owner] { addThumbButtons(owner->m_player && owner->m_player->isPlaying()); },
        [owner](UINT id) {
            if (id == ThumbPrevious)
                emit owner->previousRequested();
            else if (id == ThumbNext)
                emit owner->nextRequested();
            else if (id == ThumbPlayPause)
                owner->togglePlayback();
        },
        window, taskbarCreatedMessage);
    QCoreApplication::instance()->installNativeEventFilter(thumbFilter.get());
}
#endif

SmtcController::SmtcController(PlayerController *player, QObject *parent)
    : QObject(parent), d(new Private()), m_player(player) {
    if (m_player) {
        connect(m_player, &PlayerController::currentTrackChanged, this, &SmtcController::onTrackChanged);
        connect(m_player, &PlayerController::isPlayingChanged, this, &SmtcController::onPlayingChanged);
        connect(m_player, &PlayerController::positionChanged, this, &SmtcController::onPositionChanged);
        connect(this, &SmtcController::seekRequested, m_player, &PlayerController::seek);
    }
}

SmtcController::~SmtcController() {
#ifdef Q_OS_WIN
    d->releaseThumbButtons();
    if (d->controls2) {
        if (d->seekToken.value != 0) {
            d->controls2->remove_PlaybackPositionChangeRequested(d->seekToken);
        }
        d->controls2->Release();
        d->controls2 = nullptr;
    }
    if (d->controls) {
        d->controls->put_IsEnabled(FALSE);
        if (d->buttonToken.value != 0) {
            d->controls->remove_ButtonPressed(d->buttonToken);
        }
        d->controls->Release();
        d->controls = nullptr;
    }
    if (d->hCombase) {
        FreeLibrary(d->hCombase);
        d->hCombase = nullptr;
    }
#elif defined(Q_OS_MACOS)
    MacNowPlaying::shutdown();
#endif
    delete d;
}

void SmtcController::togglePlayback() {
    if (m_player && m_player->isPlaying())
        emit pauseRequested();
    else
        emit playRequested();
}

void SmtcController::initialize(quintptr hwnd) {
#ifdef Q_OS_WIN
    if (!hwnd || d->initialized)
        return;
    if (!d->thumbFilter)
        d->installThumbButtons(this, reinterpret_cast<HWND>(hwnd));
    if (!d->loadCombase())
        return;

    // main() already initialised COM here, which WinRT shares.
    const HRESULT hr = d->createControls(reinterpret_cast<HWND>(hwnd));
    if (FAILED(hr) || !d->controls) {
        qWarning() << "[SMTC] Failed to initialize SMTC. hr=" << Qt::hex << hr;
        return;
    }
    d->enableControls(this);
    d->initialized = true;
    qDebug() << "[SMTC] Windows System Media Transport Controls initialized successfully!";
#elif defined(Q_OS_MACOS)
    Q_UNUSED(hwnd);
    // macOS may call these on its own thread.
    const QPointer<SmtcController> self(this);
    const auto onThisThread = [self](void (*act)(SmtcController *)) {
        return [self, act] {
            QMetaObject::invokeMethod(qApp, [self, act] {
                if (self)
                    act(self);
            });
        };
    };
    MacNowPlaying::initialize({
        onThisThread([](SmtcController *self) { emit self->playRequested(); }),
        onThisThread([](SmtcController *self) { emit self->pauseRequested(); }),
        onThisThread([](SmtcController *self) { self->togglePlayback(); }),
        onThisThread([](SmtcController *self) { emit self->nextRequested(); }),
        onThisThread([](SmtcController *self) { emit self->previousRequested(); }),
        [self](qint64 positionMs) {
            QMetaObject::invokeMethod(qApp, [self, positionMs] {
                if (self)
                    emit self->seekRequested(positionMs);
            });
        },
    });
#else
    Q_UNUSED(hwnd);
#endif
    if (m_player && !m_player->currentTrack().isEmpty()) {
        onTrackChanged();
        onPlayingChanged();
    }
}

void SmtcController::updateTrack(const QString &title, const QString &artist, const QString &album,
                                 const QString &artworkPath) {
#ifdef Q_OS_WIN
    if (!d->controls || !d->initialized)
        return;
    ISystemMediaTransportControlsDisplayUpdater *updater = nullptr;
    if (FAILED(d->controls->get_DisplayUpdater(&updater)) || !updater)
        return;
    if (title.trimmed().isEmpty()) {
        updater->ClearAll();
        updater->put_Type(MediaPlaybackType_Unknown);
    } else {
        updater->put_Type(MediaPlaybackType_Music);
        updater->put_Thumbnail(nullptr);
        d->setMusicProperties(updater, title, artist, album);
    }
    updater->Update();
    updater->Release();
    d->loadThumbnail(this, artworkPath);
#elif defined(Q_OS_MACOS)
    MacNowPlaying::setTrack(title, artist, album, artworkPath);
#else
    Q_UNUSED(title);
    Q_UNUSED(artist);
    Q_UNUSED(album);
    Q_UNUSED(artworkPath);
#endif
}

void SmtcController::updatePlaybackStatus(bool isPlaying) {
#ifdef Q_OS_WIN
    if (!d->controls || !d->initialized)
        return;
    d->controls->put_PlaybackStatus(isPlaying ? MediaPlaybackStatus_Playing : MediaPlaybackStatus_Paused);
#elif defined(Q_OS_MACOS)
    MacNowPlaying::setPlaying(isPlaying);
#else
    Q_UNUSED(isPlaying);
#endif
}

void SmtcController::updateTimeline(qint64 positionMs, qint64 durationMs) {
    m_timelinePosition = positionMs;
    m_timelineAge.start();
#ifdef Q_OS_WIN
    if (!d->controls2 || !d->initialized || durationMs <= 0)
        return;

    HSTRING hsTimelineClass = nullptr;
    const wchar_t className[] = L"Windows.Media.SystemMediaTransportControlsTimelineProperties";
    HRESULT hr = d->pWindowsCreateString(className, static_cast<UINT32>(wcslen(className)), &hsTimelineClass);
    if (FAILED(hr))
        return;

    IInspectable *insp = nullptr;
    hr = d->pRoActivateInstance(hsTimelineClass, &insp);
    d->pWindowsDeleteString(hsTimelineClass);

    if (SUCCEEDED(hr) && insp) {
        ISystemMediaTransportControlsTimelineProperties *props = nullptr;
        hr = insp->QueryInterface(IID_ISystemMediaTransportControlsTimelineProperties,
                                  reinterpret_cast<void **>(&props));
        insp->Release();

        if (SUCCEEDED(hr) && props) {
            TimeSpan zero = {0};
            TimeSpan end = {std::max<qint64>(0, durationMs) * 10000};
            TimeSpan pos = {std::max<qint64>(0, std::min(positionMs, durationMs)) * 10000};

            props->put_StartTime(zero);
            props->put_MinSeekTime(zero);
            props->put_EndTime(end);
            props->put_MaxSeekTime(end);
            props->put_Position(pos);

            d->controls2->UpdateTimelineProperties(props);
            props->Release();
        }
    }
#elif defined(Q_OS_MACOS)
    MacNowPlaying::setTimeline(positionMs, durationMs);
#else
    Q_UNUSED(positionMs);
    Q_UNUSED(durationMs);
#endif
}

void SmtcController::setCoverLookup(std::function<QString(const QString &filePath)> lookup) {
    m_coverLookup = std::move(lookup);
}

void SmtcController::refreshCover() {
    if (m_coverMissing && m_player && !m_player->currentTrack().isEmpty())
        onTrackChanged();
}

void SmtcController::onTrackChanged() {
    if (!m_player)
        return;
    m_timelineAge.invalidate();
    const QVariantMap track = m_player->currentTrack();
    if (track.isEmpty()) {
        updateTrack(QString(), QString(), QString(), QString());
        return;
    }
    const QString title = track.value("title").toString().isEmpty() ? track.value("fileName").toString()
                                                                    : track.value("title").toString();
    const QString artist = track.value("artist").toString();
    const QString album = track.value("album").toString();
    QString artworkPath = track.value("artworkUrl").toString();
    // Server covers are saved locally, so the sign-in in their address never reaches Windows.
    if (artworkPath.isEmpty() && m_coverLookup)
        artworkPath = m_coverLookup(track.value("filePath").toString());
    m_coverMissing = artworkPath.isEmpty();

    updateTrack(title, artist, album, artworkPath);
    if (m_player->duration() > 0) {
        updateTimeline(m_player->position(), m_player->duration());
    }
}

void SmtcController::onPlayingChanged() {
    if (!m_player)
        return;
#ifdef Q_OS_WIN
    d->updateThumbPlaying(m_player->isPlaying());
#endif
    updatePlaybackStatus(m_player->isPlaying());
    if (m_player->duration() > 0) {
        updateTimeline(m_player->position(), m_player->duration());
    }
}

void SmtcController::onPositionChanged() {
    if (!m_player)
        return;
    // The system extrapolates, so it only needs seeks and an occasional update.
    if (m_timelineAge.isValid() && m_timelineAge.elapsed() < 5000 &&
        qAbs(m_player->position() - m_timelinePosition - (m_player->isPlaying() ? m_timelineAge.elapsed() : 0)) < 1000)
        return;
    if (m_player->duration() > 0) {
        updateTimeline(m_player->position(), m_player->duration());
    }
}
