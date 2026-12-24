// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"
#include "text.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSettings>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace
{
const QString Name = QStringLiteral(APP_ID), Path = u"/Disks"_s;
}

Desk::Desk(const QString &home, Source source, QObject *parent)
    : QObject(parent)
    , m_home(home.isEmpty() ? Places::own() : Places::at(home.toStdString()))
    , m_source(source ? std::move(source) : Source(Space::now))
    , m_usage(&m_home)
    , m_cleanup(&m_home)
{
    connect(&m_cleanup, &Cleanup::done, this, &Desk::refresh);
    refresh();
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Name, Path, Name, u"Changed"_s, this, SLOT(fetch()));
    auto *watcher = new QDBusServiceWatcher(Name, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &Desk::fetch);
    fetch();
}

qreal Desk::pace() const
{
    return qBound(0.0, QSettings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/kdeglobals"_s, QSettings::IniFormat).value(u"KDE/AnimationDurationFactor"_s, 1.0).toDouble(), 4.0);
}

void Desk::refresh()
{
    QVariantList disks;
    for (const Disk &disk : m_source())
        disks << QVariantMap{{u"path"_s, QString::fromUtf8(disk.path)}, {u"name"_s, Text::disk(disk.path)}, {u"size"_s, double(disk.size)}, {u"used"_s, double(disk.used)}, {u"free"_s, double(disk.free)}, {u"level"_s, int(disk.level)}, {u"removable"_s, disk.removable}, {u"readOnly"_s, disk.readOnly}};
    if (disks == m_disks)
        return;
    m_disks = disks;
    Q_EMIT disksChanged();
}

void Desk::fetch()
{
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(Name, Path, Name, u"State"_s)), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch] {
        watch->deleteLater();
        m_state = QJsonDocument::fromJson(watch->reply().arguments().value(0).toString().toUtf8()).object().toVariantMap(); // an error has no "notices"
        Q_EMIT stateChanged();
    });
    refresh();
}

void Desk::tell(const QString &method, const QVariantList &arguments)
{
    auto call = QDBusMessage::createMethodCall(Name, Path, Name, method);
    call.setArguments(arguments);
    QDBusConnection::sessionBus().asyncCall(call);
}

QString Desk::size(double bytes) const { return Text::size(qint64(bytes)); }
QString Desk::number(double n) const { return QLocale().toString(qint64(n)); }

QString Desk::date(double ms) const
{
    return ms > 0 ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(qint64(ms)).date(), u"d MMM yyyy"_s) : QString();
}

void Desk::copy(const QString &text) { QGuiApplication::clipboard()->setText(text); }
