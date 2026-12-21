/*
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "../src/clipboard.h"
#include "../src/remotedesktop.h"
#include "../src/x11/x11clipboard.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QProcess>
#include <QStandardPaths>
#include <QTest>

#include <algorithm>
#include <iterator>
#include <memory>
#include <unistd.h>
#include <xcb/xcb.h>

using namespace Qt::StringLiterals;

namespace {
const QString s_portalPath = u"/org/freedesktop/portal/desktop"_s;
const QString s_clipboardInterface = u"org.freedesktop.impl.portal.Clipboard"_s;

struct OwnerChange {
    QString session;
    QStringList mimeTypes;
    bool isOwner = false;
};
} // namespace

// Runs on its own X server, so that it never touches the clipboard of the session it is started from.
class ClipboardPortalTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void externalChangeWithoutSessions();
    void externalChangeReachesEverySession();
    void onlyStartedClipboardSessionsAreNotified();
    void sessionOwnershipIsReportedPerSession();
    void closedSessionIsNotNotified();

public Q_SLOTS:
    void recordOwnerChange(const QDBusMessage& message);

private:
    std::unique_ptr<X11Clipboard> createClipboard();
    RemoteDesktopSession* createSession(const QString& name, bool clipboard = true, bool started = true);
    void setClipboard(X11Clipboard* clipboard, const QDBusObjectPath& session, uint serial);
    void setExternalClipboard();
    QList<OwnerChange> changesFor(const RemoteDesktopSession* session) const;

    QProcess m_xServer;
    QByteArray m_display;
    QDBusConnection m_receiver{QString()};
    std::unique_ptr<QObject> m_portalObject;
    X11Clipboard* m_backend = nullptr;
    ClipboardPortal* m_portal = nullptr;
    std::unique_ptr<X11Clipboard> m_externalClient;
    QList<RemoteDesktopSession*> m_sessions;
    QList<OwnerChange> m_changes;
    uint m_externalSerial = 0;
    int m_sessionCounter = 0;
};

void ClipboardPortalTest::initTestCase()
{
    const QString xvfb = QStandardPaths::findExecutable(u"Xvfb"_s);
    if (xvfb.isEmpty()) {
        QSKIP("Xvfb is not available");
    }
    m_xServer.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_xServer.start(xvfb, {u"-displayfd"_s, u"1"_s, u"-screen"_s, u"0"_s, u"640x480x24"_s, u"-nolisten"_s, u"tcp"_s});
    QVERIFY(m_xServer.waitForStarted());
    while (!m_xServer.canReadLine()) {
        QVERIFY(m_xServer.waitForReadyRead(10000));
    }
    m_display = ":" + m_xServer.readLine().trimmed();

    QVERIFY(QDBusConnection::sessionBus().isConnected());
    // A connection of its own, so that signals have to be marshalled to get here.
    m_receiver = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"receiver"_s);
    QVERIFY(m_receiver.connect(QDBusConnection::sessionBus().baseService(),
        s_portalPath,
        s_clipboardInterface,
        u"SelectionOwnerChanged"_s,
        this,
        SLOT(recordOwnerChange(QDBusMessage))));
}

void ClipboardPortalTest::init()
{
    m_portalObject = std::make_unique<QObject>();
    auto backend = createClipboard();
    QVERIFY(backend);
    m_backend = backend.release();
    m_backend->setParent(m_portalObject.get());
    m_portal = new ClipboardPortal(m_portalObject.get(), m_backend);
    QVERIFY(QDBusConnection::sessionBus().registerObject(s_portalPath, m_portalObject.get(), QDBusConnection::ExportAdaptors));

    m_externalClient = createClipboard();
    QVERIFY(m_externalClient);
    QVERIFY(m_externalClient->initialize());
}

void ClipboardPortalTest::cleanup()
{
    for (RemoteDesktopSession* session : std::as_const(m_sessions)) {
        session->close();
    }
    m_sessions.clear();
    m_externalClient.reset();
    QDBusConnection::sessionBus().unregisterObject(s_portalPath);
    m_portalObject.reset();
    m_changes.clear();
}

void ClipboardPortalTest::recordOwnerChange(const QDBusMessage& message)
{
    const QVariantMap options = qdbus_cast<QVariantMap>(message.arguments().at(1));
    m_changes.append({message.arguments().at(0).value<QDBusObjectPath>().path(),
        options.value(u"mime_types"_s).toStringList(),
        options.value(u"session_is_owner"_s).toBool()});
}

std::unique_ptr<X11Clipboard> ClipboardPortalTest::createClipboard()
{
    int screen = 0;
    xcb_connection_t* connection = xcb_connect(m_display.constData(), &screen);
    if (xcb_connection_has_error(connection)) {
        xcb_disconnect(connection);
        return nullptr;
    }
    return std::make_unique<X11Clipboard>(connection, screen, true);
}

RemoteDesktopSession* ClipboardPortalTest::createSession(const QString& name, bool clipboard, bool started)
{
    const QString path = u"/org/freedesktop/portal/desktop/session/test/%1%2"_s.arg(name).arg(m_sessionCounter++);
    auto* session = new RemoteDesktopSession(this, u"org.example.Test"_s, path);
    m_sessions.append(session);
    if (clipboard) {
        m_portal->RequestClipboard(QDBusObjectPath(path), {});
    }
    session->setStarted(started);
    return session;
}

void ClipboardPortalTest::setClipboard(X11Clipboard* clipboard, const QDBusObjectPath& session, uint serial)
{
    clipboard->authorizeSession(session, true);
    clipboard->setSessionActive(session, true);
    const QDBusUnixFileDescriptor fd = clipboard->beginWrite(session, u"text/plain"_s, serial, nullptr);
    QVERIFY(fd.isValid());
    QCOMPARE(write(fd.fileDescriptor(), "text", 4), 4);
    QVERIFY(clipboard->completeWrite(session, serial, true, nullptr));
}

// Copies in another X11 client and waits until the portal has seen which formats it offers.
void ClipboardPortalTest::setExternalClipboard()
{
    bool seen = false;
    const auto connection = connect(m_backend, &X11Clipboard::selectionOwnerChanged, this, [&seen](const QDBusObjectPath&, const QStringList& mimeTypes) {
        seen = seen || !mimeTypes.isEmpty();
    });
    setClipboard(m_externalClient.get(), QDBusObjectPath(u"/external"_s), ++m_externalSerial);
    QTRY_VERIFY(seen);
    disconnect(connection);
}

QList<OwnerChange> ClipboardPortalTest::changesFor(const RemoteDesktopSession* session) const
{
    QList<OwnerChange> changes;
    std::ranges::copy_if(m_changes, std::back_inserter(changes), [session](const OwnerChange& change) {
        return change.session == session->handle();
    });
    return changes;
}

void ClipboardPortalTest::externalChangeWithoutSessions()
{
    QTest::failOnWarning();
    setExternalClipboard();
    QTest::qWait(100);
    QVERIFY(m_changes.isEmpty());
}

void ClipboardPortalTest::externalChangeReachesEverySession()
{
    QTest::failOnWarning();
    const auto* first = createSession(u"first"_s);
    const auto* second = createSession(u"second"_s);
    setExternalClipboard();
    QTRY_COMPARE(m_changes.size(), 2);
    for (const auto* session : {first, second}) {
        const auto changes = changesFor(session);
        QCOMPARE(changes.size(), 1);
        QVERIFY(changes.first().mimeTypes.contains(u"text/plain;charset=utf-8"_s));
        QVERIFY(!changes.first().isOwner);
    }
}

void ClipboardPortalTest::onlyStartedClipboardSessionsAreNotified()
{
    const auto* enabled = createSession(u"enabled"_s);
    createSession(u"noclipboard"_s, false);
    createSession(u"notstarted"_s, true, false);
    setExternalClipboard();
    QTRY_COMPARE(changesFor(enabled).size(), 1);
    QTest::qWait(100);
    QCOMPARE(m_changes.size(), 1);
}

void ClipboardPortalTest::sessionOwnershipIsReportedPerSession()
{
    const auto* owner = createSession(u"owner"_s);
    const auto* other = createSession(u"other"_s);
    setClipboard(m_backend, QDBusObjectPath(owner->handle()), 1);
    QTRY_COMPARE(m_changes.size(), 2);
    QCOMPARE(changesFor(owner).size(), 1);
    QCOMPARE(changesFor(other).size(), 1);
    QVERIFY(changesFor(owner).first().isOwner);
    QVERIFY(!changesFor(other).first().isOwner);
    QCOMPARE(changesFor(other).first().mimeTypes, QStringList{u"text/plain;charset=utf-8"_s});

    m_changes.clear();
    setExternalClipboard();
    QTRY_VERIFY(!changesFor(owner).isEmpty() && !changesFor(owner).last().mimeTypes.isEmpty());
    QTRY_VERIFY(!changesFor(other).isEmpty() && !changesFor(other).last().mimeTypes.isEmpty());
    for (const OwnerChange& change : std::as_const(m_changes)) {
        QVERIFY(!change.isOwner);
    }
}

void ClipboardPortalTest::closedSessionIsNotNotified()
{
    auto* closing = createSession(u"closing"_s);
    const auto* remaining = createSession(u"remaining"_s);
    setClipboard(m_backend, QDBusObjectPath(closing->handle()), 1);
    QTRY_COMPARE(m_changes.size(), 2);
    m_changes.clear();

    const QString closedHandle = closing->handle();
    m_sessions.removeOne(closing);
    closing->close();
    // The clipboard content went away together with its owner.
    QTRY_COMPARE(changesFor(remaining).size(), 1);
    QVERIFY(changesFor(remaining).first().mimeTypes.isEmpty());

    setExternalClipboard();
    QTRY_COMPARE(changesFor(remaining).size(), 2);
    QTest::qWait(100);
    QVERIFY(std::ranges::none_of(m_changes, [&closedHandle](const OwnerChange& change) {
        return change.session == closedHandle;
    }));
}

QTEST_MAIN(ClipboardPortalTest)

#include "clipboardportaltest.moc"
