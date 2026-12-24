// SPDX-License-Identifier: GPL-3.0-or-later
// The real window over an invented home: by the keyboard and the mouse, and nothing goes without a yes.
#include "desk.h"
#include "tree.h"

#include <QApplication>
#include <QClipboard>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>

using namespace Qt::StringLiterals;

static QStringList warnings;
static void hear(QtMsgType type, const QMessageLogContext &, const QString &text)
{
    if (type >= QtWarningMsg && !text.contains("portal"_L1) && !text.contains("propagateSizeHints"_L1) && !text.contains("locale"_L1) && !text.contains("platform plugin"_L1) && !text.contains("raise()"_L1))
        warnings << text;
}

struct Home : Tree {
    Home()
    {
        folder("home/.local/share/Trash/files");
        folder("home/.local/share/Trash/info");
        write("home/Films/big", QByteArray(900'000, 'f'));
        write("home/Films/deep/er/small", QByteArray(90'000, 'f'));
        write("home/Letters/one", QByteArray(200'000, 'l'));
        write("home/note\n<b>.txt", "x");
        write("home/.cache/one/data", QByteArray(300'000, '1'));
        write("home/.cache/two/data", QByteArray(100'000, '2'));
        for (const char *name : {"old", "older"}) {
            write(std::string("home/.local/share/Trash/files/") + name + "/data", QByteArray(50'000, 'o'));
            write(std::string("home/.local/share/Trash/info/") + name + ".trashinfo", "[Trash Info]\nPath=/somewhere\nDeletionDate=2026-12-01T10:00:00\n");
        }
    }
    QString home() const { return QString::fromStdString(at("home")); }
};

struct Open {
    const Home &house;
    Desk desk;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;

    explicit Open(const Home &of)
        : house(of)
        , desk(of.home(), [] {
            Disk disk{"/", "/dev/one", "ext4"};
            disk.size = 500'000'000'000;
            disk.used = 440'000'000'000;
            disk.free = 60'000'000'000;
            return QList<Disk>{disk};
        })
    {
        house.check();
        desk.cleanup()->setEngine({u"/usr/bin/false"_s}); // never the real one
        engine.setInitialProperties({{u"desk"_s, QVariant::fromValue(&desk)}});
        engine.loadFromModule("VitroCleaner", "Main");
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        if (!window || !QTest::qWaitForWindowExposed(window))
            qFatal("no window");
    }
    template<typename Match> static QQuickItem *find(QQuickItem *in, const Match &match)
    {
        if (!in->isVisible())
            return nullptr;
        if (match(in))
            return in;
        for (QQuickItem *child : in->childItems())
            if (QQuickItem *found = find(child, match))
                return found;
        return nullptr;
    }
    QQuickItem *button(const QString &text) const // PillButton, or an answer of a question
    {
        return find(window->contentItem(), [&](QQuickItem *item) {
            return item->isEnabled() && ((item->metaObject()->indexOfSignal("clicked()") >= 0 && item->property("text").toString() == text) || (item->metaObject()->indexOfMethod("choose()") >= 0 && item->property("modelData").toMap().value(u"name"_s) == text));
        });
    }
    bool click(const QString &text) const
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = button(text)); }, 5000))
            return false;
        QTest::qWait(300); // until it stands still
        QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        return true;
    }
    bool says(const QString &text) const
    {
        return QTest::qWaitFor([&] { return find(window->contentItem(), [&](QQuickItem *item) { return item->property("text").toString().contains(text); }) != nullptr; }, 5000);
    }
    bool read()
    {
        return QTest::qWaitFor([&] { return desk.usage()->ready() && !desk.usage()->busy() && !desk.usage()->rows().isEmpty(); }, 30000) && (QTest::qWait(50), true);
    }
    bool looked()
    {
        return QTest::qWaitFor([&] { return desk.cleanup()->looked() && !desk.cleanup()->busy(); }, 30000) && (QTest::qWait(50), true);
    }
    QString row(int i) { return desk.usage()->rows().value(i).toMap().value(u"name"_s).toString(); }
    void key(Qt::Key key, Qt::KeyboardModifiers with = {}) { QTest::keyClick(window, key, with); QTest::qWait(20); }
    bool sheet() const { return window->property("sheetOpen").toBool(); }
};

class TestWindow : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        if (geteuid() == 0)
            QSKIP("not as root");
        qunsetenv("XDG_CACHE_HOME");
        qunsetenv("XDG_DATA_HOME");
        qInstallMessageHandler(hear);
    }
    void init() { warnings.clear(); }
    void cleanup() { QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n'))); }

    void walksThroughFolders()
    {
        const Home house;
        Open o(house);
        o.key(Qt::Key_H, Qt::ControlModifier);
        QVERIFY(o.read());
        QCOMPARE(o.desk.usage()->folder().value(u"bytes"_s).toLongLong(), house.du("home"));
        QCOMPARE(o.row(0), u"Films"_s);
        o.key(Qt::Key_Down);
        o.key(Qt::Key_Return);
        QVERIFY(o.read());
        QCOMPARE(o.desk.usage()->folder().value(u"bytes"_s).toLongLong(), house.du("home/Films"));
        QCOMPARE(o.row(0), u"big"_s);
        o.key(Qt::Key_Down);
        o.key(Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QString::fromStdString(house.at("home/Films/big")));
        o.key(Qt::Key_Down);
        o.key(Qt::Key_Return);
        QVERIFY(o.read());
        QCOMPARE(o.row(0), u"er"_s);
        o.key(Qt::Key_Backspace);
        o.key(Qt::Key_Backspace);
        QTRY_COMPARE(o.row(0), u"Films"_s);
        o.key(Qt::Key_Backspace); // and no further than where it began
        QCOMPARE(o.desk.usage()->crumbs().size(), 1);
        // a name with a line break and marks of HTML is shown as it is
        QVERIFY(o.says(u"note\u240a<b>.txt"_s));
    }
    void trashAsksFirst()
    {
        const Home house;
        Open o(house);
        o.key(Qt::Key_H, Qt::ControlModifier);
        QVERIFY(o.read());
        const auto before = house.all("home/Films");
        o.key(Qt::Key_Down);
        o.key(Qt::Key_Delete);
        QVERIFY(o.sheet());
        QTest::qWait(300);
        QCOMPARE(house.all("home/Films"), before);
        o.key(Qt::Key_Escape);
        QVERIFY(!o.sheet());
        QCOMPARE(house.all("home/Films"), before);
        o.key(Qt::Key_Down);
        const int row = o.row(0) == "Films"_L1 ? 0 : 1;
        QMetaObject::invokeMethod(o.window, "trash", QVariant(row));
        QVERIFY(o.click(u"Move to the trash"_s));
        QTRY_VERIFY(!house.has("home/Films"));
        QCOMPARE(house.all("home/.local/share/Trash/files/Films"), before);
        QVERIFY(o.says(u"is in the trash"_s));
        QTRY_VERIFY(o.row(0) != "Films"_L1);
        o.key(Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(house.has("home/Films"));
        QCOMPARE(house.all("home/Films"), before);
        QTRY_VERIFY(!house.has("home/.local/share/Trash/files/Films"));
    }
    // Another program may ask for another folder while the question is open: then the yes is about something else
    void anotherFolderBehindTheQuestion()
    {
        const Home house;
        const auto before = house.all("home");
        Open o(house);
        o.key(Qt::Key_H, Qt::ControlModifier);
        QVERIFY(o.read());
        QMetaObject::invokeMethod(o.window, "trash", QVariant(0));
        QVERIFY(o.says(u"/home/Films"_s));
        QMetaObject::invokeMethod(o.window, "come", QVariant(o.desk.home() + u"/Letters"_s));
        QVERIFY(o.read());
        QTRY_COMPARE(o.row(0), u"one"_s);
        QVERIFY(o.click(u"Move to the trash"_s));
        QVERIFY(o.says(u"nothing was moved"_s));
        QCOMPARE(house.all("home"), before);
    }
    void nothingIsChosenAndNothingGoesByItself()
    {
        const Home house;
        const auto before = house.all("home");
        Open o(house);
        o.key(Qt::Key_2, Qt::ControlModifier);
        QVERIFY(o.looked());
        QVERIFY(o.desk.cleanup()->chosen().isEmpty());
        QVERIFY(o.says(u"Nothing is chosen"_s));
        o.key(Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(!o.sheet());
        QVERIFY(!o.button(u"Clean…"_s)); // it can't be pressed
        // Through all the list with Enter: things get chosen, but none of them goes
        for (int i = 0; i < 12; ++i) {
            o.key(Qt::Key_Down);
            o.key(Qt::Key_Space);
        }
        QVERIFY(!o.sheet());
        o.desk.cleanup()->choose(u"cache/one"_s, true);
        o.desk.cleanup()->choose(u"trash/old"_s, true);
        o.key(Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(o.sheet());
        o.key(Qt::Key_Return); // the keyboard is at Cancel
        QVERIFY(!o.sheet());
        o.key(Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(o.sheet());
        o.key(Qt::Key_Escape);
        QVERIFY(!o.sheet());
        QTest::qWait(200);
        QCOMPARE(house.all("home"), before);
        QVERIFY(o.desk.cleanup()->result().isEmpty());
    }
    void choosesByTheKeyboard()
    {
        const Home house;
        Open o(house);
        o.key(Qt::Key_2, Qt::ControlModifier);
        QVERIFY(o.looked());
        const auto chosen = [&] { return o.desk.cleanup()->chosen().keys(); };
        o.key(Qt::Key_Space); // Caches: has no "all": it only closes
        QVERIFY(chosen().isEmpty());
        o.key(Qt::Key_Down); // Trash
        o.key(Qt::Key_Space);
        QCOMPARE(chosen(), (QStringList{u"trash/old"_s, u"trash/older"_s}));
        o.key(Qt::Key_Return); // opens it
        o.key(Qt::Key_Down);
        o.key(Qt::Key_Space); // the first of them, out again
        QCOMPARE(chosen().size(), 1);
        o.key(Qt::Key_Up);
        o.key(Qt::Key_Space); // the rest too
        QCOMPARE(chosen().size(), 2);
        o.key(Qt::Key_Space);
        QVERIFY(chosen().isEmpty());
    }
    void cleansWhatWasChosen()
    {
        const Home house;
        const auto films = house.all("home/Films"), two = house.all("home/.cache/two"), older = house.all("home/.local/share/Trash/files/older"), one = house.all("home/.cache/one");
        Open o(house);
        QMetaObject::invokeMethod(o.window, "come", QVariant(u"cleanup"_s));
        QVERIFY(o.looked());
        o.desk.cleanup()->choose(u"cache/one"_s, true);
        o.desk.cleanup()->choose(u"trash/old"_s, true);
        QVERIFY(o.click(u"Clean…"_s));
        QVERIFY(o.says(u"This can't be undone."_s));
        QSignalSpy done(o.desk.cleanup(), &Cleanup::done);
        QVERIFY(o.click(u"Clean"_s));
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(!house.has("home/.local/share/Trash/files/old"));
        QVERIFY(!house.has("home/.local/share/Trash/info/old.trashinfo"));
        QVERIFY(!house.has("home/.cache/one"));
        QCOMPARE(house.all("home/.local/share/Trash/files/one"), one);
        QCOMPARE(house.all("home/.local/share/Trash/files/older"), older);
        QCOMPARE(house.all("home/.cache/two"), two);
        QCOMPARE(house.all("home/Films"), films);
        QVERIFY(o.click(u"Put the caches back"_s));
        QTRY_COMPARE(house.all("home/.cache/one"), one);
        QVERIFY(!house.has("home/.local/share/Trash/files/one"));
        QVERIFY(o.looked());
        QCOMPARE(o.desk.cleanup()->caches().value(u"items"_s).toList().size(), 2); // and is in the list again
        QVERIFY(Open::find(o.window->contentItem(), [](QQuickItem *item) { return item->property("text").toString() == "one"_L1; }));
        QVERIFY(o.desk.cleanup()->chosen().isEmpty());
    }
    void whatCantBeReadIsSaid()
    {
        const Home house;
        QCOMPARE(chmod(house.at("home/Letters").c_str(), 0), 0);
        Open o(house);
        QMetaObject::invokeMethod(o.window, "read", QVariant(o.desk.home()));
        QVERIFY(o.read());
        QCOMPARE(o.desk.usage()->unreadableCount(), 1.);
        QVERIFY(o.says(u"Can't be read, so its size isn't known"_s));
        QVERIFY(o.click(u"Which ones"_s));
        QVERIFY(o.says(QString::fromStdString(house.at("home/Letters"))));
        o.key(Qt::Key_Escape);
        QMetaObject::invokeMethod(o.window, "read", QVariant(o.desk.home() + u"/nothing"_s));
        QVERIFY(o.says(u"This folder can't be read"_s));
    }
    void everySheetAndSize()
    {
        const Home house;
        Open o(house);
        for (const QSize size : {QSize(340, 480), QSize(620, 500), QSize(1600, 1000)}) {
            o.window->resize(size);
            QMetaObject::invokeMethod(o.window, "home");
            QTest::qWait(50);
            QMetaObject::invokeMethod(o.window, "read", QVariant(o.desk.home()));
            QVERIFY(o.read());
            o.key(Qt::Key_Comma, Qt::ControlModifier);
            QVERIFY(o.sheet());
            o.key(Qt::Key_Escape);
            QMetaObject::invokeMethod(o.window, "clean");
            QVERIFY(o.looked());
            QMetaObject::invokeMethod(o.window, "allow");
            QVERIFY(o.sheet());
            o.key(Qt::Key_Escape);
            QVERIFY(!o.sheet());
        }
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    TestWindow test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_window.moc"
