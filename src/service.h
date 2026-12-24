// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "space.h"

#include <QHash>
#include <QObject>
#include <QSettings>
#include <QTimer>

// What the window and Dynamic Island see of the free space, and the notices of the desktop. It only looks.
class Service : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroCleaner")

public:
    using Source = std::function<QList<Disk>()>;
    explicit Service(Source source = Space::now, QObject *parent = nullptr);
    bool claim();
    void start();

public Q_SLOTS:
    Q_SCRIPTABLE QString State() const; // {notices, disks: [{path, name, size, used, free, level, removable, readOnly}]}, level 0 to 2, bytes
    Q_SCRIPTABLE void Look(); // now, and not only at the next time
    Q_SCRIPTABLE void SetNotices(bool on);
    Q_SCRIPTABLE void Open(const QString &path); // the window, at this disk

Q_SIGNALS:
    Q_SCRIPTABLE void Changed(); // by enough to be seen: a hundredth of what is free, or the level

private Q_SLOTS:
    void acted(uint number, const QString &action);
    void closed(uint number, uint reason);

private:
    void tell(const Disk &disk);

    Source m_source;
    QSettings m_settings;
    Watch m_watch;
    QList<Disk> m_disks, m_said;
    QTimer m_timer;
    QHash<uint, QString> m_shown;
};
