// SPDX-License-Identifier: GPL-3.0-or-later
// The sizes are those of du, whatever the names, links, holes and permissions.
#include "scan.h"
#include "tree.h"

#include <QRandomGenerator>

class TestDisk : public QObject
{
    Q_OBJECT
    static uint64_t sum(const Tree &tree, const std::string &name, Scan &scan, int threads = 8)
    {
        const std::atomic<bool> stop = false;
        const Held::Fd fd = tree.fd(name);
        return scan.run(fd, threads, stop) ? scan.node(0).bytes : 0;
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (geteuid() == 0)
            QSKIP("as root there is nothing that can't be read");
    }

    void aRandomTreeIsAsDuSays()
    {
        Tree tree;
        QRandomGenerator chance(7);
        std::vector<std::string> folders{"t"}, files;
        tree.folder("t");
        for (int i = 0; i < 400; ++i) {
            folders.push_back(folders[chance.bounded(int(folders.size()))] + "/d" + std::to_string(i));
            tree.folder(folders.back());
        }
        for (int i = 0; i < 6000; ++i) {
            files.push_back(folders[chance.bounded(int(folders.size()))] + "/f" + std::to_string(i));
            tree.write(files.back(), QByteArray(chance.bounded(20000), 'x'));
        }
        for (int i = 0; i < 500; ++i) // other names of the same file
            QCOMPARE(link(tree.at(files[chance.bounded(int(files.size()))]).c_str(), tree.at(folders[chance.bounded(int(folders.size()))] + "/l" + std::to_string(i)).c_str()), 0);
        for (int threads : {1, 8}) {
            Scan scan;
            QCOMPARE(qint64(sum(tree, "t", scan, threads)), tree.du("t"));
            QCOMPARE(scan.count(), 401u);
            QCOMPARE(scan.node(0).files, 6500u);
            QCOMPARE(scan.unreadable(), 0u);
            // each folder too
            const uint32_t some = scan.find(folders[17].substr(2));
            QVERIFY(some != Scan::None);
            QCOMPARE(scan.path(some), folders[17].substr(2));
        }
    }
    void hardLinksCountOnce()
    {
        Tree tree;
        tree.write("t/a/one", QByteArray(1 << 20, 'x'));
        tree.folder("t/b");
        QCOMPARE(link(tree.at("t/a/one").c_str(), tree.at("t/b/two").c_str()), 0);
        Scan scan;
        const auto bytes = sum(tree, "t", scan);
        QCOMPARE(qint64(bytes), tree.du("t"));
        QVERIFY(bytes >= 1 << 20 && bytes < 3 << 19);
        QCOMPARE(scan.node(0).files, 2u);
    }
    void holesTakeNothing()
    {
        Tree tree;
        tree.write("t/hole", "x");
        QCOMPARE(truncate(tree.at("t/hole").c_str(), 5'000'000'000), 0);
        Scan scan;
        QCOMPARE(qint64(sum(tree, "t", scan)), tree.du("t"));
        QVERIFY(scan.node(0).bytes < 100000);
    }
    void linksArentFollowed()
    {
        Tree tree;
        tree.write("big/file", QByteArray(1 << 20, 'x'));
        tree.folder("t/in");
        QCOMPARE(symlink("../big", tree.at("t/toFolder").c_str()), 0);
        QCOMPARE(symlink("../big/file", tree.at("t/toFile").c_str()), 0);
        QCOMPARE(symlink("..", tree.at("t/in/around").c_str()), 0);
        Scan scan;
        QCOMPARE(qint64(sum(tree, "t", scan)), tree.du("t"));
        QVERIFY(scan.node(0).bytes < 1 << 20);
        QCOMPARE(scan.count(), 2u);
        // nor is one opened by its path
        const Held::Fd fd = tree.fd("t");
        QVERIFY(Held::folder(fd, "toFolder") < 0);
        QVERIFY(Held::folder(fd, "..") < 0);
        QVERIFY(Held::folder(fd, "in/../..") < 0);
        QVERIFY(Held::absolute(tree.at("t/toFolder")) < 0);
    }
    void whatCantBeReadIsSaid()
    {
        Tree tree;
        tree.write("t/open/file", QByteArray(9000, 'x'));
        tree.write("t/a/shut/file", QByteArray(9000, 'x'));
        tree.write("t/names/file", QByteArray(9000, 'x'));
        QCOMPARE(chmod(tree.at("t/a/shut").c_str(), 0), 0);
        QCOMPARE(chmod(tree.at("t/names").c_str(), 0400), 0); // its names, but nothing about them
        Scan scan;
        const auto bytes = sum(tree, "t", scan);
        QCOMPARE(qint64(bytes), tree.du("t")); // which complains about the same
        QCOMPARE(scan.unreadable(), 2u);
        QVERIFY(scan.node(scan.find("a/shut")).flags & Scan::Unreadable);
        QVERIFY(scan.node(scan.find("a")).flags & Scan::Inside);
        QVERIFY(!(scan.node(scan.find("a")).flags & Scan::Unreadable));
        QVERIFY(scan.node(scan.find("names")).flags & Scan::Unreadable);
        QVERIFY(scan.node(0).flags & Scan::Inside);
        QVERIFY(!scan.node(scan.find("open")).flags);
    }
    void anyName()
    {
        Tree tree;
        const std::string line = "new\nline", bytes = "\xff\xfe\x80", quote = "a \"b\" 'c' \\", dash = "-rf", dots = "...", lang(255, 'n');
        for (const std::string &name : {line, bytes, quote, dash, dots, lang, std::string("\033[31mred"), std::string("%2e%2e")})
            tree.write("t/" + name + "/" + name, QByteArray(5000, 'x'));
        Scan scan;
        QCOMPARE(qint64(sum(tree, "t", scan)), tree.du("t"));
        QCOMPARE(scan.count(), 9u);
        for (const std::string &name : {line, bytes, quote, dash, dots, lang}) {
            const uint32_t node = scan.find(name);
            QVERIFY(node != Scan::None);
            QCOMPARE(scan.name(node), name);
            QCOMPARE(scan.node(node).files, 1u);
        }
    }
    void deeperThanAPathCanBe()
    {
        Tree tree;
        tree.folder("t");
        const std::string part(200, 'd');
        Held::Fd at = tree.fd("t");
        for (int i = 0; i < 60; ++i) { // 12,000 letters
            QCOMPARE(mkdirat(at, part.c_str(), 0755), 0);
            at = Held::Fd(openat(at, part.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        }
        const int file = openat(at, "end", O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
        QCOMPARE(write(file, "x", 1), 1);
        close(file);
        Scan scan;
        QCOMPARE(qint64(sum(tree, "t", scan)), tree.du("t"));
        QCOMPARE(scan.count(), 61u);
        QCOMPARE(scan.unreadable(), 0u);
        QCOMPARE(scan.node(0).files, 1u);
    }
    void cancelled()
    {
        Tree tree;
        for (int i = 0; i < 300; ++i)
            tree.write("t/" + std::to_string(i) + "/f");
        Scan scan;
        const std::atomic<bool> stop = true;
        QVERIFY(!scan.run(tree.fd("t"), 8, stop));
    }
    void theMarkIsAnotherAfterAnyChange()
    {
        Tree tree;
        for (int i = 0; i < 50; ++i)
            tree.write("t/" + std::to_string(i % 7) + "/" + std::to_string(i), "abc");
        const auto mark = [&](int threads) { Scan scan; sum(tree, "t", scan, threads); return scan.node(0).mark; };
        auto last = mark(1);
        QCOMPARE(mark(8), last);
        const auto another = [&] { const auto now = mark(8); return std::exchange(last, now) != now; };
        QVERIFY(!another());
        QTest::qWait(20);
        tree.write("t/3/3", "abd"); // the same length
        QVERIFY(another());
        tree.write("t/3/new");
        QVERIFY(another());
        QCOMPARE(rename(tree.at("t/3/new").c_str(), tree.at("t/3/newer").c_str()), 0);
        QVERIFY(another());
        QCOMPARE(unlink(tree.at("t/3/newer").c_str()), 0);
        QVERIFY(another());
        QCOMPARE(chmod(tree.at("t/4").c_str(), 0700), 0);
        QVERIFY(another());
    }
    void whatIsGoneIsTakenOff()
    {
        Tree tree;
        tree.write("t/a/b/file", QByteArray(50000, 'x'));
        tree.write("t/a/c/file", QByteArray(50000, 'x'));
        Scan scan;
        sum(tree, "t", scan);
        scan.drop(scan.find("a/b"));
        std::filesystem::remove_all(tree.at("t/a/b"));
        QCOMPARE(scan.find("a/b"), Scan::None);
        QCOMPARE(qint64(scan.node(0).bytes), tree.du("t"));
        QCOMPARE(scan.node(0).files, 1u);
    }
    // Another file system, and the same one in another place, mounted in the folder
    void mountsArentEntered()
    {
        Tree tree;
        tree.write("other/big", QByteArray(1 << 20, 'x'));
        tree.folder("t/bind");
        tree.folder("t/memory");
        tree.write("t/file", "x");
        QProcess process;
        process.setProcessChannelMode(QProcess::MergedChannels);
        const QString t = QString::fromStdString(tree.at("t"));
        process.start(QStringLiteral("unshare"), {QStringLiteral("-rm"), QStringLiteral("sh"), QStringLiteral("-c"),
            QStringLiteral("mount --bind \"$1/../other\" \"$1/bind\" && mount --bind \"$1/../other/big\" \"$1/file\" && mount -t tmpfs -o size=1m none \"$1/memory\" && head -c 500000 /dev/zero > \"$1/memory/in\" && exec \"$0\" --sum \"$1\""), QCoreApplication::applicationFilePath(), t});
        QVERIFY(process.waitForFinished(30000));
        const QByteArray said = process.readAll();
        if (process.exitCode() != 42)
            QSKIP(("nothing can be mounted here: " + said).constData());
        // the folder itself, and nothing of the three
        const QList<QByteArray> words = said.trimmed().split(' ');
        QVERIFY2(words.size() == 5, said.constData());
        QVERIFY2(words[0].toLongLong() < 100000, said.constData());
        QCOMPARE(words[1], "0"); // files
        QCOMPARE(words[2], "1"); // bind is elsewhere
        QCOMPARE(words[3], "1"); // memory too
        QCOMPARE(words[4], "0"); // unreadable
    }
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc == 3 && !strcmp(argv[1], "--sum")) {
        Scan scan;
        const std::atomic<bool> stop = false;
        const Held::Fd fd(Held::absolute(argv[2]));
        if (!scan.run(fd, 4, stop))
            return 1;
        const auto elsewhere = [&](const char *name) { return scan.node(scan.find(name)).flags & Scan::Elsewhere ? 1 : 0; };
        printf("%llu %llu %d %d %llu\n", (unsigned long long)scan.node(0).bytes, (unsigned long long)scan.node(0).files, elsewhere("bind"), elsewhere("memory"), (unsigned long long)scan.unreadable());
        return 42;
    }
    TestDisk test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_disk.moc"
