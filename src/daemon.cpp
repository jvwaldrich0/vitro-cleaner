// SPDX-License-Identifier: GPL-3.0-or-later
// The service that says when a disk is filling up. It deletes nothing.
#include "service.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(u"vitro-cleanerd"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-cleaner_en.qm"_s)) // "1 file", "2 files"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-cleaner"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);
    QCommandLineParser parser;
    parser.setApplicationDescription(u"Tells when a disk is filling up, for Vitro Cleaner"_s);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(app);

    Service service;
    if (!service.claim()) {
        qWarning("There is no session bus, or another program has the name " APP_ID);
        return 1;
    }
    service.start();
    return app.exec();
}
