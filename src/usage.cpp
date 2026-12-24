// SPDX-License-Identifier: GPL-3.0-or-later
#include "usage.h"
#include "text.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QUrl>
#include <QtConcurrentRun>
#include <algorithm>
#include <cstring>
#include <thread>

using namespace Qt::StringLiterals;

QUrl fileUrl(const QByteArray &path)
{
    return QUrl::fromEncoded("file://" + QByteArray::fromStdString(Trash::encode(path.toStdString())), QUrl::StrictMode);
}

Usage::Usage(const Places::Home *home, QObject *parent)
    : QObject(parent)
    , m_home(home)
{
    m_tick.setInterval(120);
    connect(&m_tick, &QTimer::timeout, this, &Usage::progressChanged);
    connect(&m_run, &QFutureWatcher<Done>::finished, this, &Usage::finished);
    connect(&m_list, &QFutureWatcher<Listing>::finished, this, [this] { took(m_list.result()); });
}

Usage::~Usage()
{
    if (m_stop)
        *m_stop = true;
    m_run.disconnect(this);
    m_list.disconnect(this);
    m_run.waitForFinished();
    m_list.waitForFinished();
}

QVariantMap Usage::progress() const
{
    if (!m_running)
        return {{u"files"_s, 0}, {u"bytes"_s, 0}, {u"where"_s, QString()}};
    return {{u"files"_s, double(m_running->files)}, {u"bytes"_s, double(m_running->bytes)}, {u"where"_s, Text::name(QByteArray::fromStdString(m_running->where()))}};
}

QString Usage::root() const { return Text::name(m_root); }

void Usage::read(const QString &path)
{
    readBytes(QUrl(path).isLocalFile() ? QUrl(path).toLocalFile().toUtf8() : path.toUtf8());
}

void Usage::readBytes(const QByteArray &path)
{
    // What was asked for may be a link: from there on none is followed
    char *whole = realpath(path.constData(), nullptr);
    const int error = errno;
    if (busy()) { // its end is of no interest any more
        *m_stop = true;
        m_run.waitForFinished();
    }
    m_root = whole ? QByteArray(whole) : path;
    free(whole);
    m_scan.reset();
    m_running.reset();
    m_gone.reset();
    m_stopped = false;
    m_problem.clear();
    m_shown.clear();
    m_listed = 0;
    m_rows.clear();
    m_rest.clear();
    m_colors.clear();
    m_unreadable.clear();
    m_node = 0;
    m_fd = std::make_shared<Held::Fd>(whole ? Held::absolute(m_root.toStdString()) : -1);
    if (*m_fd < 0) {
        m_problem = QString::fromLocal8Bit(strerror(whole ? errno : error));
        Q_EMIT busyChanged();
        Q_EMIT folderChanged();
        Q_EMIT rowsChanged();
        return;
    }
    m_stop = std::make_shared<std::atomic<bool>>(false);
    m_running = std::make_shared<Scan>();
    m_run.setFuture(QtConcurrent::run([scan = m_running, fd = m_fd, stop = m_stop] {
        const bool good = scan->run(*fd, int(std::clamp(std::thread::hardware_concurrency(), 1u, 8u)), *stop);
        return Done{scan, good, errno};
    }));
    m_tick.start();
    Q_EMIT progressChanged();
    Q_EMIT busyChanged();
    Q_EMIT folderChanged();
    Q_EMIT rowsChanged();
}

void Usage::finished()
{
    const Done done = m_run.result();
    if (done.scan != m_running)
        return;
    m_tick.stop();
    m_running.reset();
    if (!done.good) {
        m_stopped = *m_stop;
        if (!m_stopped)
            m_problem = QString::fromLocal8Bit(strerror(done.error));
    } else {
        m_scan = done.scan;
        for (uint32_t i = 0; m_scan->unreadable() && i < m_scan->count() && m_unreadable.size() < 200; ++i)
            if (m_scan->node(i).flags & Scan::Unreadable)
                m_unreadable << Text::name(path(int(i)));
    }
    Q_EMIT busyChanged();
    if (m_scan)
        enter(0);
    else
        Q_EMIT folderChanged();
}

void Usage::again()
{
    if (!m_root.isEmpty())
        readBytes(QByteArray(m_root));
}

void Usage::stop()
{
    if (busy())
        *m_stop = true;
}

QByteArray Usage::path(int node) const
{
    if (!m_scan || node < 0 || uint32_t(node) >= m_scan->count())
        return m_root;
    const std::string below = m_scan->path(uint32_t(node));
    return below.empty() ? m_root : (m_root == "/" ? QByteArray() : m_root) + '/' + QByteArray::fromStdString(below);
}

QVariantMap Usage::folder() const
{
    if (!m_scan)
        return {};
    const Scan::Node &n = m_scan->node(m_node);
    return {{u"name"_s, Text::disk(path(int(m_node)))}, {u"bytes"_s, double(n.bytes)}, {u"files"_s, double(n.files)}, {u"path"_s, Text::name(path(int(m_node)))}};
}

QVariantList Usage::crumbs() const
{
    QVariantList out;
    for (uint32_t i = m_scan ? m_node : Scan::None; i != Scan::None; i = m_scan->node(i).parent)
        out.prepend(QVariantMap{{u"name"_s, i ? Text::name(QByteArray::fromStdString(m_scan->name(i))) : Text::disk(m_root)}, {u"node"_s, i}});
    return out;
}

QList<uint32_t> Usage::ranked(uint32_t node) const
{
    QList<uint32_t> out;
    for (uint32_t i = m_scan->node(node).first; i != Scan::None; i = m_scan->node(i).next)
        out << i;
    std::sort(out.begin(), out.end(), [&](uint32_t a, uint32_t b) { return m_scan->node(a).bytes != m_scan->node(b).bytes ? m_scan->node(a).bytes > m_scan->node(b).bytes : a < b; });
    return out;
}

int Usage::color(uint32_t child) const { return m_colors.value(child, -1); }

void Usage::enter(int node)
{
    if (!m_scan || node < 0 || uint32_t(node) >= m_scan->count())
        return;
    m_node = uint32_t(node);
    m_colors.clear();
    const QList<uint32_t> inside = ranked(m_node);
    for (int i = 0; i < qMin<int>(Colors, int(inside.size())); ++i)
        m_colors.insert(inside[i], i);
    Q_EMIT folderChanged();
    list();
}

void Usage::up()
{
    if (m_scan && m_scan->node(m_node).parent != Scan::None)
        enter(int(m_scan->node(m_node).parent));
}

void Usage::list()
{
    // The files of one folder are read when it is shown: so millions of them take no memory
    m_list.setFuture(QtConcurrent::run([scan = m_scan, fd = m_fd, node = m_node, where = m_scan->path(m_node), folders = [&] {
        QHash<QByteArray, Row> all;
        for (uint32_t i = m_scan->node(m_node).first; i != Scan::None; i = m_scan->node(i).next)
            all.insert(QByteArray::fromStdString(m_scan->name(i)), Row{m_scan->name(i), 0, m_scan->node(i).bytes, m_scan->node(i).files, int64_t(i), true, false, false, m_scan->node(i).flags});
        return all;
    }()]() mutable {
        Listing out{node, {}};
        std::vector<std::string> names;
        const Held::Fd dir(Held::folder(*fd, where));
        if (dir >= 0)
            Held::names(dir, names);
        for (const std::string &name : names) {
            Held::Entry entry;
            if (!Held::look(dir, name, entry))
                continue;
            if (const auto known = folders.find(QByteArray::fromStdString(name)); known != folders.end()) {
                known->ino = entry.folder() ? entry.ino : 0;
                continue;
            }
            if (!entry.folder())
                out.rows.push_back({name, entry.ino, uint64_t(entry.bytes), 1, -1, false, entry.link(), entry.links > 1, 0});
        }
        for (const Row &row : std::as_const(folders))
            out.rows.push_back(row);
        const auto bigger = [](const Row &a, const Row &b) { return a.bytes != b.bytes ? a.bytes > b.bytes : a.name < b.name; };
        if (out.rows.size() > size_t(Most)) {
            std::nth_element(out.rows.begin(), out.rows.begin() + Most, out.rows.end(), bigger);
            for (size_t i = Most; i < out.rows.size(); ++i)
                out.restBytes += out.rows[i].bytes;
            out.restCount = out.rows.size() - Most;
            out.rows.resize(Most);
            out.rows.shrink_to_fit();
        }
        std::sort(out.rows.begin(), out.rows.end(), bigger);
        return out;
    }));
}

void Usage::took(const Listing &listing)
{
    if (!m_scan || listing.node != m_node)
        return;
    m_listed = listing.node;
    m_shown = listing.rows;
    m_rows.clear();
    const double all = qMax(1., double(m_scan->node(m_node).bytes));
    for (const Row &row : m_shown)
        m_rows << QVariantMap{{u"name"_s, Text::name(QByteArray::fromStdString(row.name))}, {u"bytes"_s, double(row.bytes)}, {u"files"_s, double(row.files)}, {u"folder"_s, row.folder}, {u"node"_s, int(row.node)}, {u"share"_s, qMin(1., double(row.bytes) / all)}, {u"shared"_s, row.shared},
            {u"link"_s, row.link}, {u"unreadable"_s, bool(row.flags & Scan::Unreadable)}, {u"inside"_s, bool(row.flags & Scan::Inside)}, {u"elsewhere"_s, bool(row.flags & Scan::Elsewhere)}, {u"color"_s, row.folder ? color(uint32_t(row.node)) : -1}};
    m_rest = {{u"count"_s, double(listing.restCount)}, {u"bytes"_s, double(listing.restBytes)}};
    Q_EMIT rowsChanged();
}

QString Usage::describe(int node) const
{
    return !m_scan || node < 0 || uint32_t(node) >= m_scan->count() ? QString() : node ? Text::name(QByteArray::fromStdString(m_scan->name(uint32_t(node)))) : Text::disk(m_root);
}

double Usage::sizeOf(int node) const
{
    return !m_scan || node < 0 || uint32_t(node) >= m_scan->count() ? 0 : double(m_scan->node(uint32_t(node)).bytes);
}

QString Usage::pathOf(int row) const
{
    const QByteArray here = path(int(row < 0 ? m_node : m_listed));
    return Text::name(row < 0 || size_t(row) >= m_shown.size() ? here : (here == "/" ? QByteArray() : here) + '/' + QByteArray::fromStdString(m_shown[size_t(row)].name));
}

void Usage::copyPath(int row)
{
    const QByteArray here = path(int(row < 0 ? m_node : m_listed));
    QGuiApplication::clipboard()->setText(QString::fromUtf8(row < 0 || size_t(row) >= m_shown.size() ? here : (here == "/" ? QByteArray() : here) + '/' + QByteArray::fromStdString(m_shown[size_t(row)].name)));
}

void Usage::show(int row)
{
    const QByteArray here = path(int(row < 0 ? m_node : m_listed));
    if (row < 0 || size_t(row) >= m_shown.size()) {
        QDesktopServices::openUrl(fileUrl(here));
        return;
    }
    const Row &one = m_shown[size_t(row)];
    const QUrl url = fileUrl((here == "/" ? QByteArray() : here) + '/' + QByteArray::fromStdString(one.name));
    if (one.folder) {
        QDesktopServices::openUrl(url);
        return;
    }
    // a file is pointed at in its folder
    const QString manager = u"org.freedesktop.FileManager1"_s;
    auto call = QDBusMessage::createMethodCall(manager, u"/org/freedesktop/FileManager1"_s, manager, u"ShowItems"_s);
    call << QStringList{QString::fromLatin1(url.toEncoded())} << QString();
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [watch, here] {
        if (watch->isError())
            QDesktopServices::openUrl(fileUrl(here));
        watch->deleteLater();
    });
}

QString Usage::refuses(int row) const
{
    if (!m_scan || row < 0 || size_t(row) >= m_shown.size())
        return tr("There is nothing chosen.");
    const Row &one = m_shown[size_t(row)];
    if (!one.ino)
        return tr("It isn't there any more, or it is another one now. Read the folder again.");
    if (one.flags & (Scan::Elsewhere | Scan::InsideElsewhere))
        return tr("Another disk is mounted in it.");
    const QByteArray here = path(int(m_listed)), all = (here == "/" ? QByteArray() : here) + '/' + QByteArray::fromStdString(one.name), home = QByteArray::fromStdString(m_home->path);
    if (home == all || home.startsWith(all + '/'))
        return tr("Your home folder is in it.");
    const QByteArray trash = home + "/.local/share/Trash";
    if (all == home + "/.cache" || all == home + "/.config" || all == home + "/.local")
        return tr("Programs that are running have their files in it. Go into it, and choose there.");
    if (all == trash || trash.startsWith(all + '/'))
        return tr("The trash is in it.");
    if (all.startsWith(trash + '/'))
        return tr("It is in the trash already. Clean up empties that.");
    return {};
}

void Usage::trash(int row, const QString &path_)
{
    if (const QString why = refuses(row); !why.isEmpty()) {
        Q_EMIT failed(why);
        return;
    }
    if (pathOf(row) != path_) {
        Q_EMIT failed(tr("The list changed meanwhile, so nothing was moved."));
        return;
    }
    const Row one = m_shown[size_t(row)];
    const QByteArray here = path(int(m_listed));
    const std::string all = (here == "/" ? std::string() : here.toStdString()) + '/' + one.name;
    const Held::Fd dir(Held::folder(*m_fd, m_scan->path(m_listed)));
    std::string there;
    if (dir >= 0)
        if (auto trash = Trash::beside(*m_home, dir, here.toStdString()))
            there = trash->put(dir, one.name, one.ino, all);
    const QString name = Text::name(QByteArray::fromStdString(one.name));
    if (there.empty()) {
        Q_EMIT failed(errno == ESTALE ? tr("%1 is another one now, so it stays. Read the folder again.").arg(name) : tr("%1 couldn't be moved to the trash: %2").arg(name, QString::fromLocal8Bit(strerror(errno))));
        return;
    }
    m_gone = Gone{there, one.name, here.toStdString(), m_listed};
    if (one.node >= 0)
        m_scan->drop(uint32_t(one.node));
    else if (!one.shared)
        m_scan->take(m_listed, one.bytes, 1);
    trashChanged(true);
    Q_EMIT trashed(name, double(one.bytes));
    enter(int(m_node));
}

void Usage::undo()
{
    if (!m_gone)
        return;
    const Gone gone = *std::exchange(m_gone, {});
    const Held::Fd dir(Held::absolute(gone.to));
    int error = dir < 0 ? errno : 0;
    if (!error) {
        auto trash = Trash::beside(*m_home, dir, gone.to);
        error = trash ? trash->back(gone.name, dir, gone.from) : errno;
    }
    const QString name = Text::name(QByteArray::fromStdString(gone.from));
    if (error) {
        Q_EMIT failed(tr("%1 couldn't be put back, and is still in the trash: %2").arg(name, QString::fromLocal8Bit(strerror(error))));
        return;
    }
    trashChanged(false);
    Q_EMIT restored(name);
    again();
}

void trashChanged(bool added)
{
    auto signal = QDBusMessage::createSignal(u"/"_s, u"org.kde.KDirNotify"_s, added ? u"FilesAdded"_s : u"FilesRemoved"_s);
    added ? signal << u"trash:/"_s : signal << QStringList{u"trash:/"_s};
    QDBusConnection::sessionBus().send(signal);
}
