// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "scan.h"
#include "trash.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

// What takes the room in a folder: read in threads of its own, then walked through.
class Usage : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY folderChanged)
    Q_PROPERTY(bool stopped READ stopped NOTIFY busyChanged)
    Q_PROPERTY(QVariantMap progress READ progress NOTIFY progressChanged) // {files, bytes, where}
    Q_PROPERTY(QString root READ root NOTIFY busyChanged) // what was asked for
    Q_PROPERTY(QString problem READ problem NOTIFY busyChanged)
    Q_PROPERTY(int node READ node NOTIFY folderChanged)
    Q_PROPERTY(QVariantMap folder READ folder NOTIFY folderChanged) // {name, bytes, files, path}
    Q_PROPERTY(QVariantList crumbs READ crumbs NOTIFY folderChanged) // [{name, node}], from the root
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged) // [{name, bytes, files, folder, node, share, shared, unreadable, elsewhere, link, color}], the biggest first
    Q_PROPERTY(QVariantMap rest READ rest NOTIFY rowsChanged) // {count, bytes} of the small ones that aren't in the rows
    Q_PROPERTY(QStringList unreadable READ unreadable NOTIFY folderChanged) // paths, the first ones
    Q_PROPERTY(double unreadableCount READ unreadableCount NOTIFY folderChanged)

public:
    static constexpr int Most = 1000, Colors = 8;
    explicit Usage(const Places::Home *home, QObject *parent = nullptr);
    ~Usage() override;

    bool busy() const { return m_run.isRunning(); }
    bool ready() const { return bool(m_scan); }
    bool stopped() const { return m_stopped; }
    QVariantMap progress() const;
    QString root() const;
    QString problem() const { return m_problem; }
    int node() const { return int(m_node); }
    QVariantMap folder() const;
    QVariantList crumbs() const;
    QVariantList rows() const { return m_rows; }
    QVariantMap rest() const { return m_rest; }
    QStringList unreadable() const { return m_unreadable; }
    double unreadableCount() const { return m_scan ? double(m_scan->unreadable()) : 0; }
    const Scan *scan() const { return m_scan.get(); }
    QList<uint32_t> ranked(uint32_t node) const; // the folders in it, the biggest first
    int color(uint32_t child) const; // of a folder in the one that is shown, -1 for those after the eighth
    QByteArray path(int node) const; // on the disk

    Q_INVOKABLE void read(const QString &path);
    void readBytes(const QByteArray &path);
    Q_INVOKABLE void again();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void enter(int node);
    Q_INVOKABLE void up();
    Q_INVOKABLE QString describe(int node) const; // its name
    Q_INVOKABLE double sizeOf(int node) const;
    Q_INVOKABLE void show(int row); // in the file manager, -1 for this folder. Files are never opened
    Q_INVOKABLE QString pathOf(int row) const; // to be read
    Q_INVOKABLE void copyPath(int row);
    Q_INVOKABLE QString refuses(int row) const; // why it can't go to the trash, or nothing
    Q_INVOKABLE void trash(int row, const QString &path); // the path that the person said yes to: when the rows are others by now, nothing happens
    Q_INVOKABLE void undo();

Q_SIGNALS:
    void busyChanged();
    void progressChanged();
    void folderChanged();
    void rowsChanged();
    void trashed(const QString &name, double bytes);
    void restored(const QString &name);
    void failed(const QString &text);

private:
    struct Row { std::string name; uint64_t ino, bytes, files; int64_t node; bool folder, link, shared; uint8_t flags; };
    struct Listing { uint32_t node; std::vector<Row> rows; uint64_t restCount = 0, restBytes = 0; };
    struct Done { std::shared_ptr<Scan> scan; bool good; int error; };
    void list();
    void took(const Listing &listing);
    void finished();

    const Places::Home *const m_home;
    QByteArray m_root;
    std::shared_ptr<Held::Fd> m_fd;
    std::shared_ptr<Scan> m_scan, m_running;
    std::shared_ptr<std::atomic<bool>> m_stop;
    QFutureWatcher<Done> m_run;
    QFutureWatcher<Listing> m_list;
    bool m_stopped = false;
    QString m_problem;
    uint32_t m_node = 0, m_listed = 0; // what is shown, and the folder of the rows: they come a moment later
    std::vector<Row> m_shown;
    QVariantList m_rows;
    QVariantMap m_rest;
    QStringList m_unreadable;
    QHash<uint32_t, int> m_colors;
    QTimer m_tick;
    struct Gone { std::string name; std::string from; std::string to; uint32_t node = 0; };
    std::optional<Gone> m_gone;
};

QUrl fileUrl(const QByteArray &path); // with any name that a disk can have
void trashChanged(bool added); // so that Plasma and Dolphin look at it again
