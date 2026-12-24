// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "scan.h"

// One thing in a folder, a file or a whole tree, as it was when it was shown.
struct Item {
    uint64_t mark = 0, bytes = 0, files = 0;
    bool folder = false, unreadable = false, elsewhere = false; // the last one: something else is mounted in it
    std::vector<uint64_t> seen; // with remember: all that is in it, by number
    int64_t latest = 0;
};
bool survey(int at, const std::string &name, Item &out, const std::atomic<bool> &stop, bool remember = false, int threads = 1);

struct Failure {
    std::string path;
    int error; // errno, or one of these
    enum { Changed = -1, Mounted = -2 };
};
struct Outcome {
    uint64_t files = 0, bytes = 0; // that are gone, and their blocks when that was the last name of a file
    uint64_t failed = 0;
    std::vector<Failure> failures; // the first ones
    bool stopped = false;
    void fail(const std::string &path, int error);
};
// Deletes for good, and only what the item (surveyed with remember) has: whatever came later, was changed, was put in the
// place of something, or is on another file system stays, and so do the folders around it. What was moved away meanwhile
// is left alone where it is now.
bool wipe(int at, const std::string &name, const Item &item, Outcome &out, const std::atomic<bool> &stop);

// For the tests: called between looking at something and acting on it
extern void (*pause_)(const std::string &path);
