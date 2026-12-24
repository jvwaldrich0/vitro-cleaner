// SPDX-License-Identifier: GPL-3.0-or-later
#include "service.h"
#include "text.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace
{
const QString Bell = u"org.freedesktop.Notifications"_s, BellPath = u"/org/freedesktop/Notifications"_s;

Watch::Told told(const QSettings &settings)
{
    Watch::Told out;
    for (const QVariantMap all = settings.value(u"told"_s).toMap(); const auto &[source, level] : all.asKeyValueRange())
        out.insert(source.toUtf8(), level.toInt());
    return out;
}
}

Service::Service(Source source, QObject *parent)
    : QObject(parent)
    , m_source(std::move(source))
    , m_settings(QSettings::defaultFormat(), QSettings::UserScope, u"vitro-cleaner"_s, u"vitro-cleanerd"_s)
    , m_watch(told(m_settings))
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::VeryCoarseTimer); // together with what else wakes up in that second
    connect(&m_timer, &QTimer::timeout, this, &Service::Look);
}

bool Service::claim()
{
    auto bus = QDBusConnection::sessionBus();
    return bus.isConnected() && bus.registerObject(u"/Disks"_s, this, QDBusConnection::ExportScriptableContents) && bus.registerService(QStringLiteral(APP_ID));
}

void Service::start()
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Bell, BellPath, Bell, u"ActionInvoked"_s, this, SLOT(acted(uint, QString)));
    bus.connect(Bell, BellPath, Bell, u"NotificationClosed"_s, this, SLOT(closed(uint, uint)));
    Look();
}

void Service::Look()
{
    m_disks = m_source();
    const Watch::Told before = m_watch.told();
    const QList<Disk> news = m_watch.look(m_disks);
    if (m_watch.told() != before) {
        QVariantMap all;
        for (const auto &[source, level] : m_watch.told().asKeyValueRange())
            all.insert(QString::fromUtf8(source), level);
        m_settings.setValue(u"told"_s, all);
        m_settings.sync();
    }
    if (m_settings.value(u"notices"_s, true).toBool())
        for (const Disk &disk : news)
            tell(disk);
    m_timer.start(Watch::pause(m_disks) * 1000);

    const bool same = m_said.size() == m_disks.size() && std::equal(m_said.cbegin(), m_said.cend(), m_disks.cbegin(), [](const Disk &a, const Disk &b) { return a.path == b.path && a.size == b.size && a.level == b.level && qAbs(a.free - b.free) * 100 <= b.free; });
    if (!same) {
        m_said = m_disks;
        Q_EMIT Changed();
    }
}

QString Service::State() const
{
    QJsonArray disks;
    for (const Disk &disk : m_disks)
        disks.append(QJsonObject{{u"path"_s, QString::fromUtf8(disk.path)}, {u"name"_s, Text::disk(disk.path)}, {u"size"_s, disk.size}, {u"used"_s, disk.used}, {u"free"_s, disk.free}, {u"level"_s, int(disk.level)}, {u"removable"_s, disk.removable}, {u"readOnly"_s, disk.readOnly}});
    return QString::fromUtf8(QJsonDocument(QJsonObject{{u"notices"_s, m_settings.value(u"notices"_s, true).toBool()}, {u"disks"_s, disks}}).toJson(QJsonDocument::Compact));
}

void Service::SetNotices(bool on)
{
    m_settings.setValue(u"notices"_s, on);
    m_settings.sync();
    Q_EMIT Changed();
}

void Service::Open(const QString &path)
{
    const QString window = QStringLiteral(APP_ID) + u".Window"_s;
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(window, u"/Window"_s, window, u"Show"_s) << path);
}

void Service::tell(const Disk &disk)
{
    const QString title = (disk.level == Disk::VeryLow ? tr("Almost no space left: %1") : tr("Little space left: %1")).arg(Text::disk(disk.path));
    const QString text = tr("%1 of %2 are free. Vitro Cleaner shows what takes the room.").arg(Text::size(disk.free), Text::size(disk.size)), open = tr("See what takes the room");
    auto call = QDBusMessage::createMethodCall(Bell, BellPath, Bell, u"Notify"_s);
    const QVariantMap hints{{u"desktop-entry"_s, QStringLiteral(APP_ID)}, {u"urgency"_s, QVariant::fromValue(uchar(1))}, {u"category"_s, u"x-vitro.disk"_s}};
    call << u"Vitro Cleaner"_s << 0u << QStringLiteral(APP_ID) << title << text.toHtmlEscaped() << QStringList{u"default"_s, open, u"open"_s, open} << hints << -1;
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 10000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, path = QString::fromUtf8(disk.path)] {
        const QDBusPendingReply<uint> reply = *watch;
        watch->deleteLater();
        if (!reply.isError())
            m_shown.insert(reply.value(), path);
    });
}

void Service::acted(uint number, const QString &)
{
    if (const auto it = m_shown.constFind(number); it != m_shown.cend())
        Open(*it);
}

void Service::closed(uint number, uint)
{
    m_shown.remove(number);
}
