#include "portal_shortcuts.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>

namespace {

const QString portalService = QStringLiteral("org.freedesktop.portal.Desktop");
const QString portalPath = QStringLiteral("/org/freedesktop/portal/desktop");
const QString shortcutsInterface = QStringLiteral("org.freedesktop.portal.GlobalShortcuts");
const QString requestInterface = QStringLiteral("org.freedesktop.portal.Request");

struct PortalShortcut {
    QString id;
    QVariantMap properties;
};

QDBusArgument &operator<<(QDBusArgument &argument, const PortalShortcut &shortcut) {
    argument.beginStructure();
    argument << shortcut.id << shortcut.properties;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, PortalShortcut &shortcut) {
    argument.beginStructure();
    argument >> shortcut.id >> shortcut.properties;
    argument.endStructure();
    return argument;
}

} // namespace

Q_DECLARE_METATYPE(PortalShortcut)

PortalShortcuts::PortalShortcuts(QObject *parent) : QObject(parent) {
    qDBusRegisterMetaType<PortalShortcut>();
    qDBusRegisterMetaType<QList<PortalShortcut>>();
    QDBusConnection::sessionBus().connect(portalService, portalPath, shortcutsInterface, QStringLiteral("Activated"),
                                          this, SLOT(onActivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
}

bool PortalShortcuts::available() {
    QDBusMessage get = QDBusMessage::createMethodCall(
        portalService, portalPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    get << shortcutsInterface << QStringLiteral("version");
    const QDBusMessage reply = QDBusConnection::sessionBus().call(get, QDBus::Block, 2000);
    return reply.type() == QDBusMessage::ReplyMessage;
}

QString PortalShortcuts::portalTrigger(const QString &shortcut) {
    QStringList parts = shortcut.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    if (shortcut.endsWith(QStringLiteral("++")))
        parts.append(QStringLiteral("plus"));
    QStringList trigger;
    for (int i = 0; i < parts.size(); ++i) {
        const QString part = parts.at(i);
        if (i < parts.size() - 1) {
            trigger << (part == QStringLiteral("Ctrl") ? QStringLiteral("CTRL") : part.toUpper());
            continue;
        }
        // The key itself is an XKB key name: lower case for letters and space, as named for the rest.
        static const QHash<QString, QString> names{
            {"-", "minus"},      {"[", "bracketleft"},  {"]", "bracketright"},    {";", "semicolon"},
            {"'", "apostrophe"}, {",", "comma"},        {".", "period"},          {"/", "slash"},
            {"\\", "backslash"}, {"PageUp", "Page_Up"}, {"PageDown", "Page_Down"}};
        if (names.contains(part))
            trigger << names.value(part);
        else if (part.size() == 1)
            trigger << part.toLower();
        else if (part == QStringLiteral("Space") || part == QStringLiteral("Plus") || part == QStringLiteral("Equal"))
            trigger << part.toLower();
        else
            trigger << part;
    }
    return trigger.join(QLatin1Char('+'));
}

QString PortalShortcuts::requestPath(const QString &token) const {
    QString sender = QDBusConnection::sessionBus().baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    return portalPath + QStringLiteral("/request/") + sender + QLatin1Char('/') + token;
}

void PortalShortcuts::bind(const QList<QPair<QString, QPair<QString, QString>>> &shortcuts) {
    m_pending = shortcuts;
    // A session's shortcuts are bound once, so changed ones go to a new session.
    close();
    // Each session gets its own name, so one still open on the desktop's side doesn't block the next.
    const QString token = QStringLiteral("cassettecat%1").arg(++m_tokenCount);
    request(token, SLOT(onSessionCreated(uint, QVariantMap)));
    QDBusMessage create =
        QDBusMessage::createMethodCall(portalService, portalPath, shortcutsInterface, QStringLiteral("CreateSession"));
    create << QVariantMap{{QStringLiteral("handle_token"), token}, {QStringLiteral("session_handle_token"), token}};
    watch(QDBusConnection::sessionBus().asyncCall(create));
}

void PortalShortcuts::request(const QString &token, const char *slot) {
    endRequest();
    // The reply comes as a signal on a request object, so it's listened for before the call can answer.
    m_request = requestPath(token);
    m_requestSlot = slot;
    QDBusConnection::sessionBus().connect(portalService, m_request, requestInterface, QStringLiteral("Response"), this,
                                          slot);
}

void PortalShortcuts::endRequest() {
    if (m_request.isEmpty())
        return;
    QDBusConnection::sessionBus().disconnect(portalService, m_request, requestInterface, QStringLiteral("Response"),
                                             this, m_requestSlot);
    m_request.clear();
}

void PortalShortcuts::watch(const QDBusPendingCall &call) {
    auto *watcher = new QDBusPendingCallWatcher(call, this);
    // A call refused outright has no request to answer it, so its error is the only reply.
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, request = m_request](QDBusPendingCallWatcher *w) {
        if (w->isError() && request == m_request) {
            endRequest();
            emit failed();
        }
        w->deleteLater();
    });
}

void PortalShortcuts::onSessionCreated(uint response, const QVariantMap &results) {
    endRequest();
    if (response != 0) {
        emit failed();
        return;
    }
    m_session = QDBusObjectPath(results.value(QStringLiteral("session_handle")).toString());
    sendBind();
}

void PortalShortcuts::sendBind() {
    QList<PortalShortcut> list;
    for (const auto &entry : m_pending)
        list.append({entry.first,
                     {{QStringLiteral("description"), entry.second.first},
                      {QStringLiteral("preferred_trigger"), entry.second.second}}});
    const QString token = QStringLiteral("cassettecat%1").arg(++m_tokenCount);
    request(token, SLOT(onShortcutsBound(uint, QVariantMap)));
    QDBusMessage bind =
        QDBusMessage::createMethodCall(portalService, portalPath, shortcutsInterface, QStringLiteral("BindShortcuts"));
    bind << QVariant::fromValue(m_session) << QVariant::fromValue(list) << QString()
         << QVariantMap{{QStringLiteral("handle_token"), token}};
    watch(QDBusConnection::sessionBus().asyncCall(bind));
}

void PortalShortcuts::onShortcutsBound(uint response, const QVariantMap &results) {
    endRequest();
    if (response != 0) {
        emit failed();
        return;
    }
    QList<PortalShortcut> granted;
    results.value(QStringLiteral("shortcuts")).value<QDBusArgument>() >> granted;
    emit bound(int(granted.size()));
}

void PortalShortcuts::onActivated(const QDBusObjectPath &session, const QString &shortcutId, qulonglong,
                                  const QVariantMap &) {
    if (session == m_session)
        emit activated(shortcutId);
}

void PortalShortcuts::close() {
    // A request still waiting on the user is dropped too, so approving it later binds nothing.
    endRequest();
    if (m_session.path().isEmpty())
        return;
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(
        portalService, m_session.path(), QStringLiteral("org.freedesktop.portal.Session"), QStringLiteral("Close")));
    m_session = QDBusObjectPath();
}
