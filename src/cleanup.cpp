// SPDX-License-Identifier: GPL-3.0-or-later
#include "cleanup.h"
#include "running.h"
#include "text.h"
#include "usage.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QDesktopServices>
#include <QHash>
#include <QUrl>
#include <QtConcurrentRun>
#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <sys/statvfs.h>
#include <thread>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
int threads() { return int(std::clamp(std::thread::hardware_concurrency(), 1u, 8u)); }
QString shown(const std::string &name) { return Text::name(QByteArray::fromStdString(name)); }
QString id(const QString &kind, const std::string &name) { return kind + u'/' + QString::fromLatin1(QByteArray::fromStdString(name).toPercentEncoding()); }

int64_t space(int folder)
{
    struct statvfs s;
    syncfs(folder); // some file systems give the room back only when they write
    return fstatvfs(folder, &s) == 0 ? int64_t(s.f_bfree) * int64_t(s.f_frsize) : 0;
}

QString reason(int error)
{
    if (error == Failure::Changed)
        return Cleanup::tr("it changed after it was shown");
    if (error == Failure::Mounted || error == EXDEV)
        return Cleanup::tr("another disk is mounted in it");
    if (error == EACCES || error == EPERM)
        return Cleanup::tr("you have no permission");
    if (error == ESTALE)
        return Cleanup::tr("it changed after it was shown");
    return QString::fromLocal8Bit(strerror(error));
}

void surveyAll(int folder, std::vector<Cleanup::Thing> &out, const std::atomic<bool> &stop)
{
    std::vector<Cleanup::Thing> things;
    for (Cleanup::Thing &thing : out) {
        Held::Entry entry;
        if (stop || !Held::look(folder, thing.name, entry))
            continue;
        if (!survey(folder, thing.name, thing.item, stop, false, threads()) && !thing.item.elsewhere)
            continue;
        things.push_back(std::move(thing));
    }
    std::sort(things.begin(), things.end(), [](const auto &a, const auto &b) { return a.item.bytes != b.item.bytes ? a.item.bytes > b.item.bytes : a.name < b.name; });
    out = std::move(things);
}

bool plans(Cleanup::Looked &out, int keep, int days)
{
    const Held::Fd pkg(Held::absolute(StalePackages::Folder));
    out.packagesLink = pkg < 0 && (errno == ELOOP || errno == ENOTDIR);
    const Held::Fd installed(Held::absolute(StalePackages::Installed));
    out.packagesThere = pkg >= 0 && installed >= 0 && StalePackages::plan(pkg, installed, keep, out.packages);
    const std::string machine = StaleLogs::machine();
    const Held::Fd logs(machine.empty() ? -1 : Held::absolute(StaleLogs::Folder + machine));
    out.logsThere = logs >= 0 && StaleLogs::plan(logs, days, time(nullptr), out.logs);
    return true;
}
}

Cleanup::Cleanup(const Places::Home *home, QObject *parent)
    : QObject(parent)
    , m_home(home)
{
    connect(&m_look, &QFutureWatcher<Looked>::finished, this, &Cleanup::looked_);
    connect(&m_work, &QFutureWatcher<Report>::finished, this, &Cleanup::cleaned);
}

Cleanup::~Cleanup()
{
    *m_stop = true;
    m_look.disconnect(this);
    m_work.disconnect(this);
    m_look.waitForFinished();
    m_work.waitForFinished();
    if (m_process) { // it is root's: it stops by itself when nobody is there any more
        m_process->disconnect(this);
        m_process->closeWriteChannel();
        if (!m_process->waitForFinished(3000))
            m_process->setParent(nullptr);
    }
}

QString Cleanup::note(const QString &name, bool &unknown)
{
    enum Kind { Web = 1, Thumbs, Built, Tools, Models, Graphics, Desktop, Media, Sources };
    static const QHash<QString, Kind> known{{u"mozilla"_s, Web}, {u"google-chrome"_s, Web}, {u"google-chrome-beta"_s, Web}, {u"chromium"_s, Web}, {u"bravesoftware"_s, Web}, {u"microsoft-edge"_s, Web}, {u"vivaldi"_s, Web}, {u"opera"_s, Web}, {u"librewolf"_s, Web}, {u"zen"_s, Web}, {u"qutebrowser"_s, Web}, {u"epiphany"_s, Web}, {u"falkon"_s, Web}, {u"thunderbird"_s, Web},
        {u"thumbnails"_s, Thumbs}, {u"pip"_s, Built}, {u"uv"_s, Built}, {u"yarn"_s, Built}, {u"pnpm"_s, Built}, {u"go-build"_s, Built}, {u"ccache"_s, Built}, {u"sccache"_s, Built}, {u"composer"_s, Built}, {u"bazel"_s, Built}, {u"node-gyp"_s, Built}, {u"deno"_s, Built}, {u"typescript"_s, Built}, {u"pypoetry"_s, Built}, {u"golangci-lint"_s, Built}, {u"gopls"_s, Built}, {u"clangd"_s, Built}, {u"vcpkg"_s, Built}, {u"jetbrains"_s, Built}, {u"vscode-cpptools"_s, Built},
        {u"ms-playwright"_s, Tools}, {u"puppeteer"_s, Tools}, {u"cypress"_s, Tools}, {u"electron"_s, Tools}, {u"electron-builder"_s, Tools}, {u"pre-commit"_s, Tools}, {u"selenium"_s, Tools}, {u"huggingface"_s, Models}, {u"torch"_s, Models}, {u"whisper"_s, Models}, {u"modelscope"_s, Models}, {u"gpt4all"_s, Models},
        {u"mesa_shader_cache"_s, Graphics}, {u"mesa_shader_cache_db"_s, Graphics}, {u"radv_builtin_shaders64"_s, Graphics}, {u"nvidia"_s, Graphics}, {u"gstreamer-1.0"_s, Graphics}, {u"fontconfig"_s, Graphics}, {u"qtshadercache"_s, Graphics}, {u"kwin"_s, Desktop}, {u"plasmashell"_s, Desktop}, {u"plasma"_s, Desktop}, {u"krunner"_s, Desktop}, {u"discover"_s, Desktop}, {u"systemsettings"_s, Desktop}, {u"dolphin"_s, Desktop}, {u"icon-cache.kcache"_s, Desktop}, {u"kioexec"_s, Desktop},
        {u"spotify"_s, Media}, {u"yay"_s, Sources}, {u"paru"_s, Sources}, {u"pikaur"_s, Sources}, {u"trizen"_s, Sources}};
    const QString small = name.toLower();
    int kind = known.value(small, Kind(0));
    if (!kind && (small.startsWith("ksycoca"_L1) || small.startsWith("plasma"_L1)))
        kind = Desktop;
    if (!kind && small.startsWith("qtshadercache"_L1))
        kind = Graphics;
    unknown = !kind;
    switch (kind) {
    case Web: return tr("Pages load slower the first time. Passwords, bookmarks and history aren't here.");
    case Thumbs: return tr("The previews of your files are made again when you open their folders.");
    case Built: return tr("Downloaded or built again when it's needed: slower once, and it needs the internet.");
    case Tools: return tr("Programs that a tool downloaded. You may have to install them again with it.");
    case Models: return tr("Models that were downloaded. They are big, and take long to download again.");
    case Graphics: return tr("Made again: some programs and games start slower once.");
    case Desktop: return tr("Made again by Plasma.");
    case Media: return tr("What you listened to is downloaded again. What you saved to listen offline too.");
    case Sources: return tr("Packages that were built here and their sources. Changes that you made to them are lost.");
    }
    return tr("Vitro Cleaner doesn't know it. Look inside first: some programs keep things here that they don't make again.");
}

QString Cleanup::explain(Places::Why why, bool trash)
{
    switch (why) {
    case Places::Fine: return {};
    case Places::Missing: return trash ? tr("There is no trash yet.") : tr("There is no cache folder.");
    case Places::OddHome: return tr("HOME isn't the home folder of your account, so nothing is cleaned here.");
    case Places::OddVariable: return trash ? tr("XDG_DATA_HOME is set to something else than ~/.local/share. Only the usual place is cleaned.") : tr("XDG_CACHE_HOME is set to something else than ~/.cache. Only the usual place is cleaned.");
    case Places::Link: return tr("This folder is a link, or on another disk. Only a real one is cleaned.");
    case Places::NotYours: return tr("This folder belongs to somebody else, or anybody may write in it.");
    case Places::Failed: return tr("This folder can't be read.");
    }
    return {};
}

QVariantMap Cleanup::list(const std::vector<Thing> &things, Places::Why why, const QString &kind) const
{
    QVariantList items;
    double bytes = 0;
    for (const Thing &thing : things) {
        bool unknown = false;
        const QString name = shown(thing.name), running = shown(thing.running);
        bytes += double(thing.item.bytes);
        QString text = kind == "cache"_L1 ? note(name, unknown) : thing.from.empty() ? tr("Nobody wrote down where it was.") : shown(thing.from);
        items << QVariantMap{{u"id"_s, id(kind, thing.name)}, {u"name"_s, name}, {u"bytes"_s, double(thing.item.bytes)}, {u"files"_s, double(thing.item.files)}, {u"folder"_s, thing.item.folder}, {u"note"_s, text}, {u"unknown"_s, unknown}, {u"running"_s, running}, {u"unreadable"_s, thing.item.unreadable},
            {u"blocked"_s, !running.isEmpty() ? tr("%1 is running and uses it. Close it first.").arg(running) : thing.item.elsewhere ? tr("Another disk is mounted in it, so it stays.") : QString()}, {u"when"_s, double(thing.when) * 1000}};
    }
    return {{u"why"_s, explain(why, kind == "trash"_L1)}, {u"missing"_s, why == Places::Missing}, {u"items"_s, items}, {u"bytes"_s, bytes}};
}

QVariantMap Cleanup::caches() const { return list(m_now.caches, m_now.cachesWhy, u"cache"_s); }
QVariantMap Cleanup::trash() const { return list(m_now.trash, m_now.trashWhy, u"trash"_s); }

static QVariantMap plan(const Plan &plan, int choice, const QVariantList &choices, const QString &why)
{
    QVariantList items;
    for (const Stale &one : plan.go)
        items << QVariantMap{{u"name"_s, Text::name(QByteArray::fromStdString(one.name))}, {u"bytes"_s, double(one.bytes)}, {u"when"_s, double(one.when) * 1000}};
    return {{u"why"_s, why}, {u"items"_s, items}, {u"bytes"_s, double(plan.bytes)}, {u"kept"_s, double(plan.kept)}, {u"choice"_s, choice}, {u"choices"_s, choices}};
}

QVariantMap Cleanup::packages() const
{
    const QString why = m_now.packagesLink ? tr("The folder of the packages is a link. Only a real one is cleaned.") : !m_now.packagesThere ? tr("This computer has no packages kept by pacman.") : QString();
    return plan(m_now.packages, m_keep, QVariantList(std::begin(StalePackages::Choices), std::end(StalePackages::Choices)), why);
}

QVariantMap Cleanup::logs() const
{
    return plan(m_now.logs, m_days, QVariantList(std::begin(StaleLogs::Choices), std::end(StaleLogs::Choices)), m_now.logsThere ? QString() : tr("There is no log kept on the disk, or you may not see it."));
}

bool Cleanup::engine() const
{
    if (!m_engine.isEmpty())
        return true;
    Held::Entry entry;
    const Held::Fd folder(Held::absolute(ENGINE_DIR));
    return folder >= 0 && Held::look(folder, "vitro-cleaner-engine", entry) && entry.regular() && entry.owner == 0 && !(entry.mode & 022) && (entry.mode & 0111);
}

void Cleanup::look()
{
    if (busy() || m_cleaning)
        return;
    *m_stop = false;
    m_chosen.clear();
    Q_EMIT chosenChanged();
    m_look.setFuture(QtConcurrent::run([home = m_home, stop = m_stop, keep = m_keep, days = m_days] {
        Looked out;
        Held::Fd caches;
        out.cachesWhy = Places::cache(*home, caches);
        if (out.cachesWhy == Places::Fine) {
            std::vector<std::string> names;
            Held::names(caches, names);
            const Running now = running(home->path + "/.cache");
            for (const std::string &name : names) {
                Held::Entry entry;
                if (Held::look(caches, name, entry) && (entry.folder() || entry.regular())) // a link isn't followed, and takes no room
                    out.caches.push_back({name, {}, now.of(name), {}, 0});
            }
            surveyAll(caches, out.caches, *stop);
        }
        if (const auto trash = Trash::home(*home, out.trashWhy, false)) {
            for (Trash::Thing &thing : trash->list())
                out.trash.push_back({thing.name, {}, {}, thing.from, thing.when});
            surveyAll(trash->files(), out.trash, *stop);
        }
        plans(out, keep, days);
        return out;
    }));
    Q_EMIT busyChanged();
}

void Cleanup::looked_()
{
    m_now = m_look.result();
    m_looked = true;
    Q_EMIT changed();
    Q_EMIT busyChanged();
    Q_EMIT chosenChanged();
}

void Cleanup::choose(const QString &id, bool on)
{
    if (m_cleaning || busy())
        return;
    const auto find = [&](const std::vector<Thing> &things, const QString &kind) {
        return std::any_of(things.begin(), things.end(), [&](const Thing &thing) { return ::id(kind, thing.name) == id && thing.running.empty() && !thing.item.elsewhere; });
    };
    const bool can = id == "packages"_L1 ? engine() && !m_now.packages.go.empty() : id == "logs"_L1 ? engine() && !m_now.logs.go.empty() : find(m_now.caches, u"cache"_s) || find(m_now.trash, u"trash"_s);
    if (on && !can)
        return;
    on ? void(m_chosen.insert(id, true)) : void(m_chosen.remove(id));
    Q_EMIT chosenChanged();
}

void Cleanup::chooseTrash(bool on)
{
    if (m_cleaning || busy())
        return;
    for (const Thing &thing : m_now.trash)
        if (on && !thing.item.elsewhere)
            m_chosen.insert(id(u"trash"_s, thing.name), true);
        else
            m_chosen.remove(id(u"trash"_s, thing.name));
    Q_EMIT chosenChanged();
}

QVariantMap Cleanup::total() const
{
    double caches = 0, trash = 0;
    int cacheCount = 0, trashCount = 0;
    for (const Thing &thing : m_now.caches)
        if (m_chosen.contains(id(u"cache"_s, thing.name)))
            caches += double(thing.item.bytes), ++cacheCount;
    for (const Thing &thing : m_now.trash)
        if (m_chosen.contains(id(u"trash"_s, thing.name)))
            trash += double(thing.item.bytes), ++trashCount;
    const double packages = m_chosen.contains(u"packages"_s) ? double(m_now.packages.bytes) : 0, logs = m_chosen.contains(u"logs"_s) ? double(m_now.logs.bytes) : 0;
    return {{u"count"_s, m_chosen.size()}, {u"caches"_s, caches}, {u"cacheCount"_s, cacheCount}, {u"trash"_s, trash}, {u"trashCount"_s, trashCount}, {u"packages"_s, packages}, {u"logs"_s, logs}, {u"deleted"_s, trash + packages + logs}, {u"all"_s, caches + trash + packages + logs}};
}

void Cleanup::setVersions(int keep)
{
    if (m_cleaning || busy() || keep == m_keep)
        return;
    m_keep = keep;
    m_chosen.remove(u"packages"_s);
    m_chosen.remove(u"logs"_s); // both lists are made again
    plans(m_now, m_keep, m_days);
    Q_EMIT changed();
    Q_EMIT chosenChanged();
}

void Cleanup::setDays(int days)
{
    if (m_cleaning || busy() || days == m_days)
        return;
    m_days = days;
    m_chosen.remove(u"packages"_s);
    m_chosen.remove(u"logs"_s);
    plans(m_now, m_keep, m_days);
    Q_EMIT changed();
    Q_EMIT chosenChanged();
}

void Cleanup::say(const QString &text)
{
    m_doing = text;
    Q_EMIT progressChanged();
}

void Cleanup::clean()
{
    if (m_cleaning || busy() || m_chosen.isEmpty())
        return;
    std::vector<Thing> caches, trash;
    for (const Thing &thing : m_now.caches)
        if (m_chosen.contains(id(u"cache"_s, thing.name)))
            caches.push_back(thing);
    for (const Thing &thing : m_now.trash)
        if (m_chosen.contains(id(u"trash"_s, thing.name)))
            trash.push_back(thing);
    m_wantPackages = m_chosen.contains(u"packages"_s);
    m_wantLogs = m_chosen.contains(u"logs"_s);
    m_cleaning = true;
    m_result.clear();
    *m_stop = false;
    m_answer.clear();
    Q_EMIT busyChanged();
    say({});
    m_work.setFuture(QtConcurrent::run([this, home = m_home, stop = m_stop, caches, trash] {
        Report out;
        const auto tell = [this](const std::string &name) { QMetaObject::invokeMethod(this, [this, text = shown(name)] { say(text); }, Qt::QueuedConnection); };
        Places::Why why = Places::Fine;
        Held::Fd folder;
        if (!caches.empty()) {
            auto bin = Trash::home(*home, why, true);
            const bool there = Places::cache(*home, folder) == Places::Fine && bin;
            const Running now = running(home->path + "/.cache");
            for (const Thing &thing : caches) {
                if (*stop) {
                    out.stopped = true;
                    break;
                }
                tell(thing.name);
                Held::Entry entry;
                Item item;
                if (!there)
                    out.stayed.emplace_back(thing.name, ENOTDIR);
                else if (const std::string program = now.of(thing.name); !program.empty())
                    out.inUse.emplace_back(thing.name, program);
                else if (!Held::look(folder, thing.name, entry))
                    out.stayed.emplace_back(thing.name, errno == ENOENT ? int(Failure::Changed) : errno);
                else if (!survey(folder, thing.name, item, *stop, false, threads()) || item.elsewhere)
                    *stop ? void(out.stopped = true) : void(out.stayed.emplace_back(thing.name, item.elsewhere ? int(Failure::Mounted) : errno));
                else if (item.mark != thing.item.mark)
                    out.stayed.emplace_back(thing.name, Failure::Changed);
                else if (const std::string name = bin->put(folder, thing.name, entry.ino, home->path + "/.cache/" + thing.name); name.empty())
                    out.stayed.emplace_back(thing.name, errno);
                else {
                    out.back.emplace_back(name, thing.name);
                    out.moved += item.bytes;
                    ++out.movedCount;
                }
            }
        }
        if (!trash.empty() && !*stop) {
            if (auto bin = Trash::home(*home, why, false)) {
                const int64_t before = space(bin->files());
                for (const Thing &thing : trash) {
                    if (*stop) {
                        out.stopped = true;
                        break;
                    }
                    tell(thing.name);
                    Item item;
                    if (!survey(bin->files(), thing.name, item, *stop, true, threads())) {
                        *stop ? void(out.stopped = true) : void(out.stayed.emplace_back(thing.name, item.elsewhere ? int(Failure::Mounted) : errno == ENOENT ? int(Failure::Changed) : errno));
                        continue;
                    }
                    if (item.mark != thing.item.mark) {
                        out.stayed.emplace_back(thing.name, Failure::Changed);
                        continue;
                    }
                    const uint64_t failed = out.trash.failed;
                    if (wipe(bin->files(), thing.name, item, out.trash, *stop)) {
                        bin->forget(thing.name);
                        ++out.trashCount;
                    } else if (out.trash.failed > failed) {
                        const size_t first = std::min<size_t>(failed, out.trash.failures.size());
                        out.stayed.emplace_back(first < out.trash.failures.size() ? out.trash.failures[first].path : thing.name, first < out.trash.failures.size() ? out.trash.failures[first].error : int(Failure::Changed));
                    }
                }
                out.stopped = out.stopped || out.trash.stopped;
                out.freed = space(bin->files()) - before;
            } else {
                for (const Thing &thing : trash)
                    out.stayed.emplace_back(thing.name, ENOTDIR);
            }
        }
        return out;
    }));
}

void Cleanup::cleaned()
{
    m_report = m_work.result();
    if (m_report.movedCount || m_report.trash.files)
        trashChanged(m_report.movedCount);
    if ((m_wantPackages || m_wantLogs) && !*m_stop)
        ask();
    else
        finish();
}

void Cleanup::ask()
{
    QStringList command = m_engine.isEmpty() ? QStringList{u"/usr/bin/pkexec"_s, QStringLiteral(ENGINE_DIR "/vitro-cleaner-engine")} : m_engine;
    if (m_wantPackages)
        command << u"packages"_s << QString::number(m_keep) << QString::number(quint64(m_now.packages.digest));
    if (m_wantLogs)
        command << u"logs"_s << QString::number(m_days) << QString::number(quint64(m_now.logs.digest));
    say(tr("Waiting for the password"));
    m_process = new QProcess(this);
    QProcess::UnixProcessParameters parameters;
    parameters.flags = QProcess::UnixProcessFlag::CreateNewSession;
    m_process->setUnixProcessParameters(parameters);
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this] {
        m_answer += m_process->readAllStandardOutput();
        say(m_answer.contains(" logs ") ? tr("Old logs") : tr("Old packages"));
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            answered(127, false);
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) { answered(status == QProcess::NormalExit ? code : 1, true); });
    m_process->start(command.takeFirst(), command);
}

void Cleanup::answered(int code, bool started)
{
    m_answer += m_process->readAllStandardOutput();
    m_process->disconnect(this);
    m_process->deleteLater();
    m_process = nullptr;
    const auto stay = [&](const QString &why) {
        QVariantList stayed = m_result.value(u"stayed"_s).toList();
        for (const auto &[want, name] : {std::pair(m_wantPackages, tr("Old packages")), std::pair(m_wantLogs, tr("Old logs"))})
            if (want)
                stayed << QVariantMap{{u"name"_s, name}, {u"why"_s, why}};
        m_result[u"stayed"_s] = stayed;
    };
    if (m_answer.isEmpty() && (code == 126 || code == 127)) // of pkexec
        stay(started ? tr("no password was given, so nothing of it was deleted") : tr("polkit isn't installed"));
    else if (m_answer.isEmpty() && code)
        stay(tr("the part that runs as root failed"));
    for (const QByteArray &line : m_answer.split('\n')) {
        const QList<QByteArray> words = line.split(' ');
        if (words.size() < 3)
            continue;
        const bool logs = words[1] == "logs";
        const QString kind = logs ? u"logs"_s : u"packages"_s;
        if (words[0] == "removed") {
            m_result[kind + u"Count"_s] = words[2].toDouble();
            m_result[kind + u"Bytes"_s] = words.value(3).toDouble();
        } else if (words[0] == "freed") {
            m_report.freed += words[2].toLongLong();
        } else if ((words[0] == "refused") || (words[0] == "rest" && words.value(3).toLongLong() > 0)) {
            const QByteArray why = words[0] == "refused" ? words[2] : QByteArray();
            QVariantList stayed = m_result.value(u"stayed"_s).toList();
            stayed << QVariantMap{{u"name"_s, logs ? tr("Old logs") : tr("Old packages")}, {u"why"_s, why == "busy" ? tr("pacman is at work now") : why == "changed" ? tr("the list changed after it was shown, so nothing of it was deleted") : why.isEmpty() ? tr("%n file(s) stayed", "", words.value(3).toInt()) : tr("the folder isn't as it should be")}};
            m_result[u"stayed"_s] = stayed;
        }
    }
    finish();
}

void Cleanup::finish()
{
    QVariantList stayed = m_result.value(u"stayed"_s).toList();
    for (const auto &[name, error] : m_report.stayed)
        stayed << QVariantMap{{u"name"_s, shown(name)}, {u"why"_s, reason(error)}};
    for (const auto &[name, program] : m_report.inUse)
        stayed << QVariantMap{{u"name"_s, shown(name)}, {u"why"_s, tr("%1 is using it").arg(shown(program))}};
    m_result[u"stayed"_s] = stayed;
    m_result[u"moved"_s] = double(m_report.moved);
    m_result[u"movedCount"_s] = double(m_report.movedCount);
    m_result[u"trashCount"_s] = double(m_report.trashCount);
    m_result[u"trashFiles"_s] = double(m_report.trash.files);
    m_result[u"trashBytes"_s] = double(m_report.trash.bytes);
    m_result[u"freed"_s] = double(std::max<int64_t>(0, m_report.freed));
    m_result[u"stopped"_s] = m_report.stopped || *m_stop;
    m_result[u"back"_s] = !m_report.back.empty();
    m_cleaning = false;
    m_chosen.clear();
    say({});
    Q_EMIT resultChanged();
    Q_EMIT busyChanged();
    Q_EMIT chosenChanged();
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(QStringLiteral(APP_ID), u"/Disks"_s, QStringLiteral(APP_ID), u"Look"_s));
    Q_EMIT done();
    look();
}

void Cleanup::stop()
{
    *m_stop = true;
    if (m_process)
        m_process->closeWriteChannel(); // the engine ends before the next file
}

void Cleanup::putBack()
{
    if (m_cleaning || busy() || m_report.back.empty())
        return;
    Places::Why why;
    Held::Fd folder;
    auto bin = Trash::home(*m_home, why, false);
    int count = 0;
    QStringList stay;
    if (bin && Places::cache(*m_home, folder) == Places::Fine)
        for (const auto &[name, to] : m_report.back)
            bin->back(name, folder, to) ? void(stay << shown(to)) : void(++count);
    m_report.back.clear();
    m_result[u"back"_s] = false;
    Q_EMIT resultChanged();
    trashChanged(false);
    if (!stay.isEmpty())
        Q_EMIT failed(tr("These are still in the trash, because their programs made new ones: %1").arg(stay.join(u", "_s)));
    if (count)
        Q_EMIT restored(count);
    look();
}

void Cleanup::showCache(const QString &id)
{
    for (const auto &[things, kind, below] : {std::tuple(&m_now.caches, u"cache"_s, "/.cache/"), std::tuple(&m_now.trash, u"trash"_s, "/.local/share/Trash/files/")})
        for (const Thing &thing : *things)
            if (::id(kind, thing.name) == id)
                QDesktopServices::openUrl(fileUrl(QByteArray::fromStdString(m_home->path + (thing.item.folder ? below + thing.name : std::string(below)))));
}
