// SPDX-License-Identifier: GPL-3.0-or-later
#include "trash.h"
#include "item.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

std::string Trash::encode(const std::string &path)
{
    std::string out;
    for (const char c : path) {
        const auto u = uint8_t(c);
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || (u && strchr("/-_.~", c))) {
            out += c;
        } else {
            char hex[4];
            snprintf(hex, sizeof hex, "%%%02X", u);
            out += hex;
        }
    }
    return out;
}

std::string Trash::decode(const std::string &text)
{
    std::string out;
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && digit(text[i + 1]) >= 0 && digit(text[i + 2]) >= 0) {
            out += char(digit(text[i + 1]) * 16 + digit(text[i + 2]));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

std::optional<Trash> Trash::open(Held::Fd top, const std::string &above, bool create)
{
    Trash trash;
    trash.m_above = above;
    for (auto [name, fd] : {std::pair("files", &trash.m_files), std::pair("info", &trash.m_info)}) {
        *fd = Held::Fd(Held::folder(top, name));
        if (*fd < 0 && errno == ENOENT && create && mkdirat(top, name, 0700) == 0)
            *fd = Held::Fd(Held::folder(top, name));
        if (*fd < 0)
            return {};
    }
    Held::Entry entry;
    if (!Held::look(trash.m_files, "", entry))
        return {};
    trash.m_dev = entry.dev;
    return trash;
}

std::optional<Trash> Trash::home(const Places::Home &home, Places::Why &why, bool create)
{
    Held::Fd top;
    why = Places::trash(home, top, create);
    if (why != Places::Fine)
        return {};
    auto trash = open(std::move(top), "", create);
    if (!trash)
        why = errno == ENOENT ? Places::Missing : errno == ELOOP || errno == ENOTDIR || errno == EXDEV ? Places::Link : Places::Failed;
    return trash;
}

std::optional<Trash> Trash::beside(const Places::Home &home, int folder, const std::string &path)
{
    Held::Entry there;
    if (!Held::look(folder, "", there))
        return {};
    Places::Why why;
    if (auto own = Trash::home(home, why, true)) {
        Held::Entry entry;
        if (Held::look(own->m_files, "", entry) && entry.dev == there.dev && entry.mount == there.mount)
            return own;
    } else if (why == Places::OddHome || why == Places::OddVariable) {
        errno = EPERM;
        return {};
    }
    // up to where that file system is mounted
    Held::Fd at(openat(folder, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    std::string top = path;
    for (int i = 0; at >= 0 && i < 4096; ++i) {
        Held::Fd up(openat(at, "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        Held::Entry entry, here;
        if (up < 0 || !Held::look(up, "", entry) || !Held::look(at, "", here))
            return {};
        if (entry.mount != there.mount || entry.dev != there.dev || entry.ino == here.ino)
            break;
        at = std::move(up);
        const size_t cut = top.rfind('/');
        top = cut == std::string::npos ? "" : top.substr(0, cut);
    }
    if (at < 0)
        return {};
    const std::string name = ".Trash-" + std::to_string(geteuid());
    if (mkdirat(at, name.c_str(), 0700) != 0 && errno != EEXIST)
        return {};
    Held::Fd trash(Held::folder(at, name));
    Held::Entry entry;
    if (trash < 0 || !Held::look(trash, "", entry))
        return {};
    if (entry.owner != geteuid() || (entry.mode & 022)) {
        errno = EPERM;
        return {};
    }
    return open(std::move(trash), top + '/', true);
}

std::vector<Trash::Thing> Trash::list() const
{
    std::vector<std::string> names;
    std::vector<Thing> out;
    Held::names(m_files, names);
    for (const std::string &name : names) {
        Thing thing{name, {}, 0};
        const Held::Fd note(openat(m_info, (name + ".trashinfo").c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
        char text[16384];
        const ssize_t got = note < 0 ? 0 : read(note, text, sizeof text);
        const std::string all(text, got > 0 ? size_t(got) : 0);
        for (size_t from = 0; from < all.size();) {
            const size_t to = std::min(all.find('\n', from), all.size());
            const std::string line = all.substr(from, to - from);
            if (line.starts_with("Path=") && thing.from.empty()) {
                thing.from = decode(line.substr(5));
                if (!thing.from.empty() && thing.from[0] != '/')
                    thing.from = m_above + thing.from;
            } else if (line.starts_with("DeletionDate=")) {
                tm when{};
                if (strptime(line.c_str() + 13, "%Y-%m-%dT%H:%M:%S", &when)) {
                    when.tm_isdst = -1;
                    thing.when = mktime(&when);
                }
            }
            from = to + 1;
        }
        out.push_back(std::move(thing));
    }
    return out;
}

void Trash::forget(const std::string &name)
{
    Held::Entry entry;
    if (Held::plain(name) && !Held::look(m_files, name, entry) && errno == ENOENT)
        unlinkat(m_info, (name + ".trashinfo").c_str(), 0);
}

std::string Trash::put(int folder, const std::string &name, uint64_t ino, const std::string &path)
{
    if (!Held::plain(name)) {
        errno = EINVAL;
        return {};
    }
    Held::Entry entry;
    if (!Held::look(folder, name, entry))
        return {};
    if (entry.ino != ino || entry.dev != m_dev) {
        errno = entry.dev != m_dev ? EXDEV : ESTALE;
        return {};
    }
    char date[32];
    const time_t now = time(nullptr);
    tm local{};
    localtime_r(&now, &local);
    strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%S", &local);
    const std::string from = !m_above.empty() && path.starts_with(m_above) ? path.substr(m_above.size()) : path;
    const std::string note = "[Trash Info]\nPath=" + encode(from) + "\nDeletionDate=" + date + "\n";
    // The name of the note has a limit too. What is cut of a name is only that in the trash: the note has all of it
    const std::string base = name.size() > 230 ? name.substr(0, 230) : name;
    for (int i = 0; i < 10000; ++i) {
        const std::string there = i ? base + ' ' + std::to_string(i + 1) : base, noted = there + ".trashinfo";
        Held::Fd info(openat(m_info, noted.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        if (info < 0) {
            if (errno == EEXIST)
                continue;
            return {};
        }
        int error = write(info, note.data(), note.size()) == ssize_t(note.size()) ? 0 : ENOSPC;
        if (!error && pause_)
            pause_(name);
        if (!error && renameat2(folder, name.c_str(), m_files, there.c_str(), RENAME_NOREPLACE) != 0)
            error = errno;
        if (!error) {
            // Between the look and the move another one may have got its name: it goes back
            if (Held::look(m_files, there, entry) && entry.ino == ino)
                return there;
            if (renameat2(m_files, there.c_str(), folder, name.c_str(), RENAME_NOREPLACE) == 0)
                unlinkat(m_info, noted.c_str(), 0);
            errno = ESTALE;
            return {};
        }
        unlinkat(m_info, noted.c_str(), 0);
        if (error != EEXIST) {
            errno = error;
            return {};
        }
    }
    errno = EEXIST;
    return {};
}

int Trash::back(const std::string &name, int folder, const std::string &to)
{
    if (!Held::plain(name) || !Held::plain(to))
        return EINVAL;
    if (renameat2(m_files, name.c_str(), folder, to.c_str(), RENAME_NOREPLACE) != 0)
        return errno;
    forget(name);
    return 0;
}
