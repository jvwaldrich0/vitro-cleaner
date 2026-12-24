// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTranslator>
#include <cstdio>
#include <sys/resource.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

// There is one window. The service and a second start ask it to show itself.
class Door : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroCleaner.Window")

public:
    using QObject::QObject;

public Q_SLOTS:
    Q_SCRIPTABLE void Show(const QString &path) { Q_EMIT asked(path); } // what takes the room there, "cleanup", or nothing

Q_SIGNALS:
    void asked(const QString &path);
};

int main(int argc, char *argv[])
{
    if (geteuid() == 0) {
        fputs("Vitro Cleaner doesn't run as root. What needs that is done by a small part of it, which asks for the password.\n", stderr);
        return 1;
    }
    rlimit files; // a folder is held open for each level of a tree that is deleted
    if (getrlimit(RLIMIT_NOFILE, &files) == 0) {
        files.rlim_cur = files.rlim_max;
        setrlimit(RLIMIT_NOFILE, &files);
    }
    QApplication app(argc, argv); // the file dialog of KDE is only for programs with widgets
    app.setOrganizationName(u"vitro-cleaner"_s);
    app.setApplicationName(u"vitro-cleaner"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setApplicationDisplayName(u"Vitro Cleaner"_s);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(u":/icon.svg"_s)));

    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-cleaner_en.qm"_s)) // "1 file", "2 files"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-cleaner"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption cleanup(u"cleanup"_s, u"Show what can be cleaned"_s);
    parser.addOption(cleanup);
    parser.addPositionalArgument(u"folder"_s, u"Show what takes the room in this folder"_s, u"[folder]"_s);
    parser.process(app);
    const QString path = parser.isSet(cleanup) ? u"cleanup"_s : parser.positionalArguments().isEmpty() ? QString() : QDir(parser.positionalArguments().constFirst()).absolutePath();

    Door door;
    const QString name = QStringLiteral(APP_ID) + u".Window"_s;
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(u"/Window"_s, &door, QDBusConnection::ExportScriptableContents);
    if (bus.isConnected() && !bus.registerService(name)) {
        bus.call(QDBusMessage::createMethodCall(name, u"/Window"_s, name, u"Show"_s) << path);
        return 0;
    }
    Desk desk;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{u"desk"_s, QVariant::fromValue(&desk)}});
    engine.loadFromModule("VitroCleaner", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    const auto come = [&](const QString &path) { QMetaObject::invokeMethod(engine.rootObjects().constFirst(), "come", QVariant(path)); };
    QObject::connect(&door, &Door::asked, &app, come);
    if (!path.isEmpty())
        come(path);
    return app.exec();
}

#include "main.moc"
