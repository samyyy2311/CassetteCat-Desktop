#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QStringList>

class QQuickItem;
class QWindow;
#ifdef Q_OS_WIN
struct tagMSG;
#endif

/// Lets the drawn maximize button show Snap Layouts on Windows 11; Windows owns the mouse over it.
class WindowFrame final : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
    Q_PROPERTY(bool maximizeHovered READ maximizeHovered NOTIFY maximizeHoveredChanged)
    Q_PROPERTY(qreal maximizedMargin READ maximizedMargin NOTIFY maximizedMarginChanged)
    /// As the Linux desktop sets them; "close" alone on GNOME. Empty elsewhere.
    Q_PROPERTY(QStringList linuxButtons READ linuxButtons CONSTANT)
    Q_PROPERTY(bool roundButtons READ roundButtons CONSTANT)

  public:
    explicit WindowFrame(QObject *parent = nullptr);
    ~WindowFrame() override;

    Q_INVOKABLE void setMaximizeButton(QQuickItem *button);
    Q_INVOKABLE void showMaximizedFromFullScreen(QWindow *window);
    bool maximizeHovered() const;
    qreal maximizedMargin() const;
    QStringList linuxButtons() const;
    bool roundButtons() const;

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;

  signals:
    void maximizeHoveredChanged();
    void maximizedMarginChanged();
    void maximizeClicked();

  private:
    bool overButton(int x, int y) const;
    void setHovered(bool hovered);
    void setMaximizedMargin(qreal margin);
#ifdef Q_OS_WIN
    bool frameMessage(const tagMSG *msg, qintptr *result);
    bool buttonMessage(const tagMSG *msg, qintptr *result);
#endif
    static QStringList readLinuxButtons();

    QPointer<QQuickItem> m_button;
    bool m_hovered = false;
    qreal m_maximizedMargin = 0;
    QStringList m_linuxButtons;
    bool m_keepFullScreenSize = false;
    QRect m_normalFrame;
};
