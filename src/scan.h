// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "held.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>

// Adds up what a folder takes, as du does: blocks in use, a file with several names once, within one mounted file system,
// links never followed. Only folders are remembered, so the memory grows with them and not with the files.
class Scan
{
public:
    enum Flag : uint8_t {
        Unreadable = 1, // what is in it (or in part of it) is not in the sum
        Elsewhere = 2, // another file system is mounted there
        Inside = 4, // one of these two is somewhere below
        InsideElsewhere = 8,
    };
    static constexpr uint32_t None = ~0u;
    struct Node { // of a folder
        uint64_t bytes = 0, files = 0; // with everything below. Files are whatever isn't a folder
        uint64_t mark = 0; // of all that is in it, whatever the order
        uint64_t name = 0;
        uint32_t parent = None, first = None, next = None;
        uint8_t length = 0, flags = 0;
    };

    // The folder is held by the caller until this returns. False when it was stopped or can't be read
    bool run(int root, int threads, const std::atomic<bool> &stop, bool remember = false);

    const Node &node(uint32_t i) const { return m_nodes[i]; }
    uint32_t count() const { return uint32_t(m_nodes.size()); }
    std::string name(uint32_t i) const;
    std::string path(uint32_t i) const; // from the root, "" for itself
    uint32_t find(const std::string &path) const;
    void take(uint32_t i, uint64_t bytes, uint64_t files); // what is gone, from it and from all above
    void drop(uint32_t i); // a folder that is gone
    uint64_t memory() const;
    uint64_t unreadable() const { return m_unreadable; }

    // With remember: every file and folder that was seen, sorted, and the latest change among them
    const std::vector<uint64_t> &seen() const { return m_seen; }
    int64_t latest() const { return m_latest; }

    // While it runs
    std::atomic<uint64_t> files = 0, bytes = 0;
    std::string where();

private:
    class Once // the files with several names that were counted
    {
    public:
        bool insert(uint64_t ino);

    private:
        struct Part { std::mutex lock; std::vector<uint64_t> cells; size_t used = 0; };
        Part m_parts[64];
    };
    struct Worker;
    void work(Worker &worker);
    void visit(uint32_t index, const std::string &path, Worker &worker);
    uint64_t keep(const std::string &name);

    int m_root = -1;
    Held::Entry m_top;
    const std::atomic<bool> *m_stop = nullptr;
    bool m_remember = false;
    std::mutex m_lock;
    std::condition_variable m_more;
    std::vector<uint32_t> m_todo;
    int m_busy = 0;
    uint32_t m_at = 0;
    std::deque<Node> m_nodes;
    std::vector<std::unique_ptr<char[]>> m_names; // blocks of a megabyte
    size_t m_free = 0;
    Once m_once;
    std::vector<uint64_t> m_seen;
    int64_t m_latest = 0;
    uint64_t m_unreadable = 0;
};
