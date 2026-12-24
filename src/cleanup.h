// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "item.h"
#include "stale.h"
#include "trash.h"

#include <QFutureWatcher>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

// The four kinds of things that can be cleaned. Nothing is chosen until the person chooses it, and only clean() changes the disk.
class Cleanup : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged) // looking
    Q_PROPERTY(bool cleaning READ cleaning NOTIFY busyChanged)
    Q_PROPERTY(bool looked READ looked NOTIFY busyChanged)
    // {why, items: [{id, name, bytes, files, note, unknown, running, blocked, unreadable, from, when}], bytes}
    Q_PROPERTY(QVariantMap caches READ caches NOTIFY changed)
    Q_PROPERTY(QVariantMap trash READ trash NOTIFY changed)
    // {why, items: [{name, bytes, when}], bytes, kept, choice, choices, link}
    Q_PROPERTY(QVariantMap packages READ packages NOTIFY changed)
    Q_PROPERTY(QVariantMap logs READ logs NOTIFY changed)
    Q_PROPERTY(bool engine READ engine NOTIFY changed) // the part that runs as root is installed
    Q_PROPERTY(QVariantMap chosen READ chosen NOTIFY chosenChanged) // by id
    Q_PROPERTY(QVariantMap total READ total NOTIFY chosenChanged) // {count, caches, trash, packages, logs, moved, deleted}, bytes
    Q_PROPERTY(QString doing READ doing NOTIFY progressChanged)
    Q_PROPERTY(QVariantMap result READ result NOTIFY resultChanged)

public:
    explicit Cleanup(const Places::Home *home, QObject *parent = nullptr);
    ~Cleanup() override;
    void setEngine(const QStringList &command) { m_engine = command; } // the tests have an imitation

    bool busy() const { return m_look.isRunning(); }
    bool cleaning() const { return m_cleaning; }
    bool looked() const { return m_looked; }
    QVariantMap caches() const;
    QVariantMap trash() const;
    QVariantMap packages() const;
    QVariantMap logs() const;
    bool engine() const;
    QVariantMap chosen() const { return m_chosen; }
    QVariantMap total() const;
    QString doing() const { return m_doing; }
    QVariantMap result() const { return m_result; }

    Q_INVOKABLE void look(); // all of it again. What was chosen is not chosen any more
    Q_INVOKABLE void choose(const QString &id, bool on); // "cache/name", "trash/name", "packages", "logs"
    Q_INVOKABLE void chooseTrash(bool on); // all of it that can go
    Q_INVOKABLE void setVersions(int keep);
    Q_INVOKABLE void setDays(int days);
    Q_INVOKABLE void clean(); // what is chosen, after the person confirmed it
    Q_INVOKABLE void stop();
    Q_INVOKABLE void putBack(); // the caches of the last time
    Q_INVOKABLE void showCache(const QString &id);

    static QString note(const QString &name, bool &unknown); // what it means to lose a cache

Q_SIGNALS:
    void changed();
    void busyChanged();
    void chosenChanged();
    void progressChanged();
    void resultChanged();
    void done();
    void failed(const QString &text);
    void restored(int count);

public:
    struct Thing {
        std::string name;
        Item item;
        std::string running; // the program
        std::string from;
        int64_t when = 0;
    };
    struct Looked {
        Places::Why cachesWhy = Places::Fine, trashWhy = Places::Fine;
        std::vector<Thing> caches, trash;
        Plan packages, logs;
        bool packagesThere = false, logsThere = false, packagesLink = false;
    };
    struct Report {
        uint64_t moved = 0, movedCount = 0; // to the trash
        std::vector<std::pair<std::string, std::string>> back; // name in the trash, name of the cache
        Outcome trash; // for good
        uint64_t trashCount = 0;
        int64_t freed = 0;
        std::vector<std::pair<std::string, int>> stayed; // Failure::error
        std::vector<std::pair<std::string, std::string>> inUse;
        bool stopped = false;
    };

private:
    void looked_();
    void cleaned();
    void ask(); // the engine
    void answered(int code, bool started);
    void finish();
    void say(const QString &text);
    QVariantMap list(const std::vector<Thing> &things, Places::Why why, const QString &kind) const;
    static QString explain(Places::Why why, bool trash);

    const Places::Home *const m_home;
    QStringList m_engine;
    std::shared_ptr<std::atomic<bool>> m_stop = std::make_shared<std::atomic<bool>>(false);
    QFutureWatcher<Looked> m_look;
    QFutureWatcher<Report> m_work;
    Looked m_now;
    bool m_looked = false, m_cleaning = false;
    int m_keep = 3, m_days = 90;
    QVariantMap m_chosen, m_result;
    QString m_doing;
    Report m_report;
    bool m_wantPackages = false, m_wantLogs = false;
    QProcess *m_process = nullptr;
    QByteArray m_answer;
};
