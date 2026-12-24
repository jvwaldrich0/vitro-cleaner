// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "cleanup.h"
#include "space.h"
#include "usage.h"

// What the window works with: the disks, what takes the room in one of them, what can be cleaned, and the service.
class Desk : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(Usage *usage READ usage CONSTANT)
    Q_PROPERTY(Cleanup *cleanup READ cleanup CONSTANT)
    Q_PROPERTY(qreal pace READ pace CONSTANT)
    Q_PROPERTY(QString home READ home CONSTANT)
    Q_PROPERTY(QVariantList disks READ disks NOTIFY disksChanged) // [{path, name, size, used, free, level, removable, readOnly}]
    Q_PROPERTY(QVariantMap state READ state NOTIFY stateChanged) // of the service, empty without it

public:
    using Source = std::function<QList<Disk>()>;
    explicit Desk(const QString &home = {}, Source source = nullptr, QObject *parent = nullptr); // home: of the tests
    Usage *usage() { return &m_usage; }
    Cleanup *cleanup() { return &m_cleanup; }
    qreal pace() const;
    QString home() const { return QString::fromStdString(m_home.path); }
    QVariantList disks() const { return m_disks; }
    QVariantMap state() const { return m_state; }

    Q_INVOKABLE void refresh(); // the disks
    Q_INVOKABLE void tell(const QString &method, const QVariantList &arguments = {}); // to the service
    Q_INVOKABLE QString size(double bytes) const;
    Q_INVOKABLE QString number(double n) const;
    Q_INVOKABLE QString date(double ms) const;
    Q_INVOKABLE void copy(const QString &text);

Q_SIGNALS:
    void disksChanged();
    void stateChanged();

private Q_SLOTS:
    void fetch();

private:
    const Places::Home m_home;
    const Source m_source;
    Usage m_usage;
    Cleanup m_cleanup;
    QVariantList m_disks;
    QVariantMap m_state;
};
