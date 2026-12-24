// SPDX-License-Identifier: GPL-3.0-or-later
#include "space.h"

#include <QFile>
#include <algorithm>
#include <sys/statvfs.h>

namespace
{
QByteArray plain(const QByteArray &text) // \040 is a space
{
    QByteArray out;
    for (qsizetype i = 0; i < text.size(); ++i) {
        bool octal = false;
        const int value = text[i] == '\\' ? text.mid(i + 1, 3).toInt(&octal, 8) : 0;
        out += octal ? char(value) : text[i];
        i += octal ? 3 : 0;
    }
    return out;
}
}

QList<Disk> Space::mounted(const QByteArray &mountinfo)
{
    static const QList<QByteArray> types{"ext2", "ext3", "ext4", "btrfs", "xfs", "f2fs", "bcachefs", "zfs", "jfs", "reiserfs", "nilfs2", "vfat", "exfat", "ntfs", "ntfs3", "fuseblk"};
    QList<Disk> out;
    for (const QByteArray &line : mountinfo.split('\n')) {
        // 36 35 98:0 /root /mount rw,relatime shared:1 - ext4 /dev/sda1 rw
        const QList<QByteArray> halves = QByteArray(line).replace(" - ", "\n").split('\n');
        if (halves.size() != 2)
            continue;
        const QList<QByteArray> left = halves[0].split(' '), right = halves[1].split(' ');
        if (left.size() < 6 || right.size() < 3 || !types.contains(right[0]))
            continue;
        Disk disk{plain(left[4]), plain(right[1]), right[0]};
        disk.readOnly = left[5].split(',').contains("ro") || right[2].split(',').contains("ro");
        const auto under = [&](const char *folder) { return disk.path == folder || disk.path.startsWith(QByteArray(folder) + '/'); };
        if (disk.source.startsWith("/dev/loop") || under("/boot") || under("/efi") || under("/snap") || under("/var/lib/snapd") || under("/var/lib/docker") || under("/var/lib/containers"))
            continue;
        disk.removable = under("/run/media") || under("/media");
        // The same disk mounted in several places, as the parts of btrfs: the shortest path, and one that can be written
        const auto same = std::find_if(out.begin(), out.end(), [&](const Disk &other) { return other.source == disk.source; });
        if (same == out.end())
            out << disk;
        else if (std::pair(disk.readOnly, disk.path.size()) < std::pair(same->readOnly, same->path.size()))
            *same = disk;
    }
    std::sort(out.begin(), out.end(), [](const Disk &a, const Disk &b) { return a.path < b.path; });
    return out;
}

bool Space::measure(Disk &disk)
{
    struct statvfs s;
    if (statvfs(disk.path.constData(), &s) != 0 || !s.f_blocks)
        return false;
    const qint64 block = qint64(s.f_frsize);
    disk.size = qint64(s.f_blocks) * block;
    disk.free = qint64(s.f_bavail) * block;
    disk.used = qint64(s.f_blocks - s.f_bfree) * block;
    disk.readOnly = disk.readOnly || (s.f_flag & ST_RDONLY);
    disk.level = disk.readOnly ? Disk::Fine : level(disk.size, disk.free);
    return true;
}

QList<Disk> Space::now()
{
    QFile file(QStringLiteral("/proc/self/mountinfo"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QList<Disk> out;
    for (Disk disk : mounted(file.readAll()))
        if (measure(disk))
            out << disk;
    return out;
}

qint64 Space::low(qint64 size) { return qMin<qint64>(size / 10, 10'000'000'000); }
qint64 Space::veryLow(qint64 size) { return qMin<qint64>(size * 3 / 100, 2'000'000'000); }
Disk::Level Space::level(qint64 size, qint64 free) { return free < veryLow(size) ? Disk::VeryLow : free < low(size) ? Disk::Low : Disk::Fine; }

QList<Disk> Watch::look(const QList<Disk> &disks)
{
    QList<Disk> out;
    QHash<QByteArray, bool> met;
    for (const Disk &disk : disks) {
        if (disk.readOnly)
            continue;
        met.insert(disk.source, true);
        const bool fresh = !m_met.contains(disk.source);
        int told = m_told.value(disk.source, Disk::Fine);
        if (told == Disk::VeryLow && disk.free >= Space::veryLow(disk.size) * 3 / 2)
            told = Disk::Low;
        if (told == Disk::Low && disk.free >= Space::low(disk.size) * 3 / 2)
            told = Disk::Fine;
        if (disk.level > told) {
            // A stick that came full is as its owner wants it: only what fills up while it is here is news
            if (!(fresh && disk.removable))
                out << disk;
            told = disk.level;
        }
        told ? void(m_told.insert(disk.source, told)) : void(m_told.remove(disk.source));
    }
    m_met = met;
    return out;
}

int Watch::pause(const QList<Disk> &disks)
{
    const bool near = std::any_of(disks.begin(), disks.end(), [](const Disk &disk) { return !disk.readOnly && disk.level < Disk::VeryLow && disk.free < 2 * (disk.level == Disk::Low ? Space::veryLow(disk.size) : Space::low(disk.size)); });
    return near ? 60 : 300;
}
