// SPDX-License-Identifier: GPL-3.0-or-later
// Which disks are watched, when there is a notice and when there is none, and the service on a bus of its own.
#include "service.h"
#include "tree.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

static constexpr qint64 GB = 1'000'000'000;
static Disk disk(const char *path, qint64 size, qint64 free, bool removable = false)
{
    Disk out{path, QByteArray("/dev/") + path, "ext4"};
    out.size = size;
    out.free = free;
    out.used = size - free;
    out.removable = removable;
    out.level = Space::level(size, free);
    return out;
}

class Desktop : public QObject // shows the notices
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    struct Notice { QString title, text; QStringList actions; };
    QList<Notice> all;

public Q_SLOTS:
    Q_SCRIPTABLE uint Notify(const QString &, uint, const QString &, const QString &title, const QString &text, const QStringList &actions, const QVariantMap &, int)
    {
        all << Notice{title, text, actions};
        return uint(all.size());
    }

Q_SIGNALS:
    Q_SCRIPTABLE void ActionInvoked(uint number, const QString &action);
    Q_SCRIPTABLE void NotificationClosed(uint number, uint reason);
};

class Window : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroCleaner.Window")

public:
    QStringList shown;

public Q_SLOTS:
    Q_SCRIPTABLE void Show(const QString &path) { shown << path; }
};

class TestSpace : public QObject
{
    Q_OBJECT
    Desktop m_desktop;
    Window m_window;

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        auto bus = QDBusConnection::sessionBus();
        // only on the bus of these tests, where nobody shows notices
        QVERIFY(bus.registerService(u"org.freedesktop.Notifications"_s));
        QVERIFY(bus.registerObject(u"/org/freedesktop/Notifications"_s, &m_desktop, QDBusConnection::ExportScriptableContents));
        QVERIFY(bus.registerService(QStringLiteral(APP_ID) + u".Window"_s));
        QVERIFY(bus.registerObject(u"/Window"_s, &m_window, QDBusConnection::ExportScriptableContents));
    }
    void theDisksThatCount()
    {
        const QByteArray info = R"(22 1 0:21 / /proc rw,nosuid - proc proc rw
24 1 0:5 / /dev rw,nosuid - devtmpfs dev rw
28 1 259:2 / / rw,relatime shared:1 - ext4 /dev/nvme0n1p2 rw
29 28 259:1 / /boot rw,relatime shared:2 - vfat /dev/nvme0n1p1 rw
30 28 259:1 / /efi rw,relatime shared:2 - vfat /dev/nvme0n1p1 rw
31 28 0:40 / /tmp rw,nosuid - tmpfs tmpfs rw
32 28 7:0 / /snap/core/1 ro,nodev - squashfs /dev/loop0 ro
33 28 7:1 / /mnt/image ro,nodev - ext4 /dev/loop1 ro
34 28 11:0 / /run/media/ana/FILM ro,nosuid - iso9660 /dev/sr0 ro
35 28 8:1 / /run/media/ana/My\040Stick rw,nosuid - vfat /dev/sda1 rw
36 28 8:17 / /mnt/old ro,relatime - ext4 /dev/sdb1 ro
37 28 8:33 / /mnt/forced rw,relatime - ext4 /dev/sdc1 ro
38 28 0:50 / /mnt/net rw,relatime - nfs4 server:/share rw
39 28 0:51 / /mnt/ssh rw,relatime - fuse.sshfs me@server:/ rw
40 28 0:60 /@home /home rw,relatime shared:9 - btrfs /dev/mapper/data rw
41 28 0:60 /@ /mnt/data/all rw,relatime shared:9 - btrfs /dev/mapper/data rw
42 28 0:60 /@srv /srv ro,relatime shared:9 - btrfs /dev/mapper/data rw
43 28 0:70 / /var/lib/docker/overlay2/x rw - overlay overlay rw
44 28 259:2 /home/ana /mnt/bind rw,relatime shared:1 - ext4 /dev/nvme0n1p2 rw
broken line
45 28
)";
        QStringList out;
        for (const Disk &one : Space::mounted(info))
            out << QString::fromUtf8(one.path) + (one.readOnly ? u" ro"_s : u""_s) + (one.removable ? u" removable"_s : u""_s);
        QCOMPARE(out, (QStringList{u"/"_s, u"/home"_s, u"/mnt/forced ro"_s, u"/mnt/old ro"_s, u"/run/media/ana/My Stick removable"_s}));
        QVERIFY(Space::mounted({}).isEmpty());
    }
    void thisComputer() // whatever it has: only that the numbers make sense
    {
        for (const Disk &one : Space::now())
            QVERIFY(one.size > 0 && one.free >= 0 && one.used >= 0 && one.free + one.used <= one.size);
    }
    void limits()
    {
        QCOMPARE(Space::low(500 * GB), 10 * GB);
        QCOMPARE(Space::low(32 * GB), 32 * GB / 10);
        QCOMPARE(Space::veryLow(500 * GB), 2 * GB);
        QCOMPARE(Space::level(500 * GB, 10 * GB), Disk::Fine);
        QCOMPARE(Space::level(500 * GB, 10 * GB - 1), Disk::Low);
        QCOMPARE(Space::level(500 * GB, 2 * GB - 1), Disk::VeryLow);
        QCOMPARE(Space::level(16 * GB, 2 * GB), Disk::Fine); // a small disk isn't always "low"
        QCOMPARE(Space::level(16 * GB, 0), Disk::VeryLow);
    }
    void oneNoticeForEach()
    {
        Watch watch;
        const auto look = [&](qint64 free) { return watch.look({disk("a", 500 * GB, free)}).size(); };
        QCOMPARE(look(100 * GB), 0);
        QCOMPARE(look(9 * GB), 1);
        QCOMPARE(look(8 * GB), 0); // told
        QCOMPARE(look(11 * GB), 0); // a little more room, and less again: still the same news
        QCOMPARE(look(9 * GB), 0);
        QCOMPARE(look(1 * GB), 1); // worse is news
        QCOMPARE(look(25 * GB / 10), 0);
        QCOMPARE(look(1 * GB), 0);
        QCOMPARE(look(4 * GB), 0); // clearly more than very low
        QCOMPARE(look(1 * GB), 1);
        QCOMPARE(look(16 * GB), 0); // clearly more than low
        QCOMPARE(look(9 * GB), 1);
        // what was told survives the service
        Watch next(watch.told());
        QCOMPARE(next.look({disk("a", 500 * GB, 9 * GB)}).size(), 0);
        // straight to very low: one, not two
        Watch other;
        QCOMPARE(other.look({disk("a", 500 * GB, GB)}).size(), 1);
        QCOMPARE(other.look({disk("a", 500 * GB, GB)}).size(), 0);
    }
    void sticksAndReadOnlyOnes()
    {
        Watch watch;
        Disk stick = disk("stick", 16 * GB, 0, true);
        QCOMPARE(watch.look({stick}).size(), 0); // it came full
        QCOMPARE(watch.look({}).size(), 0);
        QCOMPARE(watch.look({stick}).size(), 0);
        QCOMPARE(watch.look({disk("other", 16 * GB, 8 * GB, true)}).size(), 0);
        QCOMPARE(watch.look({disk("other", 16 * GB, GB, true)}).size(), 1); // it filled up while it was here
        Disk image = disk("image", 4 * GB, 0);
        image.readOnly = true;
        QCOMPARE(watch.look({image}).size(), 0);
        QCOMPARE(Watch::pause({image}), 300);
    }
    void howOften()
    {
        QCOMPARE(Watch::pause({disk("a", 500 * GB, 100 * GB)}), 300);
        QCOMPARE(Watch::pause({disk("a", 500 * GB, 15 * GB)}), 60);
        QCOMPARE(Watch::pause({disk("a", 500 * GB, 7 * GB)}), 300); // low was told, very low is far
        QCOMPARE(Watch::pause({disk("a", 500 * GB, 3 * GB)}), 60);
        QCOMPARE(Watch::pause({disk("a", 500 * GB, GB)}), 300); // there is nothing more to tell
        QCOMPARE(Watch::pause({}), 300);
    }
    void theService()
    {
        QList<Disk> disks{disk("/", 500 * GB, 100 * GB), disk("/run/media/ana/<b>Stick", 16 * GB, 8 * GB, true)};
        Service service([&] { return disks; });
        QVERIFY(service.claim());
        Service second([&] { return disks; });
        QSignalSpy changed(&service, &Service::Changed);
        service.start();
        QCOMPARE(changed.size(), 1);
        // From another process, as the island asks it
        const auto state = [] {
            QProcess process;
            process.start(u"gdbus"_s, {u"call"_s, u"--session"_s, u"--dest"_s, QStringLiteral(APP_ID), u"--object-path"_s, u"/Disks"_s, u"--method"_s, QStringLiteral(APP_ID) + u".State"_s});
            (void)QTest::qWaitFor([&] { return process.state() == QProcess::NotRunning; }, 10000);
            return process.readAllStandardOutput();
        };
        if (!QStandardPaths::findExecutable(u"gdbus"_s).isEmpty())
            QVERIFY(state().contains("\"free\":100000000000"));
        const QJsonObject said = QJsonDocument::fromJson(service.State().toUtf8()).object();
        QCOMPARE(said["disks"_L1].toArray().size(), 2);
        QCOMPARE(said["notices"_L1].toBool(), true);

        disks[0].free -= 1000; // nobody would see it
        service.Look();
        QCOMPARE(changed.size(), 1);
        disks[0].free -= 5 * GB;
        service.Look();
        QCOMPARE(changed.size(), 2);
        QCOMPARE(m_desktop.all.size(), 0);

        disks[0] = disk("/", 500 * GB, 9 * GB);
        disks[1] = disk("/run/media/ana/<b>Stick", 16 * GB, GB, true);
        service.Look();
        QTRY_COMPARE(m_desktop.all.size(), 2);
        service.Look();
        QTest::qWait(100);
        QCOMPARE(m_desktop.all.size(), 2);
        QVERIFY2(m_desktop.all[0].text.contains(u"9"_s) && m_desktop.all[0].text.contains(u"500"_s), qPrintable(m_desktop.all[0].text));
        QVERIFY(m_desktop.all[1].title.contains(u"<b>Stick"_s)); // a title is plain text
        QVERIFY(!m_desktop.all[1].text.contains(u'<'));

        Q_EMIT m_desktop.ActionInvoked(99, u"default"_s); // of another program
        Q_EMIT m_desktop.ActionInvoked(2, u"default"_s);
        QTRY_COMPARE(m_window.shown, QStringList{u"/run/media/ana/<b>Stick"_s});
        Q_EMIT m_desktop.NotificationClosed(1, 2);
        Q_EMIT m_desktop.ActionInvoked(1, u"default"_s);
        QTest::qWait(100);
        QCOMPARE(m_window.shown.size(), 1);

        service.SetNotices(false);
        disks[0] = disk("/", 500 * GB, GB);
        service.Look();
        QTest::qWait(100);
        QCOMPARE(m_desktop.all.size(), 2);
        service.SetNotices(true);
        service.Look(); // what happened meanwhile isn't told late
        QTest::qWait(100);
        QCOMPARE(m_desktop.all.size(), 2);
    }
};

QTEST_GUILESS_MAIN(TestSpace)
#include "tst_space.moc"
