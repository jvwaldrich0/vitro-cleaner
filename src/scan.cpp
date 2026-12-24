// SPDX-License-Identifier: GPL-3.0-or-later
#include "scan.h"

#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>

namespace
{
constexpr size_t Block = 1 << 20;
struct Raw { // of getdents64
    uint64_t ino;
    int64_t off;
    unsigned short length;
    unsigned char type;
    char name[];
};
}

struct Scan::Worker {
    std::vector<uint64_t> seen;
    int64_t latest = 0;
    std::vector<std::string> folders;
    std::unique_ptr<char[]> buffer{new char[65536]};
};

bool Scan::Once::insert(uint64_t ino)
{
    const uint64_t h = Held::mix(ino, 0);
    Part &part = m_parts[h & 63];
    const std::lock_guard guard(part.lock);
    const auto put = [](std::vector<uint64_t> &cells, uint64_t value) {
        size_t i = Held::mix(value, 0) >> 6 & (cells.size() - 1);
        while (cells[i] && cells[i] != value)
            i = (i + 1) & (cells.size() - 1);
        return std::exchange(cells[i], value) != value;
    };
    if (part.used * 2 >= part.cells.size()) {
        std::vector<uint64_t> bigger(std::max<size_t>(16, part.cells.size() * 2));
        for (const uint64_t old : part.cells)
            if (old)
                put(bigger, old);
        part.cells.swap(bigger);
    }
    if (!put(part.cells, ino))
        return false;
    ++part.used;
    return true;
}

uint64_t Scan::keep(const std::string &name)
{
    if (m_names.empty() || m_free + name.size() > Block) {
        m_names.emplace_back(new char[Block]);
        m_free = 0;
    }
    const uint64_t at = (m_names.size() - 1) * Block + m_free;
    std::copy(name.begin(), name.end(), m_names.back().get() + m_free);
    m_free += name.size();
    return at;
}

std::string Scan::name(uint32_t i) const
{
    const Node &n = m_nodes[i];
    return n.length ? std::string(m_names[n.name / Block].get() + n.name % Block, n.length) : std::string();
}

std::string Scan::path(uint32_t i) const
{
    std::vector<uint32_t> up;
    for (; i != None && m_nodes[i].parent != None; i = m_nodes[i].parent)
        up.push_back(i);
    std::string out;
    for (auto it = up.rbegin(); it != up.rend(); ++it) {
        if (!out.empty())
            out += '/';
        out += name(*it);
    }
    return out;
}

uint32_t Scan::find(const std::string &path) const
{
    uint32_t at = m_nodes.empty() ? None : 0;
    for (size_t from = 0; from < path.size() && at != None;) {
        const size_t to = std::min(path.find('/', from), path.size());
        const std::string part = path.substr(from, to - from);
        uint32_t child = m_nodes[at].first;
        while (child != None && name(child) != part)
            child = m_nodes[child].next;
        at = child;
        from = to + 1;
    }
    return at;
}

bool Scan::run(int root, int threads, const std::atomic<bool> &stop, bool remember)
{
    m_root = root;
    m_stop = &stop;
    m_remember = remember;
    if (!Held::look(root, "", m_top) || !m_top.folder())
        return false;
    m_nodes.emplace_back();
    m_todo.push_back(0);
    std::vector<Worker> workers(std::max(1, threads));
    std::vector<std::thread> running;
    for (size_t i = 1; i < workers.size(); ++i)
        running.emplace_back([this, &workers, i] { work(workers[i]); });
    work(workers[0]);
    for (std::thread &thread : running)
        thread.join();
    m_todo = {};
    if (stop)
        return false;
    for (Worker &worker : workers) {
        m_seen.insert(m_seen.end(), worker.seen.begin(), worker.seen.end());
        worker.seen = {};
        m_latest = std::max(m_latest, worker.latest);
    }
    std::sort(m_seen.begin(), m_seen.end());
    // a folder always comes after the one it is in
    for (uint32_t i = count(); i-- > 0;) {
        Node &n = m_nodes[i];
        m_unreadable += n.flags & Unreadable ? 1 : 0;
        if (n.parent == None)
            continue;
        Node &up = m_nodes[n.parent];
        up.bytes += n.bytes;
        up.files += n.files;
        up.mark += n.mark;
        up.flags |= (n.flags & (Unreadable | Inside) ? Inside : 0) | (n.flags & (Elsewhere | InsideElsewhere) ? InsideElsewhere : 0);
    }
    return true;
}

void Scan::work(Worker &worker)
{
    std::unique_lock lock(m_lock);
    for (;;) {
        m_more.wait(lock, [this] { return !m_todo.empty() || !m_busy || *m_stop; });
        if (m_todo.empty() || *m_stop) {
            m_more.notify_all();
            return;
        }
        const uint32_t index = m_todo.back();
        m_todo.pop_back();
        const std::string where = path(index);
        m_at = index;
        ++m_busy;
        lock.unlock();
        visit(index, where, worker);
        lock.lock();
        if (--m_busy == 0 && m_todo.empty())
            m_more.notify_all();
    }
}

void Scan::visit(uint32_t index, const std::string &path, Worker &worker)
{
    uint8_t flags = 0;
    uint64_t sum = 0, number = 0, mark = 0;
    worker.folders.clear();
    Held::Entry entry;
    const auto note = [&](const std::string &name) {
        mark += Held::mark(name, entry);
        if (m_remember) {
            worker.seen.push_back(entry.ino);
            worker.latest = std::max(worker.latest, entry.changed);
        }
    };
    const Held::Fd dir(Held::folder(m_root, path));
    if (dir < 0) {
        const int error = errno;
        if (error == EXDEV)
            flags = Elsewhere;
        else if (error != ENOENT && error != ENOTDIR && error != ELOOP) // these went away meanwhile
            flags = Unreadable;
        if (error != EXDEV) { // its own blocks are known all the same
            const size_t cut = path.rfind('/');
            const Held::Fd above(Held::folder(m_root, cut == std::string::npos ? "" : path.substr(0, cut)));
            const std::string own = path.substr(cut == std::string::npos ? 0 : cut + 1);
            if (above >= 0 && Held::look(above, own, entry) && entry.folder() && entry.dev == m_top.dev) {
                sum = uint64_t(entry.bytes);
                note(own);
            }
        }
    } else if (!Held::look(dir, "", entry)) {
        flags = Unreadable;
    } else if (entry.dev != m_top.dev) { // a subvolume of btrfs is another one too
        flags = Elsewhere;
    } else {
        sum = uint64_t(entry.bytes);
        note(path.substr(path.rfind('/') + 1));
        for (;;) {
            const long got = syscall(SYS_getdents64, int(dir), worker.buffer.get(), 65536);
            if (got < 0 && errno == EINTR)
                continue;
            if (got < 0 && errno != ENOENT)
                flags |= Unreadable;
            if (got <= 0 || *m_stop)
                break;
            uint64_t part = 0, before = number;
            for (long at = 0; at < got;) {
                const Raw *raw = reinterpret_cast<const Raw *>(worker.buffer.get() + at);
                at += raw->length;
                const std::string name = raw->name;
                if (name == "." || name == "..")
                    continue;
                if (raw->type == DT_DIR) {
                    worker.folders.push_back(name);
                    continue;
                }
                if (!Held::look(dir, name, entry)) {
                    if (errno != ENOENT)
                        flags |= Unreadable;
                    continue;
                }
                if (entry.folder()) {
                    worker.folders.push_back(name);
                    continue;
                }
                if (entry.dev != m_top.dev || entry.mount != m_top.mount) { // a file with another one mounted over it
                    flags |= Elsewhere;
                    continue;
                }
                ++number;
                note(name);
                if (entry.links < 2 || m_once.insert(entry.ino))
                    part += uint64_t(entry.bytes);
            }
            sum += part;
            files += number - before;
            bytes += part;
        }
    }

    const std::lock_guard guard(m_lock);
    uint32_t last = None;
    for (const std::string &name : worker.folders) {
        const uint32_t at = count();
        Node &child = m_nodes.emplace_back();
        child.name = keep(name);
        child.length = uint8_t(name.size());
        child.parent = index;
        child.next = last;
        last = at;
        m_todo.push_back(at);
    }
    Node &n = m_nodes[index];
    n.first = last;
    n.bytes = sum;
    n.files = number;
    n.mark = mark;
    n.flags = flags;
    if (worker.folders.size() > 1)
        m_more.notify_all();
    else if (worker.folders.size() == 1)
        m_more.notify_one();
}

std::string Scan::where()
{
    const std::lock_guard guard(m_lock);
    return m_nodes.empty() ? std::string() : path(m_at);
}

void Scan::take(uint32_t i, uint64_t bytes, uint64_t files)
{
    for (; i != None; i = m_nodes[i].parent) {
        m_nodes[i].bytes -= std::min(bytes, m_nodes[i].bytes);
        m_nodes[i].files -= std::min(files, m_nodes[i].files);
    }
}

void Scan::drop(uint32_t i)
{
    const uint32_t up = m_nodes[i].parent;
    if (up == None)
        return;
    take(up, m_nodes[i].bytes, m_nodes[i].files);
    uint32_t *link = &m_nodes[up].first;
    while (*link != None && *link != i)
        link = &m_nodes[*link].next;
    if (*link == i)
        *link = m_nodes[i].next;
}

uint64_t Scan::memory() const
{
    return m_nodes.size() * sizeof(Node) + m_names.size() * Block;
}
