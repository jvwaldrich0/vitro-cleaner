// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "held.h"

// What the part that runs as root may delete. The window makes the same list to show it, and the engine makes it again.
// All that goes from one to the other are numbers: the choice, one of a few, and the digest of the list that was shown.
// A digest can't choose anything: when it is another one, nothing is deleted.
struct Stale {
    std::string name;
    int64_t bytes = 0;
    int64_t when = 0; // of a log: seconds, of its first line. It has none later than when the next file starts
};
struct Plan {
    std::vector<Stale> go; // the biggest first
    int64_t bytes = 0; // of them
    int64_t kept = 0; // bytes that stay
    uint64_t digest = 0;
    bool link = false; // something else than a file has the name of one of these. It isn't touched
};

namespace StalePackages
{
inline constexpr int Choices[] = {3, 2, 1}; // versions of each package that stay
inline constexpr char Folder[] = "/var/cache/pacman/pkg", Installed[] = "/var/lib/pacman/local", Lock[] = "/var/lib/pacman/db.lck";
bool possible(); // built with libalpm, which knows what version is newer
// As paccache does it: of each package and architecture the newest ones stay. So does the installed one, if it is older
bool plan(int folder, int installed, int keep, Plan &out);
}

namespace StaleLogs
{
inline constexpr int Choices[] = {90, 30, 14, 7}; // days
inline constexpr char Folder[] = "/var/log/journal/"; // and the machine-id
std::string machine(); // 32 hexadecimal digits, or ""
// As journalctl --vacuum-time does it: closed files that start before that. The open ones stay
bool plan(int folder, int days, int64_t now, Plan &out);
}
