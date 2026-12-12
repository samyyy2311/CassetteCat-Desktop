#include "window_frame.h"

#include <QCoreApplication>
#include <QQuickItem>
#include <QQuickWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

#ifdef CASSETTECAT_HAVE_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDir>
#include <QSettings>
#endif

WindowFrame::WindowFrame(QObject *parent) : QObject(parent), m_linuxButtons(readLinuxButtons()) {
#ifdef Q_OS_WIN
    QCoreApplication::instance()->installNativeEventFilter(this);
#endif
}

WindowFrame::~WindowFrame() {
#ifdef Q_OS_WIN
    QCoreApplication::instance()->removeNativeEventFilter(this);
#endif
}

void WindowFrame::setMaximizeButton(QQuickItem *button) {
    m_button = button;
}

// Qt leaves full screen by putting the window back at its normal size before maximizing it, which shows the smaller
// window for a moment, so the window keeps its full-screen size until it's maximized and gets its normal size back
// after.
void WindowFrame::showMaximizedFromFullScreen(QWindow *window) {
#ifdef Q_OS_WIN
    m_keepFullScreenSize = true;
    m_normalFrame = {};
    window->showMaximized();
    m_keepFullScreenSize = false;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    WINDOWPLACEMENT placement{sizeof(placement)};
    MONITORINFO monitor{sizeof(monitor)};
    if (!m_normalFrame.isValid() || !GetWindowPlacement(hwnd, &placement) ||
        !GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    // The normal place is kept relative to the work area, which a taskbar on the left or top moves.
    const int dx = monitor.rcWork.left - monitor.rcMonitor.left;
    const int dy = monitor.rcWork.top - monitor.rcMonitor.top;
    placement.rcNormalPosition = {m_normalFrame.left() - dx, m_normalFrame.top() - dy,
                                  m_normalFrame.left() + m_normalFrame.width() - dx,
                                  m_normalFrame.top() + m_normalFrame.height() - dy};
    SetWindowPlacement(hwnd, &placement);
#else
    window->showMaximized();
#endif
}

bool WindowFrame::maximizeHovered() const {
    return m_hovered;
}

qreal WindowFrame::maximizedMargin() const {
    return m_maximizedMargin;
}

QStringList WindowFrame::linuxButtons() const {
    return m_linuxButtons;
}

bool WindowFrame::roundButtons() const {
#ifdef CASSETTECAT_HAVE_DBUS
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toUpper();
    return !desktop.contains(QLatin1String("KDE")) && !desktop.contains(QLatin1String("XFCE")) &&
           !desktop.contains(QLatin1String("LXQT"));
#else
    return false;
#endif
}

QStringList WindowFrame::readLinuxButtons() {
#ifdef CASSETTECAT_HAVE_DBUS
    const QStringList usual{QStringLiteral("minimize"), QStringLiteral("maximize"), QStringLiteral("close")};
    QString layout;
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").toUpper().contains(QLatin1String("KDE"))) {
        // KDE keeps its buttons in KWin's settings as letters: I minimizes, A maximizes, X closes.
        const QSettings kwin(QDir::homePath() + QStringLiteral("/.config/kwinrc"), QSettings::IniFormat);
        const QString right =
            kwin.value(QStringLiteral("org.kde.kdecoration2/ButtonsOnRight"), QStringLiteral("IAX")).toString();
        const QString left = kwin.value(QStringLiteral("org.kde.kdecoration2/ButtonsOnLeft")).toString();
        const auto names = [](const QString &letters) {
            QStringList list;
            for (const QChar letter : letters)
                list << (letter == QLatin1Char('I')   ? QStringLiteral("minimize")
                         : letter == QLatin1Char('A') ? QStringLiteral("maximize")
                         : letter == QLatin1Char('X') ? QStringLiteral("close")
                                                      : QString());
            return list.join(QLatin1Char(','));
        };
        layout = names(left) + QLatin1Char(':') + names(right);
    } else {
        // GNOME's setting, which GTK desktops such as Cinnamon, MATE and Budgie answer for too, read through the
        // desktop portal so it also reaches a Flatpak: "appmenu:close", for one.
        QDBusMessage read = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
            QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("ReadOne"));
        read << QStringLiteral("org.gnome.desktop.wm.preferences") << QStringLiteral("button-layout");
        const QDBusMessage reply = QDBusConnection::sessionBus().call(read, QDBus::Block, 2000);
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            QVariant value = reply.arguments().constFirst();
            while (value.canConvert<QDBusVariant>())
                value = value.value<QDBusVariant>().variant();
            layout = value.toString();
        }
    }
    if (!layout.contains(QLatin1Char(':')))
        return usual;
    QStringList buttons;
    // Buttons set for the left go on the right too, after the others, rather than over the sidebar.
    const QStringList sides = layout.split(QLatin1Char(':'));
    for (const QString &name : (sides.value(1) + QLatin1Char(',') + sides.value(0)).split(QLatin1Char(','))) {
        const QString button = name.trimmed();
        if (usual.contains(button) && !buttons.contains(button))
            buttons << button;
    }
    return buttons.isEmpty() ? usual : buttons;
#else
    return {};
#endif
}

void WindowFrame::setMaximizedMargin(qreal margin) {
    if (qFuzzyCompare(m_maximizedMargin, margin))
        return;
    m_maximizedMargin = margin;
    emit maximizedMarginChanged();
}

void WindowFrame::setHovered(bool hovered) {
    if (m_hovered == hovered)
        return;
    m_hovered = hovered;
    emit maximizeHoveredChanged();
}

bool WindowFrame::overButton(int x, int y) const {
#ifdef Q_OS_WIN
    if (!m_button || !m_button->isVisible() || !m_button->isEnabled() || !m_button->window())
        return false;
    POINT point{x, y};
    ScreenToClient(reinterpret_cast<HWND>(m_button->window()->winId()), &point);
    const qreal ratio = m_button->window()->devicePixelRatio();
    const QRectF rect = m_button->mapRectToScene(QRectF(0, 0, m_button->width(), m_button->height()));
    return rect.contains(point.x / ratio, point.y / ratio);
#else
    Q_UNUSED(x);
    Q_UNUSED(y);
    return false;
#endif
}

bool WindowFrame::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) {
#ifdef Q_OS_WIN
    // Without a native window yet, winId() would create one in the middle of another window's message and crash,
    // as on the way back from the mini player.
    if (eventType != "windows_generic_MSG" || !m_button || !m_button->window() || !m_button->window()->handle())
        return false;
    const MSG *msg = static_cast<const MSG *>(message);
    if (msg->hwnd != reinterpret_cast<HWND>(m_button->window()->winId()))
        return false;
    return frameMessage(msg, result) || buttonMessage(msg, result);
#else
    Q_UNUSED(eventType);
    Q_UNUSED(message);
    Q_UNUSED(result);
    return false;
#endif
}

#ifdef Q_OS_WIN
bool WindowFrame::frameMessage(const MSG *msg, qintptr *result) {
    switch (msg->message) {
    // The whole window is client area, so the frame Windows needs for snapping stays invisible.
    case WM_NCCALCSIZE:
        if (!msg->wParam)
            return false;
        *result = 0;
        return true;
    // Windows still paints its own title bar for these while the frame changes, as on leaving full screen, and on
    // focus changes, as when a screen snip closes.
    case WM_NCPAINT:
        *result = 0;
        return true;
    case WM_NCACTIVATE:
        *result = TRUE;
        return true;
    case WM_WINDOWPOSCHANGING: {
        auto *pos = reinterpret_cast<WINDOWPOS *>(msg->lParam);
        MONITORINFO monitor{sizeof(monitor)};
        if (!m_keepFullScreenSize || (pos->flags & SWP_NOSIZE) ||
            !GetMonitorInfo(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
            return false;
        // Only the maximized place covers the whole work area.
        const RECT &work = monitor.rcWork;
        if (pos->x <= work.left && pos->y <= work.top && pos->x + pos->cx >= work.right &&
            pos->y + pos->cy >= work.bottom)
            return false;
        m_normalFrame = QRect(pos->x, pos->y, pos->cx, pos->cy);
        pos->flags |= SWP_NOMOVE | SWP_NOSIZE;
        return false;
    }
    // Windows places a maximized sizable window past the screen edges by its frame, whatever Qt asks for.
    case WM_SIZE: {
        int overhang = 0;
        MONITORINFO monitor{sizeof(monitor)};
        RECT frame;
        if (msg->wParam == SIZE_MAXIMIZED && GetWindowRect(msg->hwnd, &frame) &&
            GetMonitorInfo(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
            overhang = monitor.rcWork.left - frame.left;
        setMaximizedMargin(overhang / m_button->window()->devicePixelRatio());
        // Windows 11 keeps a frameless window's rounded corners when it's maximized, so square them while it fills
        // the screen.
        const DWORD corners = msg->wParam == SIZE_MAXIMIZED ? 1 /* DWMWCP_DONOTROUND */ : 2 /* DWMWCP_ROUND */;
        DwmSetWindowAttribute(msg->hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corners, sizeof(corners));
        return false;
    }
    default:
        return false;
    }
}

bool WindowFrame::buttonMessage(const MSG *msg, qintptr *result) {
    switch (msg->message) {
    case WM_NCHITTEST:
        if (overButton(GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam))) {
            *result = HTMAXBUTTON;
            return true;
        }
        return false;
    case WM_NCMOUSEMOVE:
        if (msg->wParam == HTMAXBUTTON) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE | TME_NONCLIENT, msg->hwnd, 0};
            TrackMouseEvent(&track);
        }
        setHovered(msg->wParam == HTMAXBUTTON);
        return false;
    case WM_NCMOUSELEAVE:
    case WM_MOUSEMOVE:
        setHovered(false);
        return false;
    // Qt filters input messages before dispatching them, without a result. Swallowing them there keeps Windows from
    // drawing its own button or maximizing on press.
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        return msg->wParam == HTMAXBUTTON;
    case WM_NCLBUTTONUP:
        if (msg->wParam != HTMAXBUTTON)
            return false;
        emit maximizeClicked();
        return true;
    default:
        return false;
    }
}
#endif
