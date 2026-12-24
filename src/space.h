// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <functional>

// The file systems that a person can fill, and when one of them is filling up.
struct Disk {
    enum Level { Fine, Low, VeryLow };
    QByteArray path, source, type;
    bool readOnly = false, removable = false;
    qint64 size = 0, free = 0; // for this person: what is kept for root isn't free
    qint64 used = 0;
    Level level = Fine;
};

namespace Space
{
// From /proc/self/mountinfo: real disks once each. No images (squashfs, iso), snaps, memory, network or boot partitions.
// A network that doesn't answer isn't asked, so nothing here can hang on it
QList<Disk> mounted(const QByteArray &mountinfo);
bool measure(Disk &disk);
QList<Disk> now(); // both, for this computer
// Low: less than a tenth and less than 10 GB, so neither a small nor a huge disk is told about too early or too late.
// Very low: less than 3% and less than 2 GB
qint64 low(qint64 size);
qint64 veryLow(qint64 size);
Disk::Level level(qint64 size, qint64 free);
}

// Once for each disk and level: another notice only after there was clearly more room again (one and a half times the limit).
class Watch
{
public:
    using Told = QHash<QByteArray, int>; // by source: the worst level that was told
    explicit Watch(Told told = {}) : m_told(std::move(told)) {}
    QList<Disk> look(const QList<Disk> &disks); // those worth a notice now
    const Told &told() const { return m_told; }
    // Seconds until the next look: 5 minutes, one when it isn't far from a limit
    static int pause(const QList<Disk> &disks);

private:
    Told m_told;
    QHash<QByteArray, bool> m_met;
};
