// SPDX-License-Identifier: GPL-3.0-or-later
#include "item.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

void (*pause_)(const std::string &path) = nullptr;

bool survey(int at, const std::string &name, Item &out, const std::atomic<bool> &stop, bool remember, int threads)
{
    out = {};
    Held::Entry entry, around;
    if (!Held::look(at, name, entry) || !Held::look(at, "", around))
        return false;
    if (entry.dev != around.dev || entry.mount != around.mount) {
        out.elsewhere = true;
        errno = EXDEV;
        return false;
    }
    if (!entry.folder()) {
        out.mark = Held::mark(name, entry);
        out.bytes = uint64_t(entry.bytes);
        out.files = 1;
        if (remember)
            out.seen = {entry.ino};
        out.latest = entry.changed;
        return true;
    }
    out.folder = true;
    Scan scan;
    const Held::Fd dir(Held::folder(at, name));
    if (dir < 0) { // it can be shown, with what is known of it
        out.mark = Held::mark(name, entry);
        out.bytes = uint64_t(entry.bytes);
        out.unreadable = true;
        out.latest = entry.changed;
        if (remember)
            out.seen = {entry.ino};
        return true;
    }
    if (!scan.run(dir, threads, stop, remember))
        return false;
    const Scan::Node &top = scan.node(0);
    out.mark = top.mark;
    out.bytes = top.bytes;
    out.files = top.files;
    out.unreadable = top.flags & (Scan::Unreadable | Scan::Inside);
    out.elsewhere = top.flags & (Scan::Elsewhere | Scan::InsideElsewhere);
    out.seen = scan.seen();
    out.latest = scan.latest();
    return true;
}

void Outcome::fail(const std::string &path, int error)
{
    if (++failed <= 50)
        failures.push_back({path, error});
}

namespace
{
struct Level {
    Held::Fd fd;
    std::string name;
    uint64_t ino;
    std::vector<std::string> names; // what is left to do
    uint64_t failed; // before it
};

struct Wiper {
    const int at;
    const Item &item;
    Outcome &out;
    const std::atomic<bool> &stop;
    uint64_t dev = 0, mount = 0;
    std::vector<Level> levels;
    std::unordered_map<uint64_t, int64_t> ours; // files with several names, that changed because one of them was deleted here

    std::string path(const std::string &name) const
    {
        std::string all;
        for (const Level &level : levels)
            all += level.name + '/';
        return all + name;
    }
    int above() const { return levels.empty() ? at : int(levels.back().fd); }

    // Whether the folder that is being emptied is still where it was. Taken out of the trash, it isn't trash
    bool still()
    {
        int up = at;
        for (const Level &level : levels) {
            Held::Entry now;
            if (!Held::look(up, level.name, now) || now.ino != level.ino || now.dev != dev)
                return false;
            up = level.fd;
        }
        return true;
    }
    // 0 when it is one of those that were shown, and as it was
    int differs(const Held::Entry &entry) const
    {
        if (entry.dev != dev || entry.mount != mount)
            return Failure::Mounted;
        if (!std::binary_search(item.seen.begin(), item.seen.end(), entry.ino))
            return Failure::Changed;
        if (entry.changed <= item.latest)
            return 0;
        const auto known = ours.find(entry.ino);
        return known != ours.end() && known->second == entry.changed && entry.modified <= item.latest ? 0 : Failure::Changed;
    }

    void one(const std::string &name)
    {
        Held::Entry entry;
        if (!Held::look(above(), name, entry)) {
            if (errno != ENOENT)
                out.fail(path(name), errno);
            return;
        }
        if (const int error = differs(entry)) {
            out.fail(path(name), error);
            return;
        }
        if (pause_)
            pause_(path(name));
        if (entry.folder()) {
            enter(name, entry);
            return;
        }
        // The kernel has no "delete it if it's still this one": so it is looked at right before, and by its name in a held folder
        Held::Entry now;
        if (!still() || !Held::look(above(), name, now) || now.ino != entry.ino || now.changed != entry.changed || now.mount != mount) {
            out.fail(path(name), Failure::Changed);
            return;
        }
        const Held::Fd handle(entry.links > 1 ? openat(above(), name.c_str(), O_PATH | O_NOFOLLOW | O_CLOEXEC) : -1);
        if (unlinkat(above(), name.c_str(), 0) != 0) {
            out.fail(path(name), errno);
            return;
        }
        ++out.files;
        if (entry.links < 2)
            out.bytes += uint64_t(entry.bytes);
        else if (handle >= 0 && Held::look(handle, "", now))
            ours[now.ino] = now.changed;
    }

    void enter(const std::string &name, const Held::Entry &entry)
    {
        Held::Fd fd(Held::folder(above(), name));
        Held::Entry now;
        if (fd < 0 || !Held::look(fd, "", now)) {
            out.fail(path(name), errno == EXDEV ? int(Failure::Mounted) : errno == ENOTDIR || errno == ELOOP ? int(Failure::Changed) : errno);
            return;
        }
        if (now.ino != entry.ino || now.dev != dev || now.changed != entry.changed) {
            out.fail(path(name), Failure::Changed);
            return;
        }
        // A folder that its owner may not write in, as those of Go's modules. It is one that was shown, and goes
        if ((now.mode & 0700) != 0700 && now.owner == geteuid())
            (void)fchmod(fd, (now.mode & 07777) | 0700);
        Level level{std::move(fd), name, entry.ino, {}, out.failed};
        if (!Held::names(level.fd, level.names)) {
            out.fail(path(name), errno);
            return;
        }
        levels.push_back(std::move(level));
    }

    void run(const std::string &name)
    {
        Held::Entry around;
        if (!Held::look(at, "", around)) {
            out.fail(name, errno);
            return;
        }
        dev = around.dev;
        mount = around.mount;
        one(name);
        while (!levels.empty()) {
            if (stop) {
                out.stopped = true;
                return;
            }
            Level &level = levels.back();
            if (!level.names.empty()) {
                const std::string next = std::move(level.names.back());
                level.names.pop_back();
                one(next);
                continue;
            }
            const Level done = std::move(level);
            const bool here = still_(done);
            levels.pop_back();
            if (out.failed != done.failed)
                continue; // something in it stays, and was said
            if (!here)
                out.fail(path(done.name), Failure::Changed);
            else if (unlinkat(above(), done.name.c_str(), AT_REMOVEDIR) != 0) // never one with something in it
                out.fail(path(done.name), errno == ENOTEMPTY || errno == EEXIST ? int(Failure::Changed) : errno);
        }
    }
    bool still_(const Level &done)
    {
        Held::Entry now;
        const int up = levels.size() > 1 ? int(levels[levels.size() - 2].fd) : at;
        return Held::look(up, done.name, now) && now.ino == done.ino && now.dev == dev;
    }
};
}

bool wipe(int at, const std::string &name, const Item &item, Outcome &out, const std::atomic<bool> &stop)
{
    if (!Held::plain(name)) {
        out.fail(name, EINVAL);
        return false;
    }
    const uint64_t failed = out.failed;
    Wiper{at, item, out, stop, 0, 0, {}, {}}.run(name);
    return out.failed == failed && !out.stopped;
}
