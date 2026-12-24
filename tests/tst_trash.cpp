// SPDX-License-Identifier: GPL-3.0-or-later
// What is deleted, and above all what isn't: nothing but what was shown, whatever happens meanwhile.
#include "cleanup.h"
#include "running.h"
#include "tree.h"

#include <QSignalSpy>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <sys/mount.h>
#include <thread>

using namespace Qt::StringLiterals;

using All = std::map<std::string, std::string>;
static std::function<void(const std::string &)> hook;

struct House : Tree { // a home folder that was made for the test
    Places::Home home;
    House()
    {
        folder("home/.cache");
        folder("home/.local/share/Trash/files");
        folder("home/.local/share/Trash/info");
        write("home/Documents/letter", "precious");
        write("home/Documents/deep/er/photo", QByteArray(30000, 'p'));
        write("outside/keep", "precious");
        write("outside/a/keep", "precious");
        home = Places::at(at("home"));
        check();
    }
    static std::string files(const std::string &name = {}) { return "home/.local/share/Trash/files" + (name.empty() ? "" : '/' + name); }
    void info(const std::string &name, const std::string &from = "/somewhere") const { write("home/.local/share/Trash/info/" + name + ".trashinfo", QByteArray::fromStdString("[Trash Info]\nPath=" + Trash::encode(from) + "\nDeletionDate=2026-12-01T10:00:00\n")); }
    void thing(const std::string &name, int folders = 3, int each = 5) const
    {
        for (int i = 0; i < folders; ++i)
            for (int j = 0; j < each; ++j)
                write(files(name) + "/d" + std::to_string(i) + "/e/f" + std::to_string(j), QByteArray(5000, 'x'));
        info(name);
    }
    Outcome wipe(const std::string &name, bool *all = nullptr) const
    {
        const std::atomic<bool> stop = false;
        const Held::Fd dir = fd(files());
        Item item;
        Outcome out;
        if (!survey(dir, name, item, stop, true))
            qFatal("not there");
        if (hook)
            hook("shown");
        const bool good = ::wipe(dir, name, item, out, stop);
        if (all)
            *all = good;
        return out;
    }
    All others() const { All out = all("outside"); out.merge(all("home/Documents")); return out; }
};

class TestTrash : public QObject
{
    Q_OBJECT

    // Looks, chooses, cleans, and waits for the end
    static QVariantMap clean(Cleanup &cleanup, const QStringList &ids, const std::function<void()> &between = {})
    {
        look(cleanup);
        for (const QString &id : ids)
            cleanup.choose(id, true);
        if (between)
            between();
        QSignalSpy done(&cleanup, &Cleanup::done);
        cleanup.clean();
        if (cleanup.cleaning() && !done.count() && !done.wait(60000))
            qFatal("it never ended");
        const QVariantMap result = cleanup.result();
        wait(cleanup);
        return result;
    }
    static void wait(Cleanup &cleanup)
    {
        if (!QTest::qWaitFor([&] { return !cleanup.busy() && cleanup.looked(); }, 60000))
            qFatal("it never looked");
        QTest::qWait(10);
    }
    static void look(Cleanup &cleanup) { cleanup.look(); wait(cleanup); }
    static QStringList names(const QVariantMap &list)
    {
        QStringList out;
        for (const QVariant &one : list.value(u"items"_s).toList())
            out << one.toMap().value(u"name"_s).toString();
        out.sort();
        return out;
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (geteuid() == 0)
            QSKIP("not as root");
        qunsetenv("XDG_CACHE_HOME");
        qunsetenv("XDG_DATA_HOME");
        pause_ = [](const std::string &path) { if (hook) hook(path); };
    }
    void cleanup() { hook = nullptr; qunsetenv("XDG_CACHE_HOME"); qunsetenv("XDG_DATA_HOME"); }

    // ---- To the trash and back
    void thereAndBack_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::newRow("plain") << QByteArray("file.txt");
        QTest::newRow("new line") << QByteArray("a\nb");
        QTest::newRow("not text") << QByteArray("\xff\xfe\x01");
        QTest::newRow("percent") << QByteArray("100%25 of #1?");
        QTest::newRow("accents") << QByteArray("ação ☕");
        QTest::newRow("dash") << QByteArray("-rf *");
        QTest::newRow("longest") << QByteArray(255, 'n');
    }
    void thereAndBack()
    {
        QFETCH(QByteArray, name);
        House house;
        house.write("home/x/" + name.toStdString(), "text");
        const All before = house.all("home/x");
        const Held::Fd dir = house.fd("home/x");
        Held::Entry entry;
        QVERIFY(Held::look(dir, name.toStdString(), entry));
        auto trash = Trash::beside(house.home, dir, house.at("home/x"));
        QVERIFY(trash);
        const std::string there = trash->put(dir, name.toStdString(), entry.ino, house.at("home/x/") + name.toStdString());
        QVERIFY2(!there.empty(), strerror(errno));
        QVERIFY(house.all("home/x").empty());
        const auto list = trash->list();
        QCOMPARE(list.size(), 1u);
        QCOMPARE(list[0].name, there);
        QCOMPARE(list[0].from, house.at("home/x/") + name.toStdString());
        QVERIFY(std::abs(list[0].when - time(nullptr)) < 100);
        QCOMPARE(trash->back(there, dir, name.toStdString()), 0);
        QCOMPARE(house.all("home/x"), before);
        QVERIFY(house.all("home/.local/share/Trash/info").empty());
    }
    void nothingIsWrittenOver()
    {
        House house;
        const Held::Fd dir = house.fd("home");
        auto trash = Trash::beside(house.home, dir, house.at("home"));
        std::vector<std::string> there;
        for (int i = 0; i < 4; ++i) {
            house.write("home/same", QByteArray::number(i));
            Held::Entry entry;
            QVERIFY(Held::look(dir, "same", entry));
            there.push_back(trash->put(dir, "same", entry.ino, house.at("home/same")));
            QVERIFY(!there.back().empty());
        }
        QCOMPARE(std::set<std::string>(there.begin(), there.end()).size(), 4u);
        house.write("home/same", "new");
        QCOMPARE(trash->back(there[0], dir, "same"), EEXIST);
        QCOMPARE(trash->list().size(), 4u);
        // another file took the name of the one that was shown
        Held::Entry entry;
        QVERIFY(Held::look(dir, "same", entry));
        QVERIFY(trash->put(dir, "same", entry.ino + 1, house.at("home/same")).empty());
        QCOMPARE(errno, ESTALE);
        QVERIFY(house.has("home/same"));
        // and in the moment between the look and the move
        hook = [&](const std::string &) { hook = nullptr; house.write("home/other", "precious"); QCOMPARE(rename(house.at("home/other").c_str(), house.at("home/same").c_str()), 0); };
        QVERIFY(trash->put(dir, "same", entry.ino, house.at("home/same")).empty());
        QCOMPARE(errno, ESTALE);
        QVERIFY(house.has("home/same"));
        QCOMPARE(trash->list().size(), 4u);
        for (const char *bad : {"", ".", "..", "a/b", "../home/Documents"})
            QVERIFY(trash->put(dir, bad, entry.ino, "").empty());
    }

    // ---- For good
    void wipesAllOfIt()
    {
        House house;
        const All others = house.others();
        house.thing("old", 20, 20);
        house.write(house.files("old") + "/new\nline/\xff\xfe", "x");
        house.write(house.files("old") + "/shut/in/file", "x");
        house.folder(house.files("old") + "/void");
        QCOMPARE(symlink(house.at("outside").c_str(), house.at(house.files("old") + "/link").c_str()), 0);
        QCOMPARE(symlink("../../../../../Documents", house.at(house.files("old") + "/d1/link").c_str()), 0);
        QCOMPARE(symlink("nowhere", house.at(house.files("old") + "/broken").c_str()), 0);
        QCOMPARE(mkfifo(house.at(house.files("old") + "/pipe").c_str(), 0600), 0);
        QCOMPARE(link(house.at("outside/keep").c_str(), house.at(house.files("old") + "/other-name").c_str()), 0);
        QCOMPARE(link(house.at(house.files("old") + "/d1/e/f1").c_str(), house.at(house.files("old") + "/d2/e/twin").c_str()), 0); // both names in it
        QCOMPARE(chmod(house.at(house.files("old") + "/shut/in").c_str(), 0555), 0); // as Go leaves its modules
        QCOMPARE(chmod(house.at(house.files("old") + "/shut").c_str(), 0555), 0);
        house.thing("other");
        const All other = house.all(house.files("other"));
        bool all = false;
        const Outcome out = house.wipe("old", &all);
        QVERIFY2(all, out.failures.empty() ? "" : (out.failures[0].path + ": " + std::to_string(out.failures[0].error)).c_str());
        QVERIFY(!house.has(house.files("old")));
        QCOMPARE(out.files, 408u);
        QVERIFY(out.bytes >= 401 * 8192); // of the twins once, of the one with a name outside nothing
        QVERIFY(out.bytes < 410 * 8192);
        QCOMPARE(house.all(house.files("other")), other);
        QCOMPARE(house.others(), others);
        for (const char *bad : {"", ".", "..", "../files", "other/d1"}) {
            Outcome none;
            QVERIFY(!::wipe(house.fd(house.files()), bad, {}, none, false));
        }
        QCOMPARE(house.all(house.files("other")), other);
    }
    void aLinkIsOnlyALink()
    {
        House house;
        const All others = house.others();
        QCOMPARE(symlink(house.at("outside").c_str(), house.at(house.files("link")).c_str()), 0);
        bool all = false;
        QCOMPARE(house.wipe("link", &all).files, 1u);
        QVERIFY(all);
        QVERIFY(!house.has(house.files("link")));
        QCOMPARE(house.others(), others);
    }
    void whatIsNewerStays()
    {
        House house;
        house.thing("old");
        hook = [&](const std::string &when) {
            if (when != "shown")
                return;
            QTest::qWait(30);
            house.write(house.files("old") + "/d0/new", "precious");
            house.write(house.files("old") + "/d1/e/f1", "precious"); // written over
            QCOMPARE(rename(house.at("home/Documents/deep").c_str(), house.at(house.files("old") + "/d2/e/moved").c_str()), 0); // not new, but it wasn't in it
        };
        bool all = true;
        const Outcome out = house.wipe("old", &all);
        QVERIFY(!all);
        QVERIFY(out.failed >= 3);
        QVERIFY(house.has(house.files("old") + "/d0/new"));
        QVERIFY(house.has(house.files("old") + "/d1/e/f1"));
        QVERIFY(house.has(house.files("old") + "/d2/e/moved/er/photo"));
    }
    void aFolderThatBecomesALink()
    {
        for (const std::string where : {"old/d1", "old/d1/e", "old"}) {
            House house;
            const All others = house.others();
            // the same names outside, so that a wrong step would find something to delete
            for (int j = 0; j < 5; ++j)
                house.write("outside/e/f" + std::to_string(j), "precious");
            const All more = house.all("outside");
            house.thing("old");
            int swapped = 0;
            hook = [&](const std::string &path) {
                if (path == where && !swapped++) {
                    QCOMPARE(rename(house.at(house.files(where)).c_str(), house.at("home/taken").c_str()), 0);
                    QCOMPARE(symlink(house.at("outside").c_str(), house.at(house.files(where)).c_str()), 0);
                }
            };
            house.wipe("old");
            QCOMPARE(swapped, 1);
            QCOMPARE(house.all("outside"), more);
            QVERIFY(house.has("home/taken")); // what was taken out is no trash any more
            QVERIFY(!house.all("home/taken").empty());
            QVERIFY(house.has("home/Documents/letter"));
        }
    }
    void takenOutInTheMiddle()
    {
        House house;
        house.thing("old", 6, 6);
        int seen = 0;
        size_t left = 0;
        hook = [&](const std::string &path) {
            if (path.find("/e/") != std::string::npos && ++seen == 10) { // somebody restores it, while a folder deep in it is open
                QCOMPARE(rename(house.at(house.files("old")).c_str(), house.at("home/restored").c_str()), 0);
                left = house.all("home/restored").size();
            }
        };
        bool all = true;
        house.wipe("old", &all);
        QVERIFY(!all);
        QVERIFY(left > 30);
        QCOMPARE(house.all("home/restored").size(), left);
    }
    void aFileThatBecomesAnother()
    {
        House house;
        house.thing("old", 1, 3);
        hook = [&](const std::string &path) {
            if (path == "old/d0/e/f1")
                QCOMPARE(rename(house.at("home/Documents/letter").c_str(), house.at(house.files("old/d0/e/f1")).c_str()), 0);
        };
        bool all = true;
        house.wipe("old", &all);
        QVERIFY(!all);
        QCOMPARE(house.all(house.files("old/d0/e")).size(), 1u);
        QFile kept(QString::fromStdString(house.at(house.files("old/d0/e/f1"))));
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), "precious");
    }
    // Not even the permissions of a folder that was put in the place of one
    void aFolderThatBecomesAnother()
    {
        House house;
        house.thing("old", 2, 3);
        house.write("home/private/letter", "precious");
        hook = [&](const std::string &path) {
            if (path == "old/d0") {
                QCOMPARE(rename(house.at(house.files("old/d0")).c_str(), house.at("home/taken").c_str()), 0);
                QCOMPARE(rename(house.at("home/private").c_str(), house.at(house.files("old/d0")).c_str()), 0);
                QCOMPARE(chmod(house.at(house.files("old/d0")).c_str(), 0500), 0);
            }
        };
        bool all = true;
        house.wipe("old", &all);
        QVERIFY(!all);
        struct stat s;
        QCOMPARE(lstat(house.at(house.files("old/d0")).c_str(), &s), 0);
        QCOMPARE(s.st_mode & 07777, 0500u);
        QVERIFY(house.has(house.files("old/d0/letter")));
    }
    // Another thread that swaps folders for links and back as fast as it can, while they are deleted
    void theRace()
    {
        int outside = 0, rounds = 0;
        QElapsedTimer timer;
        for (timer.start(); timer.elapsed() < 6000; ++rounds) {
            House house;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 5; ++j)
                    house.write("outside/e/d" + std::to_string(i) + "/f" + std::to_string(j), "precious");
            for (int i = 0; i < 20; ++i)
                for (int j = 0; j < 5; ++j)
                    house.write(house.files("old") + "/s" + std::to_string(i) + "/e/d" + std::to_string(j % 4) + "/f" + std::to_string(j), "x");
            const All before = house.others();
            const std::string old = house.at(house.files("old")), away = house.at("home/away"), link = house.at("home/link"), out = house.at("outside");
            QCOMPARE(symlink(out.c_str(), link.c_str()), 0);
            std::atomic<bool> end = false;
            std::thread swapper([&] {
                for (int i = 0; !end; i = (i + 1) % 20)
                    if (const std::string one = old + "/s" + std::to_string(i); renameat2(AT_FDCWD, one.c_str(), AT_FDCWD, link.c_str(), RENAME_EXCHANGE) == 0) // one step: there is always something with that name
                        renameat2(AT_FDCWD, one.c_str(), AT_FDCWD, link.c_str(), RENAME_EXCHANGE);
            });
            house.wipe("old");
            end = true;
            swapper.join();
            outside += house.others() == before ? 0 : 1;
        }
        qInfo("%d rounds", rounds);
        QVERIFY(rounds > 5);
        QCOMPARE(outside, 0);
    }
    void stoppedHalfway()
    {
        House house;
        house.thing("old", 10, 10);
        std::atomic<bool> stop = false;
        const Held::Fd dir = house.fd(house.files());
        Item item;
        QVERIFY(survey(dir, "old", item, stop, true));
        int seen = 0;
        hook = [&](const std::string &) { if (++seen == 30) stop = true; };
        Outcome out;
        QVERIFY(!::wipe(dir, "old", item, out, stop));
        QVERIFY(out.stopped);
        QVERIFY(out.files > 10 && out.files < 31);
        QCOMPARE(out.failed, 0u);
        QVERIFY(house.has(house.files("old")));
    }
    void withoutPermission()
    {
        House house;
        house.thing("old", 2, 2);
        house.write(house.files("old") + "/shut/file", "x");
        QCOMPARE(chmod(house.at(house.files("old") + "/shut").c_str(), 0), 0);
        bool all = true;
        const Outcome out = house.wipe("old", &all);
        QVERIFY(!all);
        QCOMPARE(out.failures.size(), 1u);
        QCOMPARE(out.failures[0].path, "old/shut");
        QCOMPARE(out.failures[0].error, EACCES);
        QCOMPARE(out.files, 4u); // the rest is gone
        QVERIFY(house.has(house.files("old") + "/shut"));
    }
    void mountsStay()
    {
        House house;
        house.thing("old", 2, 2);
        house.folder(house.files("old") + "/bind");
        house.write(house.files("old") + "/file", "x");
        house.write("home/.cache/program/file", "x");
        house.folder("home/.cache/program/bind");
        const All others = house.others();
        QProcess process;
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(QStringLiteral("unshare"), {QStringLiteral("-rm"), QStringLiteral("sh"), QStringLiteral("-c"),
            QStringLiteral("t=\"$1/home/.local/share/Trash/files/old\"; mount --bind \"$1/outside\" \"$t/bind\" && mount --bind \"$1/outside/keep\" \"$t/file\" && mount --bind \"$1/home/Documents\" \"$1/home/.cache/program/bind\" && exec \"$0\" --wipe \"$1\""), QCoreApplication::applicationFilePath(), QString::fromStdString(house.path())});
        QVERIFY(process.waitForFinished(30000));
        const QByteArray said = process.readAll();
        if (process.exitCode() != 42)
            QSKIP(("nothing can be mounted here: " + said).constData());
        QCOMPARE(house.others(), others);
        QVERIFY(house.has(house.files("old") + "/bind"));
        QVERIFY(house.has(house.files("old") + "/file"));
        QVERIFY(!house.has(house.files("old") + "/d1"));
        QCOMPARE(said.trimmed(), "gone 4 failed 2 item 1 cache 1 usual 1");
    }

    // ---- Where
    void onlyTheUsualPlaces()
    {
        House house;
        Held::Fd fd;
        QCOMPARE(house.home.why, Places::Fine);
        QCOMPARE(Places::cache(house.home, fd), Places::Fine);
        QCOMPARE(Places::trash(house.home, fd), Places::Fine);
        const std::string home = house.at("home");
        for (const std::string &odd : {std::string(), std::string("/"), home, home + "/", home + "/Documents", std::string(".cache"), std::string("relative"), home + "/.cache/..", home + "/.cache/../Documents", home + "//.cache", std::string("/tmp")}) {
            setenv("XDG_CACHE_HOME", odd.c_str(), 1);
            setenv("XDG_DATA_HOME", odd.c_str(), 1);
            QCOMPARE(Places::cache(house.home, fd), Places::OddVariable);
            QCOMPARE(Places::trash(house.home, fd), Places::OddVariable);
            Desk_ desk(house);
            look(desk.cleanup);
            QVERIFY(names(desk.cleanup.caches()).isEmpty());
            QVERIFY(!desk.cleanup.caches().value(u"why"_s).toString().isEmpty());
        }
        setenv("XDG_CACHE_HOME", (home + "/.cache").c_str(), 1);
        setenv("XDG_DATA_HOME", (home + "/.local/share").c_str(), 1);
        QCOMPARE(Places::cache(house.home, fd), Places::Fine);
        QCOMPARE(Places::trash(house.home, fd), Places::Fine);
    }
    void oddHomes()
    {
        House house;
        QCOMPARE(symlink("home", house.at("linked").c_str()), 0);
        for (const std::string &odd : {std::string(), std::string("/"), std::string("home"), house.at("home/"), house.at("home/../home"), house.at("./home"), house.at("linked"), house.at("nothing"), std::string("/usr"), std::string("//")})
            QVERIFY2(Places::at(odd).why == Places::OddHome, odd.c_str());
        // the variable has to agree with the account
        const QByteArray real = qgetenv("HOME");
        for (const char *odd : {"", "/", "/tmp", "/nowhere"}) {
            qputenv("HOME", odd);
            QCOMPARE(Places::own().why, Places::OddHome);
        }
        qunsetenv("HOME");
        QCOMPARE(Places::own().why, Places::OddHome);
        qputenv("HOME", real);
    }
    void placesThatAreLinks()
    {
        House house;
        std::filesystem::remove_all(house.at("home/.cache"));
        std::filesystem::rename(house.at("home/.local/share/Trash"), house.at("outside/Trash"));
        Held::Fd fd;
        QCOMPARE(Places::cache(house.home, fd), Places::Missing);
        QCOMPARE(Places::trash(house.home, fd), Places::Missing);
        QCOMPARE(symlink("Documents", house.at("home/.cache").c_str()), 0);
        QCOMPARE(symlink(house.at("outside/Trash").c_str(), house.at("home/.local/share/Trash").c_str()), 0);
        QCOMPARE(Places::cache(house.home, fd), Places::Link);
        QCOMPARE(Places::trash(house.home, fd, true), Places::Link);
        QCOMPARE(unlink(house.at("home/.cache").c_str()), 0);
        house.folder("home/.cache");
        QCOMPARE(chmod(house.at("home/.cache").c_str(), 0777), 0);
        QCOMPARE(Places::cache(house.home, fd), Places::NotYours);
    }

    // ---- The four kinds, from the choice to the report
    void nothingWithoutBeingAsked()
    {
        House house;
        house.write("home/.cache/one/file", QByteArray(100000, 'x'));
        house.thing("old");
        const All before = house.all("home");
        Desk_ desk(house);
        look(desk.cleanup);
        QCOMPARE(names(desk.cleanup.caches()), QStringList{u"one"_s});
        QCOMPARE(names(desk.cleanup.trash()), QStringList{u"old"_s});
        QVERIFY(desk.cleanup.chosen().isEmpty());
        QCOMPARE(desk.cleanup.total().value(u"count"_s).toInt(), 0);
        desk.cleanup.clean(); // nothing is chosen
        QVERIFY(!desk.cleanup.cleaning());
        for (const char *made : {"cache/two", "cache/..", "cache/%2E%2E", "cache/../Documents", "trash/one", "", "packages/x", "cache/one/file"})
            desk.cleanup.choose(QString::fromLatin1(made), true);
        QVERIFY(desk.cleanup.chosen().isEmpty());
        QCOMPARE(house.all("home"), before);
    }
    void cachesGoToTheTrashAndBack()
    {
        House house;
        house.write("home/.cache/one/file", QByteArray(100000, 'x'));
        house.write("home/.cache/two/file", QByteArray(50000, 'x'));
        house.write("home/.cache/new\nline\xff", QByteArray(5000, 'x'));
        QCOMPARE(symlink("../Documents", house.at("home/.cache/link").c_str()), 0);
        const All others = house.others(), before = house.all("home/.cache");
        Desk_ desk(house);
        look(desk.cleanup);
        QCOMPARE(desk.cleanup.caches().value(u"items"_s).toList().size(), 3); // no links
        QCOMPARE(qint64(desk.cleanup.caches().value(u"items"_s).toList().at(0).toMap().value(u"bytes"_s).toDouble()), house.du("home/.cache/one"));
        const QString odd = desk.cleanup.caches().value(u"items"_s).toList().at(2).toMap().value(u"id"_s).toString();
        const QVariantMap result = clean(desk.cleanup, {u"cache/one"_s, odd});
        QCOMPARE(result.value(u"movedCount"_s).toInt(), 2);
        QVERIFY(result.value(u"stayed"_s).toList().isEmpty());
        QVERIFY(!house.has("home/.cache/one"));
        QVERIFY(house.has("home/.cache/two/file"));
        QVERIFY(house.has(house.files("one") + "/file"));
        QCOMPARE(desk.cleanup.trash().value(u"items"_s).toList().size(), 2);
        QVERIFY(desk.cleanup.chosen().isEmpty());
        desk.cleanup.putBack();
        wait(desk.cleanup);
        QCOMPARE(house.all("home/.cache"), before);
        QVERIFY(house.all("home/.local/share/Trash/info").empty());
        QCOMPARE(house.others(), others);
    }
    void whatChangedStays()
    {
        House house;
        for (const char *name : {"one", "two", "three", "four"})
            house.write(std::string("home/.cache/") + name + "/deep/file", QByteArray(9000, 'x'));
        house.thing("old");
        house.thing("other");
        Desk_ desk(house);
        const QVariantMap result = clean(desk.cleanup, {u"cache/one"_s, u"cache/two"_s, u"cache/three"_s, u"cache/four"_s, u"trash/old"_s, u"trash/other"_s}, [&] {
            QTest::qWait(20);
            house.write("home/.cache/one/deep/new", "precious");
            std::filesystem::rename(house.at("home/.cache/two"), house.at("home/two"));
            QCOMPARE(symlink("../Documents", house.at("home/.cache/two").c_str()), 0);
            std::filesystem::remove_all(house.at("home/.cache/three"));
            house.write(house.files("old") + "/d1/e/new", "precious");
        });
        QVERIFY(house.has("home/.cache/one/deep/new"));
        QVERIFY(house.has("home/.cache/two"));
        QVERIFY(house.has("home/two/deep/file"));
        QVERIFY(house.has("home/Documents/letter"));
        QVERIFY(!house.has("home/.cache/four"));
        QCOMPARE(house.all(house.files("old")).size(), 3 * 2 + 15 + 1u); // all of it, also what wasn't changed
        QVERIFY(!house.has(house.files("other")));
        QCOMPARE(result.value(u"stayed"_s).toList().size(), 4);
        QCOMPARE(result.value(u"movedCount"_s).toInt(), 1);
        QCOMPARE(result.value(u"trashCount"_s).toInt(), 1);
    }
    void whatRunsIsLeftOut()
    {
        House house;
        house.write("home/.cache/used/data", "x");
        house.write("home/.cache/sleep/data", "x"); // by its name
        house.write("home/.cache/late/data", "x");
        house.write("home/.cache/free/data", "x");
        QProcess holder, later;
        holder.setStandardInputFile(QString::fromStdString(house.at("home/.cache/used/data")));
        holder.start(u"sleep"_s, {u"60"_s});
        QVERIFY(holder.waitForStarted());
        Desk_ desk(house);
        const QVariantMap result = clean(desk.cleanup, {u"cache/used"_s, u"cache/sleep"_s, u"cache/late"_s, u"cache/free"_s}, [&] {
            QCOMPARE(desk.cleanup.total().value(u"cacheCount"_s).toInt(), 2); // the others can't even be chosen
            later.setWorkingDirectory(QString::fromStdString(house.at("home/.cache/late")));
            later.start(u"sleep"_s, {u"60"_s});
            QVERIFY(later.waitForStarted());
        });
        for (QProcess *process : {&holder, &later}) {
            process->kill();
            process->waitForFinished();
        }
        QVERIFY(house.has("home/.cache/used/data"));
        QVERIFY(house.has("home/.cache/sleep/data"));
        QVERIFY(house.has("home/.cache/late/data"));
        QVERIFY(!house.has("home/.cache/free"));
        QCOMPARE(result.value(u"stayed"_s).toList().size(), 1);
        QVERIFY(result.value(u"stayed"_s).toList().at(0).toMap().value(u"why"_s).toString().contains("sleep"_L1));
    }
    void theTrashIsEmptiedAndMeasured()
    {
        House house;
        for (int i = 0; i < 40; ++i)
            house.write(house.files("big") + "/" + std::to_string(i), QByteArray(1 << 20, 'x'));
        house.info("big");
        house.thing("small");
        house.write("home/.local/share/Trash/info/orphan.trashinfo", "[Trash Info]\n");
        const All others = house.others();
        Desk_ desk(house);
        const QVariantMap result = clean(desk.cleanup, {u"trash/big"_s});
        QCOMPARE(result.value(u"trashFiles"_s).toInt(), 40);
        QVERIFY(result.value(u"trashBytes"_s).toLongLong() >= 40 << 20);
        QVERIFY2(result.value(u"freed"_s).toLongLong() > 30 << 20, result.value(u"freed"_s).toByteArray().constData()); // others may write meanwhile
        QVERIFY(!house.has(house.files("big")));
        QVERIFY(!house.has("home/.local/share/Trash/info/big.trashinfo"));
        QVERIFY(house.has("home/.local/share/Trash/info/orphan.trashinfo"));
        QVERIFY(house.has(house.files("small")));
        QCOMPARE(house.others(), others);
    }
    void stoppingKeepsTheRest()
    {
        House house;
        for (int i = 0; i < 5; ++i)
            house.thing("t" + std::to_string(i), 5, 10);
        Desk_ desk(house);
        look(desk.cleanup);
        desk.cleanup.chooseTrash(true);
        QCOMPARE(desk.cleanup.total().value(u"trashCount"_s).toInt(), 5);
        std::atomic<int> seen = 0;
        hook = [&](const std::string &) { if (++seen == 60) desk.cleanup.stop(); };
        QSignalSpy done(&desk.cleanup, &Cleanup::done);
        desk.cleanup.clean();
        QVERIFY(done.wait(30000));
        QVERIFY(desk.cleanup.result().value(u"stopped"_s).toBool());
        QVERIFY(house.all(house.files()).size() > 150);
        wait(desk.cleanup);
    }

    // ---- The part with the password: here a script that writes down how it was asked
    void theEngineGetsOnlyNumbers()
    {
        House house;
        house.write("engine", "#!/bin/sh\necho \"$@\" > \"${0%/*}/asked\"\nwhile [ $# -gt 0 ]; do echo \"removed $1 3 4096\"; echo \"rest $1 0 1\"; echo \"freed $1 4096 0\"; shift 3; done\n");
        QCOMPARE(chmod(house.at("engine").c_str(), 0755), 0);
        Desk_ desk(house, {QString::fromStdString(house.at("engine"))});
        look(desk.cleanup);
        const bool packages = !desk.cleanup.packages().value(u"items"_s).toList().isEmpty(), logs = !desk.cleanup.logs().value(u"items"_s).toList().isEmpty();
        if (!packages && !logs)
            QSKIP("this computer has no old packages or logs to show");
        const QVariantMap result = clean(desk.cleanup, {u"packages"_s, u"logs"_s});
        QFile asked(QString::fromStdString(house.at("asked")));
        QVERIFY(asked.open(QIODevice::ReadOnly));
        QVERIFY(QRegularExpression(u"^(packages 3 [0-9]+)?( ?logs 90 [0-9]+)?\n$"_s).match(QString::fromUtf8(asked.readAll())).hasMatch());
        QCOMPARE(result.value(packages ? u"packagesBytes"_s : u"logsBytes"_s).toInt(), 4096);
        QCOMPARE(result.value(u"freed"_s).toInt(), 4096 * (packages + logs));
        QCOMPARE(result.value(u"stayed"_s).toList().size(), packages + logs);
    }

private:
    struct Desk_ { // never the real engine
        Cleanup cleanup;
        explicit Desk_(const House &house, const QStringList &engine = {u"/usr/bin/false"_s}) : cleanup(&house.home) { house.check(); cleanup.setEngine(engine); }
    };
};

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    if (argc == 3 && !strcmp(argv[1], "--wipe")) {
        const std::string at = argv[2];
        if (at.find("/vitro-cleaner-test-") == std::string::npos || access((at + "/made-by-this-test").c_str(), R_OK) != 0)
            return 1;
        const std::atomic<bool> stop = false;
        const Held::Fd dir(Held::absolute(at + "/home/.local/share/Trash/files"));
        Item item, cache;
        Outcome out;
        if (!survey(dir, "old", item, stop, true))
            return 1;
        wipe(dir, "old", item, out, stop);
        const Held::Fd caches(Held::absolute(at + "/home/.cache"));
        survey(caches, "program", cache, stop);
        const Places::Home home = Places::at(at + "/home");
        Held::Fd fd;
        const bool usual = Places::cache(home, fd) == Places::Fine; // and not when it is another folder of the same disk
        const bool other = mount((at + "/home/Documents").c_str(), (at + "/home/.cache").c_str(), nullptr, MS_BIND, nullptr) == 0 && Places::cache(home, fd) == Places::Link;
        printf("gone %llu failed %llu item %d cache %d usual %d\n", (unsigned long long)out.files, (unsigned long long)out.failed, item.elsewhere, cache.elsewhere, usual && other);
        return 42;
    }
    TestTrash test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_trash.moc"
