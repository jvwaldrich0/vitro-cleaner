// SPDX-License-Identifier: GPL-3.0-or-later
// Which packages and logs would go, compared with what paccache and journalctl say about the same invented files.
#include "stale.h"
#include "tree.h"

#include <QRandomGenerator>
#include <QStandardPaths>
#include <set>
#include <sys/time.h>

using namespace Qt::StringLiterals;
using Names = std::set<std::string>;

static Names of(const Plan &plan)
{
    Names out;
    for (const Stale &one : plan.go)
        out.insert(one.name);
    return out;
}
static std::string text(const Names &names)
{
    std::string out;
    for (const std::string &name : names)
        out += name + '\n';
    return out;
}
static QByteArray run(const QString &program, const QStringList &arguments, int *code = nullptr)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program, arguments);
    process.waitForFinished(60000);
    if (code)
        *code = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    return process.readAll();
}
#define SAME(a, b) QCOMPARE(QByteArray::fromStdString(text(a)), QByteArray::fromStdString(text(b)))

class TestStale : public QObject
{
    Q_OBJECT

    static Plan packages(const Tree &tree, int keep)
    {
        Plan plan;
        if (!StalePackages::plan(tree.fd("pkg"), tree.fd("local"), keep, plan))
            qFatal("no plan");
        return plan;
    }
    static Plan logs(const Tree &tree, int days, int64_t now)
    {
        Plan plan;
        if (!StaleLogs::plan(tree.fd("logs"), days, now, plan))
            qFatal("no plan");
        return plan;
    }
    // A closed file with one line, as far as journalctl looks at it
    static std::string log(const Tree &tree, const char *who, int64_t seconds, bool cut = false, char lines = 1)
    {
        char name[160];
        static int count = 0;
        ++count;
        if (cut)
            snprintf(name, sizeof name, "%s@%016llx-%016x.journal~", who, (unsigned long long)seconds * 1000000, count);
        else
            snprintf(name, sizeof name, "%s@%032x-%016x-%016llx.journal", who, 7, count, (unsigned long long)seconds * 1000000);
        QByteArray bytes(4096, '\0');
        bytes.replace(0, 8, "LPKSHHRH");
        bytes[152] = lines;
        tree.write(std::string("logs/") + name, bytes);
        return name;
    }

private Q_SLOTS:
    void init()
    {
        if (QByteArray(QTest::currentTestFunction()).startsWith("packages") && !StalePackages::possible())
            QSKIP("built without libalpm");
    }
    void packagesAsPaccache()
    {
        if (QStandardPaths::findExecutable(u"paccache"_s).isEmpty())
            QSKIP("there is no paccache");
        QRandomGenerator chance(20);
        for (int round = 0; round < 5; ++round) {
            Tree tree;
            tree.folder("local");
            const char *const names[] = {"lib-one", "one", "one-more", "two+", "three.x", "r-4", "x", "lib32-one"};
            const char *const versions[] = {"1.0-1", "1.0-2", "1.0-10", "1.0.1-1", "1.0rc1-1", "1.0beta-1", "2:0.1-1", "1:9-1", "10-1", "9-1", "1.0a-1", "1.0.r12.gabc-1", "20240101-1", "1.0-1.1", "0-1"};
            const char *const ends[] = {".pkg.tar.zst", ".pkg.tar.xz", ".pkg.tar.gz"};
            for (const char *name : names)
                for (const char *version : versions)
                    for (const char *arch : {"x86_64", "any"})
                        if (chance.bounded(100) < 35) {
                            const std::string file = std::string("pkg/") + name + '-' + version + '-' + arch + ends[chance.bounded(3)];
                            tree.write(file);
                            if (chance.bounded(2))
                                tree.write(file + ".sig");
                        }
            for (const int keep : StalePackages::Choices) {
                const QByteArray said = run(u"paccache"_s, {u"-dvv"_s, u"-k%1"_s.arg(keep), u"--nocolor"_s, u"-c"_s, QString::fromStdString(tree.at("pkg"))});
                Names theirs;
                for (const QByteArray &line : said.split('\n'))
                    if (line.startsWith('/'))
                        theirs.insert(line.mid(line.lastIndexOf('/') + 1).trimmed().toStdString());
                QVERIFY2(!theirs.empty(), said.constData());
                const Names all = of(packages(tree, keep));
                Names ours; // paccache doesn't list the signatures, but deletes them
                for (const std::string &one : all)
                    if (one.ends_with(".sig"))
                        QVERIFY(all.contains(one.substr(0, one.size() - 4)));
                    else {
                        ours.insert(one);
                        QCOMPARE(all.contains(one + ".sig"), tree.has("pkg/" + one + ".sig"));
                    }
                for (Names &both : {std::ref(ours), std::ref(theirs)})
                    std::erase_if(both, [](const std::string &one) { return one.ends_with(".sig"); });
                SAME(ours, theirs);
            }
        }
    }
    void packagesOfTheInstalledVersionStay()
    {
        Tree tree;
        for (const char *one : {"tool-1-1", "tool-2-1", "tool-3-1", "tool-4-1", "tool-5-1"})
            tree.write(std::string("pkg/") + one + "-any.pkg.tar.zst");
        tree.folder("local/tool-2-1");
        SAME(of(packages(tree, 1)), (Names{"tool-1-1-any.pkg.tar.zst", "tool-3-1-any.pkg.tar.zst", "tool-4-1-any.pkg.tar.zst"}));
        // Without the list of what is installed, nobody knows
        Plan plan;
        QVERIFY(StalePackages::plan(tree.fd("pkg"), -1, 1, plan));
        QVERIFY(plan.go.empty());
    }
    void packagesThatAreSomethingElse()
    {
        Tree tree;
        tree.folder("local");
        for (const char *one : {"a-1-1-any.pkg.tar.zst", "a-2-1-any.pkg.tar.zst", "a-3-1-any.pkg.tar.zst.part", "notes.txt", "a-0-1-any.pkg.tar.zst.bak.old", "b.pkg.tar.zst", "-1-1-any.pkg.tar.zst", ".pkg.tar.zst", "c-1.pkg.tar"})
            tree.write(std::string("pkg/") + one);
        tree.write("precious");
        QCOMPARE(symlink(tree.at("precious").c_str(), tree.at("pkg/a-0-1-any.pkg.tar.zst").c_str()), 0);
        tree.folder("pkg/a-0.5-1-any.pkg.tar.zst");
        const Plan plan = packages(tree, 1);
        SAME(of(plan), (Names{"a-1-1-any.pkg.tar.zst"}));
        QVERIFY(plan.link); // and it is said
    }
    void packagesChanged()
    {
        Tree tree;
        tree.folder("local");
        for (const char *one : {"a-1-1", "a-2-1", "a-3-1", "a-4-1"})
            tree.write(std::string("pkg/") + one + "-any.pkg.tar.zst");
        const uint64_t digest = packages(tree, 1).digest;
        QCOMPARE(packages(tree, 1).digest, digest);
        QVERIFY(packages(tree, 2).digest != digest);
        tree.write("pkg/a-1-1-any.pkg.tar.zst", "longer");
        const uint64_t longer = packages(tree, 1).digest;
        QVERIFY(longer != digest);
        tree.write("pkg/a-5-1-any.pkg.tar.zst"); // a new one makes another one old
        QVERIFY(packages(tree, 1).digest != longer);
    }
    void onlyTheseChoices()
    {
        Tree tree;
        tree.folder("pkg");
        tree.folder("local");
        tree.folder("logs");
        Plan plan;
        for (const int keep : {-1, 0, 4, 100})
            QVERIFY(!StalePackages::plan(tree.fd("pkg"), tree.fd("local"), keep, plan));
        for (const int days : {-1, 0, 1, 6, 8, 365})
            QVERIFY(!StaleLogs::plan(tree.fd("logs"), days, time(nullptr), plan));
    }
    // The real journalctl deletes in our folder, and it has to be what was shown
    void logsAsJournalctl()
    {
        if (QStandardPaths::findExecutable(u"journalctl"_s).isEmpty())
            QSKIP("there is no journalctl");
        for (const int days : StaleLogs::Choices) {
            Tree tree;
            const int64_t now = time(nullptr), day = 86400;
            const std::string touched = log(tree, "system", now - 60); // its times say that it is older than its name
            const timespec old[2] = {{now - 200 * day, 0}, {now - 200 * day, 0}};
            QCOMPARE(utimensat(AT_FDCWD, tree.at("logs/" + touched).c_str(), old, 0), 0);
            // The oldest first, as systemd numbers them: it stops at the first one that stays
            for (const int64_t age : {400 * day, 91 * day, 89 * day, 31 * day, 20 * day, 13 * day, 7 * day + 60, 6 * day, int64_t(1)})
                for (const char *who : {"system", "user-1000", "system@odd"})
                    for (const bool cut : {false, true})
                        log(tree, who, now - age, cut);
            for (const char *other : {"system.journal", "user-1000.journal", "notes.txt", "system@short.journal", "system@0005f0000000000-0000000000000001.journal~"})
                tree.write(std::string("logs/") + other, QByteArray(4096, '\1'));
            const Names before = [&] { Names out; for (const auto &[name, what] : tree.all("logs")) out.insert(name.substr(1)); return out; }();
            const Plan plan = logs(tree, days, now);
            QVERIFY(plan.go.size() > 5);
            int code = 0;
            const QByteArray said = run(u"journalctl"_s, {u"--quiet"_s, u"--directory="_s + QString::fromStdString(tree.at("logs")), u"--vacuum-time=%1days"_s.arg(days)}, &code);
            QVERIFY2(code == 0, said.constData());
            Names gone = before;
            for (const auto &[name, what] : tree.all("logs"))
                gone.erase(name.substr(1));
            SAME(of(plan), gone);
        }
    }
    void logsThatAreLinks()
    {
        Tree tree;
        const int64_t now = time(nullptr);
        const std::string name = log(tree, "system", now - 400 * 86400);
        QCOMPARE(rename(tree.at("logs/" + name).c_str(), tree.at("elsewhere").c_str()), 0);
        QCOMPARE(symlink(tree.at("elsewhere").c_str(), tree.at("logs/" + name).c_str()), 0);
        const Plan plan = logs(tree, 7, now);
        QVERIFY(plan.go.empty());
        QVERIFY(plan.link);
    }
};

QTEST_GUILESS_MAIN(TestStale)
#include "tst_stale.moc"
